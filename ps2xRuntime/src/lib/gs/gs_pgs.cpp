#include "runtime/ps2_profiler.h"
#include "runtime/gs/gs_pgs.h"
#include "runtime/ps2_button_icons.h"
#include "runtime/ps2_memory.h"
#include "runtime/ps2_report.h"
#include "runtime/ps2_settings.h"
#include "ps2_runtime.h"

#include "context.hpp"
#include "device.hpp"
#include "gs_interface.hpp"
#include "texture_replacement.hpp"
#include "thread_id.hpp"

#include <algorithm>
#include <atomic>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <chrono>
#include <condition_variable>
#include <deque>
#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace ps2x::pgs
{
    namespace
    {
        using namespace Vulkan;
        using namespace ParallelGS;

        // The CPU backend parses the same stream and raises SIGNAL, FINISH and LABEL in CSR,
        // so the backend's own events are not forwarded to the guest.
        struct IgnoreSignals final : SignalInterface
        {
            bool on_signal(uint64_t) override { return false; }
            bool on_finish(uint64_t) override { return false; }
            bool on_label(uint64_t) override { return false; }
        };

        struct Readback
        {
            BufferHandle buffer;
            Fence fence;
            ImageHandle image;
            uint32_t width = 0;
            uint32_t height = 0;
            VkFormat format = VK_FORMAT_UNDEFINED;
            bool field = false;
            bool pending = false;
        };

        struct State
        {
            std::mutex mutex;
            bool started = false;
            bool failed = false;
            Context context;
            Device device;
            GSInterface gs;
            IgnoreSignals signals;
            GSRegisters *regs = nullptr;
            uint32_t scanoutShift = 0;
            bool autoSamples = false; // 8 samples per pixel, 4 while the GPU cannot keep up
            bool fewSamples = false;
            bool sampledTextures = true;
            uint32_t field = 0;
            Readback ring[3];
            uint32_t next = 0;
            // Fila de quadros prontos: o EE pode fechar dois VSyncs dentro de um mesmo quadro
            // da janela; com um quadro so, o primeiro era sobrescrito e sumia da tela.
            struct Frame
            {
                std::vector<uint8_t> rgba;
                uint32_t width = 0;
                uint32_t height = 0;
                bool field = false;
            };
            static constexpr size_t kMaxQueued = 3;
            // Guards ready and spare: the window thread takes frames without waiting for the GS
            // thread, which holds the state mutex almost all the time while it works.
            std::mutex readyMutex;
            std::deque<Frame> ready;
            std::vector<std::vector<uint8_t>> spare;
            // Diagnostico (PS2X_PERF_LOG): VSyncs, quadros perdidos com a copia ainda na GPU,
            // e quadros descartados porque a fila encheu.
            uint32_t statVsyncs = 0, statBusyDrops = 0, statOverflowDrops = 0, statTaken = 0;
        };

        // Never destroyed: emulation threads may still send packets while the process exits.
        State &state()
        {
            static State *s = new State;
            return *s;
        }

        // -1 until the first packet starts the backend, then 1 (running) or 0 (failed).
        std::atomic<int> g_started{-1};

        // Compiled GPU shaders, kept between sessions: the driver takes 20-480 ms for each one, and
        // the picture stops meanwhile. PS2X_PGS_CACHE=0 turns it off. Two files: shaders_game.bin has
        // the ones the game used, shaders_ahead.bin the thousands paraLLEl-GS compiles ahead; in one
        // cache those filled the driver's size cap (~93 MB) and pushed the game's out.
        std::filesystem::path shaderCacheFolder()
        {
            const char *value = std::getenv("PS2X_PGS_CACHE");
            if (value && value[0] == '0')
                return {};
            return PS2Runtime::getIoPaths().elfDirectory.parent_path() / "cache";
        }

        struct ShaderCache
        {
            std::filesystem::path file;
            std::function<size_t()> size;
            std::function<bool(uint8_t *, size_t)> read;
            size_t saved = 0;

            void saveIfChanged()
            {
                std::vector<uint8_t> data;
                bool ok = false;
                for (int i = 0; i < 5 && !ok; ++i) // fails when a shader is added between the two calls
                {
                    const size_t now = size();
                    if (now == 0 || now == saved)
                        return;
                    data.resize(now);
                    ok = read(data.data(), data.size());
                }
                if (!ok)
                    return;
                std::error_code ec;
                std::filesystem::create_directories(file.parent_path(), ec);
                auto temp = file;
                temp += ".tmp";
                std::ofstream out(temp, std::ios::binary | std::ios::trunc);
                out.write(reinterpret_cast<const char *>(data.data()), static_cast<std::streamsize>(data.size()));
                out.close();
                ok = !out.fail();
                if (ok)
                    std::filesystem::rename(temp, file, ec);
                saved = data.size();
                std::fprintf(stderr, "[pgs] %s: %.1f MB %s\n", file.filename().string().c_str(), data.size() / 1048576.0,
                             ok && !ec ? "saved" : "NOT saved");
            }
        };

        // Returns the cache for the shaders compiled ahead (none when the store is off).
        VkPipelineCache loadShaderCaches(Device &device)
        {
            const auto folder = shaderCacheFolder();
            if (folder.empty())
                return VK_NULL_HANDLE;
            const auto readFile = [](const std::filesystem::path &file)
            {
                std::ifstream in(file, std::ios::binary);
                std::vector<char> data((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
                std::fprintf(stderr, "[pgs] %s: %.1f MB read\n", file.filename().string().c_str(), data.size() / 1048576.0);
                return data;
            };
            ShaderCache game, ahead;
            game.file = folder / "shaders_game.bin";
            ahead.file = folder / "shaders_ahead.bin";

            // Granite checks the GPU/driver id and a hash, and starts empty when they do not match.
            std::vector<char> data = readFile(game.file);
            if (!device.init_pipeline_cache(reinterpret_cast<const uint8_t *>(data.data()), data.size()) &&
                !device.init_pipeline_cache(nullptr, 0))
                return VK_NULL_HANDLE;
            game.size = [&device]() { return device.get_pipeline_cache_size(); };
            game.read = [&device](uint8_t *dst, size_t size) { return device.get_pipeline_cache_data(dst, size); };
            game.saved = game.size();

            // The driver checks its own header and ignores data from another GPU or driver.
            data = readFile(ahead.file);
            const VkDevice vk = device.get_device();
            const auto *table = &device.get_device_table();
            VkPipelineCache cache = VK_NULL_HANDLE;
            VkPipelineCacheCreateInfo info = {VK_STRUCTURE_TYPE_PIPELINE_CACHE_CREATE_INFO};
            info.initialDataSize = data.size();
            info.pInitialData = data.data();
            if (table->vkCreatePipelineCache(vk, &info, nullptr, &cache) != VK_SUCCESS)
                cache = VK_NULL_HANDLE;
            ahead.size = [=]()
            {
                size_t size = 0;
                return cache && table->vkGetPipelineCacheData(vk, cache, &size, nullptr) == VK_SUCCESS ? size : size_t(0);
            };
            ahead.read = [=](uint8_t *dst, size_t size)
            { return table->vkGetPipelineCacheData(vk, cache, &size, dst) == VK_SUCCESS; };
            ahead.saved = ahead.size();

            // Own thread: copying the data would hold the GS thread. The device is never destroyed.
            std::thread([game, ahead]() mutable
            {
                for (;;)
                {
                    std::this_thread::sleep_for(std::chrono::seconds(10));
                    game.saveIfChanged();
                    ahead.saveIfChanged();
                }
            }).detach();
            return cache;
        }

        bool wanted()
        {
            static const bool s_wanted = []()
            {
                const char *value = std::getenv("PS2X_RENDERER");
                return value && std::strcmp(value, "vulkan") == 0;
            }();
            return s_wanted;
        }

        // PS2X_PGS_SCALE: the scanout is 1, 2 or 4 times the native size (paraLLEl-GS scans out
        // at power-of-two sizes); "aa" draws more samples per pixel at the same size, which
        // smooths edges. A 2x scanout needs 4 samples per pixel and a 4x one 16.
        struct Quality
        {
            SuperSampling samples;
            uint32_t scanoutShift;
            const char *name;
        };

        Quality internalQuality()
        {
            const char *value = std::getenv("PS2X_PGS_SCALE");
            const std::string scale = value ? value : "1";
            if (scale == "1aa")
                return {SuperSampling::X4, 0u, "1x with 4 samples per pixel"};
            if (scale == "2aa")
                return {SuperSampling::X8, 1u, "2x with 8 samples per pixel"};
            const int factor = std::atoi(scale.c_str());
            if (factor >= 4)
                return {SuperSampling::X16, 2u, "4x"};
            if (factor >= 2)
                return {SuperSampling::X4, 1u, "2x"};
            return {SuperSampling::X1, 0u, "1x"};
        }

        // Granite keys its command pools by a per-thread index. Every call is serialised by the
        // state mutex, so all the threads that feed the GS share index 0.
        void registerThread()
        {
            static thread_local bool s_registered = false;
            if (!s_registered)
            {
                Util::register_thread_index(0);
                s_registered = true;
            }
        }

        // Configurações > Controles > Ícones dos botões: entrega os desenhos ao paraLLEl-GS quando a
        // opção muda (ele troca as imagens no VSync seguinte).
        void updateButtonIcons()
        {
            static std::mutex s_mutex;
            static uint64_t s_version = 0;
            static int s_style = -1;
            std::lock_guard<std::mutex> lock(s_mutex);
            const uint64_t version = ps2x::settings::version();
            if (s_style >= 0 && version == s_version)
                return;
            s_version = version;
            const ps2x::icons::Style style = ps2x::icons::style();
            if (static_cast<int>(style) == s_style)
                return;
            s_style = static_cast<int>(style);
            std::vector<ParallelGS::TextureReplacement::Patch> list;
            for (ps2x::icons::Patch &p : ps2x::icons::patches(style))
                list.push_back({p.key, p.textureWidth, p.textureHeight, p.x, p.y, p.w, p.h, p.scale, p.clear, std::move(p.rgba)});
            ParallelGS::TextureReplacement::request_patches(ps2x::icons::textures(), std::move(list));
        }

        bool startLocked(State &s)
        {
            registerThread();
            if (s.started)
                return true;
            if (s.failed)
                return false;
            s.failed = true;
            const auto fail = [](const char *why)
            {
                std::fprintf(stderr, "[pgs] %s: the Vulkan renderer is unavailable, using the software renderer\n", why);
                g_started.store(0);
                return false;
            };
            if (!Context::init_loader(nullptr))
                return fail("Vulkan loader init failed");
            s.context.set_num_thread_indices(1);
            if (!s.context.init_instance_and_device(nullptr, 0, nullptr, 0,
                                                    CONTEXT_CREATION_ENABLE_PUSH_DESCRIPTOR_BIT |
                                                        CONTEXT_CREATION_ENABLE_DESCRIPTOR_HEAP_BIT |
                                                        CONTEXT_CREATION_ENABLE_DESCRIPTOR_BUFFER_BIT))
                return fail("Vulkan instance/device init failed");
            s.device.set_context(s.context);
            const VkPipelineCache aheadCache = loadShaderCaches(s.device);
            s.device.init_frame_contexts(4);

            const Quality quality = internalQuality();
            GSOptions options = {};
            options.vram_size = 4u * 1024u * 1024u;
            options.super_sampling = quality.samples;
            options.precompile_cache = aheadCache;
            // PS2X_PGS_SSTEX=0: render targets are sampled at 1 sample (lighter on the GPU).
            {
                const char *sstex = std::getenv("PS2X_PGS_SSTEX");
                options.super_sampled_textures = !(sstex && sstex[0] == '0');
            }
            // Only at 8 samples: 4 is the same picture size (2x) with less smoothing, about half the work.
            // PS2X_PGS_AUTO=0 keeps the quality fixed; =test swaps it every 3 s.
            {
                const char *automatic = std::getenv("PS2X_PGS_AUTO");
                s.autoSamples = quality.samples == SuperSampling::X8 && !(automatic && automatic[0] == '0');
                options.dynamic_super_sampling = s.autoSamples;
                s.sampledTextures = options.super_sampled_textures;
            }
            s.scanoutShift = quality.scanoutShift;
            // HD texture pack: paraLLEl-GS reads PS2X_TEX_HD (and PS2X_TEX_DUMP) when it starts.
            if (const char *hd = std::getenv("PS2X_TEX_HD"); (!hd || !*hd) && ps2x::settings::getBool("video", "hd_textures"))
            {
                const auto folder = PS2Runtime::getIoPaths().elfDirectory.parent_path() / "mods" / "texturas" / "hd";
#ifdef _WIN32
                _putenv_s("PS2X_TEX_HD", folder.string().c_str());
#else
                setenv("PS2X_TEX_HD", folder.string().c_str(), 1);
#endif
            }
            updateButtonIcons(); // antes do init: as texturas com ícones são acompanhadas desde o começo
            if (!s.gs.init(&s.device, options))
                return fail("GSInterface init failed");
            s.gs.set_signal_interface(&s.signals);

            s.failed = false;
            s.started = true;
            g_started.store(1);
            ps2x::report::setGpu(s.device.get_gpu_properties().deviceName);
            std::fprintf(stderr, "[pgs] Vulkan renderer (paraLLEl-GS) on %s, internal resolution %s\n",
                         s.device.get_gpu_properties().deviceName, quality.name);
            return true;
        }

        // DISPLAY1/2 as the CRTC reads them. The runtime's sceGs display stubs write the frame
        // buffer's size: DW in pixels with MAGH 0, and DH in lines of the buffer. The CPU backend
        // reads them that way; the CRTC paraLLEl-GS emulates draws such a picture a fifth of a line
        // wide and, in field mode, half as tall. The console counts DW in video clocks (VCK, 2560
        // across an NTSC line) with MAGH+1 clocks per pixel, and in field mode (SMODE2 INT and
        // FFMD) DH in lines of the whole frame, each field showing half of them.
        uint64_t displayForCrtc(uint64_t display, uint64_t smode2)
        {
            constexpr uint32_t kLineClocks = 2560u;
            const uint32_t magh = static_cast<uint32_t>((display >> 23) & 0xFu);
            const uint32_t width = static_cast<uint32_t>((display >> 32) & 0xFFFu) + 1u;
            if (magh == 0u && width <= kLineClocks / 2u)
            {
                // The magnification the console's library picks for that width.
                const uint32_t clocksPerPixel = std::max(1u, std::min(16u, kLineClocks / width));
                const uint64_t dw = static_cast<uint64_t>(width * clocksPerPixel - 1u);
                display &= ~((0xFull << 23) | (0xFFFull << 32));
                display |= (static_cast<uint64_t>(clocksPerPixel - 1u) << 23) | (dw << 32);
            }
            const bool fieldMode = (smode2 & 3u) == 3u;
            const uint32_t height = static_cast<uint32_t>((display >> 44) & 0x7FFu) + 1u;
            if (fieldMode && height <= 256u)
            {
                display &= ~(0x7FFull << 44);
                display |= static_cast<uint64_t>(height * 2u - 1u) << 44;
            }
            return display;
        }

        // The CRTC registers as they were when the game swapped, so a vsync handled later on the
        // GS thread still shows the picture the game asked for.
        struct RegSnap
        {
            uint64_t pmode, smode1, smode2, srfsh, synch1, synch2, syncv, dispfb1, display1, dispfb2, display2,
                extbuf, extdata, extwrite, bgcolor, csr, imr, busdir, siglblid;
        };

        RegSnap snapRegisters(const GSRegisters *r)
        {
            RegSnap n = {};
            n.pmode = r->pmode;
            n.smode1 = r->smode1;
            n.smode2 = r->smode2;
            n.srfsh = r->srfsh;
            n.synch1 = r->synch1;
            n.synch2 = r->synch2;
            n.syncv = r->syncv;
            n.dispfb1 = r->dispfb1;
            n.display1 = r->display1;
            n.dispfb2 = r->dispfb2;
            n.display2 = r->display2;
            n.extbuf = r->extbuf;
            n.extdata = r->extdata;
            n.extwrite = r->extwrite;
            n.bgcolor = r->bgcolor;
            n.csr = r->csr.load(std::memory_order_relaxed);
            n.imr = r->imr;
            n.busdir = r->busdir;
            n.siglblid = r->siglblid;
            return n;
        }

        void copyPrivilegedLocked(State &s, const RegSnap *r)
        {
            if (!r)
                return;
            PrivRegisterState &p = s.gs.get_priv_register_state();
            const auto put = [](auto &dst, uint64_t value) { std::memcpy(&dst, &value, sizeof(value)); };
            // NTSC when the game never programmed the CRTC itself.
            constexpr uint64_t kNtscSmode1 = 0x0000000740814504ull;
            put(p.pmode, r->pmode);
            put(p.smode1, r->smode1 ? r->smode1 : kNtscSmode1);
            put(p.smode2, r->smode2);
            put(p.srfsh, r->srfsh);
            put(p.synch1, r->synch1);
            put(p.synch2, r->synch2);
            put(p.syncv, r->syncv);
            put(p.dispfb1, r->dispfb1);
            put(p.display1, displayForCrtc(r->display1, r->smode2));
            put(p.dispfb2, r->dispfb2);
            put(p.display2, displayForCrtc(r->display2, r->smode2));
            put(p.extbuf, r->extbuf);
            put(p.extdata, r->extdata);
            put(p.extwrite, r->extwrite);
            put(p.bgcolor, r->bgcolor);
            put(p.csr, r->csr);
            put(p.imr, r->imr);
            put(p.busdir, r->busdir);
            put(p.siglblid, r->siglblid);
        }

        double g_copyMs = 0.0; // time in consumeLocked, for [pgs-thread]

        void consumeLocked(State &s, Readback &slot)
        {
            const auto c0 = std::chrono::steady_clock::now();
            const auto *src = static_cast<const uint32_t *>(s.device.map_host_buffer(*slot.buffer, MEMORY_ACCESS_READ_BIT));
            const size_t count = static_cast<size_t>(slot.width) * slot.height;
            State::Frame frame;
            {
                std::lock_guard<std::mutex> readyLock(s.readyMutex);
                if (s.ready.size() >= State::kMaxQueued)
                {
                    s.statOverflowDrops++;
                    s.spare.push_back(std::move(s.ready.front().rgba));
                    s.ready.pop_front();
                }
                if (!s.spare.empty())
                {
                    frame.rgba = std::move(s.spare.back());
                    s.spare.pop_back();
                }
            }
            frame.rgba.resize(count * 4u);
            uint32_t *dst = reinterpret_cast<uint32_t *>(frame.rgba.data());
            const bool bgra = slot.format == VK_FORMAT_B8G8R8A8_UNORM || slot.format == VK_FORMAT_B8G8R8A8_SRGB;
            for (size_t i = 0; i < count; ++i)
            {
                const uint32_t pixel = src[i];
                dst[i] = bgra ? (((pixel >> 16) & 0xFFu) | (pixel & 0xFF00u) | ((pixel & 0xFFu) << 16) | 0xFF000000u)
                              : (pixel | 0xFF000000u);
            }
            s.device.unmap_host_buffer(*slot.buffer, MEMORY_ACCESS_READ_BIT);
            frame.width = slot.width;
            frame.height = slot.height;
            frame.field = slot.field;
            {
                std::lock_guard<std::mutex> readyLock(s.readyMutex);
                s.ready.push_back(std::move(frame));
            }
            slot.pending = false;
            slot.image.reset();
            slot.fence.reset();
            g_copyMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - c0).count();
        }

        // Copies the scanout to a host buffer and takes whichever earlier copy has landed,
        // without waiting: a copy still in flight two swaps later drops this frame instead.
        void readbackLocked(State &s, const ScanoutResult &result, bool field)
        {
            for (uint32_t k = 1; k <= 2; ++k)
            {
                Readback &older = s.ring[(s.next + k) % 3u];
                if (older.pending && older.fence && older.fence->wait_timeout(0))
                    consumeLocked(s, older);
            }
            Readback &slot = s.ring[s.next];
            if (slot.pending)
            {
                if (slot.fence && slot.fence->wait_timeout(0))
                    consumeLocked(s, slot);
                else
                {
                    s.statBusyDrops++;
                    return;
                }
            }
            const uint32_t width = result.image->get_width();
            const uint32_t height = result.image->get_height();
            if (!slot.buffer || slot.width != width || slot.height != height)
            {
                BufferCreateInfo info = {};
                info.size = VkDeviceSize(width) * height * 4u;
                info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
                info.domain = BufferDomain::CachedHost;
                slot.buffer = s.device.create_buffer(info);
                slot.width = width;
                slot.height = height;
            }
            slot.format = result.image->get_format();
            slot.field = field;
            auto cmd = s.device.request_command_buffer();
            cmd->image_barrier(*result.image, VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL,
                               VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT, 0,
                               VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_READ_BIT);
            cmd->copy_image_to_buffer(*slot.buffer, *result.image, 0, {}, {width, height, 1}, 0, 0,
                                      {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1});
            cmd->barrier(VK_PIPELINE_STAGE_2_COPY_BIT, VK_ACCESS_2_TRANSFER_WRITE_BIT,
                         VK_PIPELINE_STAGE_2_HOST_BIT, VK_ACCESS_2_HOST_READ_BIT);
            Fence fence;
            s.device.submit(cmd, &fence);
            slot.fence = std::move(fence);
            slot.image = result.image;
            slot.pending = true;
            s.next = (s.next + 1u) % 3u;
        }
    }

    bool active()
    {
        const int started = g_started.load(std::memory_order_relaxed);
        return started < 0 ? wanted() : started == 1;
    }

    bool exclusive()
    {
        static const bool s_dual = []()
        {
            const char *value = std::getenv("PS2X_PGS_DUAL");
            return value && value[0] == '1';
        }();
        return !s_dual && active();
    }

    static std::atomic<unsigned long> g_pgsVsyncCount{0};
    static unsigned long g_dumpAt = 0;
    static std::string g_dumpName;
    static FILE *g_dumpFile = nullptr;

    static std::atomic<GSRegisters *> g_regs{nullptr};

    void setRegisters(GSRegisters *regs)
    {
        State &s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        s.regs = regs;
        g_regs.store(regs);
    }

    static void gifTransferLocked(State &s, uint32_t path, const uint8_t *data, uint32_t sizeBytes)
    {
        if (!startLocked(s))
            return;
        s.gs.gif_transfer(path, data, sizeBytes & ~15u);
        // Diagnostico: grava os pacotes GIF de um quadro (u32 caminho, u32 bytes, dados).
        static bool s_envChecked = false;
        if (!s_envChecked)
        {
            s_envChecked = true;
            if (const char *spec = std::getenv("PS2X_GIF_DUMP"))
                if (const char *name = std::strchr(spec, ':'))
                {
                    g_dumpAt = std::strtoul(spec, nullptr, 10);
                    g_dumpName = name + 1;
                }
        }
        if (!g_dumpName.empty())
        {
            const unsigned long tick = s.regs ? static_cast<unsigned long>(s.regs->vsyncTick.load()) : 0ul;
            if (tick == g_dumpAt || tick == g_dumpAt + 1u) // o jogo desenha um quadro a cada 2 VSyncs
            {
                if (!g_dumpFile)
                    g_dumpFile = std::fopen(g_dumpName.c_str(), "wb");
                if (g_dumpFile)
                {
                    const uint32_t header[2] = {path, sizeBytes & ~15u};
                    std::fwrite(header, sizeof(header), 1, g_dumpFile);
                    std::fwrite(data, 1, sizeBytes & ~15u, g_dumpFile);
                }
            }
            else if (tick > g_dumpAt + 1u)
            {
                if (g_dumpFile)
                    std::fclose(g_dumpFile);
                g_dumpFile = nullptr;
                g_dumpName.clear();
            }
        }
    }

    static void vsyncLocked(State &s, const RegSnap &snap);

    // GS thread (PS2X_PGS_THREAD=0 turns it off): paraLLEl-GS took ~30% of the VIF1 thread,
    // which also runs the VU1, and that thread is the one the game waits for at each frame.
    // Packets and swaps are copied, in order, into a buffer the GS thread empties.
    namespace
    {
        enum : uint32_t
        {
            kCmdGif = 0,
            kCmdVsync = 1,
        };

        struct CmdHeader
        {
            uint32_t type;
            uint32_t path;
            uint32_t size;
            uint32_t pad;
        };

        struct Worker
        {
            std::mutex mutex;
            std::condition_variable work, space, idle;
            std::vector<uint8_t> pending;
            bool busy = false;
            bool running = false;
            // Swaps queued and not yet shown: the game may run at most kMaxAheadFrames ahead of
            // the GS thread, so a heavy stretch slows the game as before instead of piling up.
            uint32_t queuedVsyncs = 0;
            // Commands enqueued, and handled by the GS thread (drain waits for its own point only,
            // or a steady producer on another thread would keep it waiting).
            uint64_t enqueued = 0;
            uint64_t done = 0;
        };
        constexpr uint32_t kMaxAheadFrames = 2;

        constexpr size_t kMaxPendingBytes = 32u * 1024u * 1024u;
        std::atomic<uint32_t> g_stage{0};

        Worker &worker()
        {
            static Worker *w = new Worker;
            return *w;
        }

        bool threaded()
        {
            static const bool s_threaded = []()
            {
                const char *value = std::getenv("PS2X_PGS_THREAD");
                return !(value && value[0] == '0');
            }();
            return s_threaded;
        }

        void process(const std::vector<uint8_t> &buffer)
        {
            State &s = state();
            size_t offset = 0;
            static uint64_t s_bytes = 0, s_cmds = 0;
            static auto s_since = std::chrono::steady_clock::now();
            static double s_busy = 0.0, s_vsyncMs = 0.0, s_lockMs = 0.0;
            static uint64_t s_vsyncs = 0;
            static size_t s_sinceFlush = 0;
            // Packets that took over 0.3 ms: a flush, a shader build or a wait for the GPU.
            static double s_slowMs = 0.0, s_slowWorst = 0.0;
            static uint64_t s_slowCount = 0;
            const auto t0 = std::chrono::steady_clock::now();
            while (offset + sizeof(CmdHeader) <= buffer.size())
            {
                // One command at a time: the window thread takes finished frames in between.
                const auto l0 = std::chrono::steady_clock::now();
                std::lock_guard<std::mutex> lock(s.mutex);
                s_lockMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - l0).count();
                CmdHeader header;
                std::memcpy(&header, buffer.data() + offset, sizeof(header));
                const uint8_t *payload = buffer.data() + offset + sizeof(header);
                g_stage.store(header.type + 1u);
                if (header.type == kCmdGif)
                {
                    const auto g0 = std::chrono::steady_clock::now();
                    gifTransferLocked(s, header.path, payload, header.size);
                    const double ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - g0).count();
                    if (ms > 0.3)
                    {
                        s_slowMs += ms;
                        s_slowCount++;
                        s_slowWorst = std::max(s_slowWorst, ms);
                    }
                    // Without swaps (loading screens) the sync path still flushed each time the
                    // window thread latched a frame; without that the GS batch grows and slows.
                    s_sinceFlush += header.size + 64u;
                    if (s_sinceFlush >= 2u * 1024u * 1024u && s.started)
                    {
                        s.gs.flush();
                        s_sinceFlush = 0;
                    }
                }
                else if (header.type == kCmdVsync)
                {
                    RegSnap snap;
                    std::memcpy(&snap, payload, sizeof(snap));
                    const auto v0 = std::chrono::steady_clock::now();
                    vsyncLocked(s, snap);
                    s_sinceFlush = 0;
                    s_vsyncMs += std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - v0).count();
                    s_vsyncs++;
                    Worker &w = worker();
                    {
                        std::lock_guard<std::mutex> wl(w.mutex);
                        if (w.queuedVsyncs)
                            --w.queuedVsyncs;
                    }
                    w.space.notify_all();
                }
                offset += sizeof(header) + ((header.size + 15u) & ~15u);
                s_cmds++;
            }
            s_bytes += buffer.size();
            const auto t1 = std::chrono::steady_clock::now();
            s_busy += std::chrono::duration<double, std::milli>(t1 - t0).count();
            static const bool s_perf = std::getenv("PS2X_PERF_LOG") != nullptr;
            if (s_perf && t1 - s_since > std::chrono::seconds(5))
            {
                const double secs = std::chrono::duration<double>(t1 - s_since).count();
                std::fprintf(stderr, "[pgs-thread] per s: %.1f MB, %.0f commands, busy %.0f ms (swaps %.0f taking %.0f ms, frame copy %.0f ms, lock waits %.0f ms, slow packets %.0f taking %.0f ms, worst %.1f ms)\n",
                             s_bytes / 1048576.0 / secs, s_cmds / secs, s_busy / secs, s_vsyncs / secs, s_vsyncMs / secs,
                             g_copyMs / secs, s_lockMs / secs, s_slowCount / secs, s_slowMs / secs, s_slowWorst);
                // The first heavy stretch of a session profiles itself for 8 s.
                static bool s_profiled = false;
                if (!s_profiled && s_vsyncs / secs > 40.0 && s_busy / secs > 750.0 && !std::getenv("PS2X_PROFILE"))
                {
                    s_profiled = true;
                    std::fprintf(stderr, "[perfil] trecho pesado: 8 s em logs/perfil_pesado.txt\n");
                    const auto dir = PS2Runtime::getIoPaths().elfDirectory.parent_path() / "logs";
                    const std::string name = "perfil_pesado_" + std::to_string(std::time(nullptr));
                    ps2StartSamplingProfiler(8.0, (dir / (name + ".txt")).string(), (dir / (name + "_raw.txt")).string());
                }
                s_slowMs = s_slowWorst = 0.0;
                s_slowCount = 0;
                g_copyMs = 0.0;
                s_bytes = s_cmds = s_vsyncs = 0;
                s_busy = s_vsyncMs = s_lockMs = 0.0;
                s_since = t1;
            }
        }

        void workerLoop()
        {
            Worker &w = worker();
            std::vector<uint8_t> working;
            uint64_t batchEnd = 0;
            for (;;)
            {
                {
                    std::unique_lock<std::mutex> lock(w.mutex);
                    w.work.wait(lock, [&]() { return !w.pending.empty(); });
                    working.swap(w.pending);
                    w.busy = true;
                    batchEnd = w.enqueued;
                }
                w.space.notify_all();
                g_stage.store(10u);
                process(working);
                g_stage.store(0u);
                working.clear();
                {
                    std::lock_guard<std::mutex> lock(w.mutex);
                    w.busy = false;
                    w.done = batchEnd;
                }
                w.idle.notify_all();
            }
        }

        void enqueue(uint32_t type, uint32_t path, const void *data, uint32_t size)
        {
            Worker &w = worker();
            std::unique_lock<std::mutex> lock(w.mutex);
            if (!w.running)
            {
                w.running = true;
                std::thread(workerLoop).detach();
            }
            // A swap never waits: the window thread latches the picture too, and must not stall.
            while (type != kCmdVsync &&
                   !w.space.wait_for(lock, std::chrono::seconds(2), [&]() {
                       return w.pending.size() < kMaxPendingBytes && w.queuedVsyncs < kMaxAheadFrames;
                   }))
                std::fprintf(stderr, "[pgs-thread] enqueue waits: pending=%zu busy=%d stage=%u\n", w.pending.size(), w.busy, g_stage.load());
            if (type == kCmdVsync)
                ++w.queuedVsyncs;
            ++w.enqueued;
            const CmdHeader header = {type, path, size, 0u};
            const size_t at = w.pending.size();
            w.pending.resize(at + sizeof(header) + ((size + 15u) & ~15u));
            std::memcpy(w.pending.data() + at, &header, sizeof(header));
            std::memcpy(w.pending.data() + at + sizeof(header), data, size);
            const bool wasEmpty = at == 0u;
            lock.unlock();
            if (wasEmpty)
                w.work.notify_one();
        }

        // Waits until the GS thread has handled everything queued so far.
        void drain()
        {
            if (!threaded())
                return;
            Worker &w = worker();
            std::unique_lock<std::mutex> lock(w.mutex);
            const uint64_t target = w.enqueued;
            while (!w.idle.wait_for(lock, std::chrono::seconds(2), [&]() { return w.done >= target; }))
                std::fprintf(stderr, "[pgs-thread] drain waits: pending=%zu busy=%d stage=%u\n", w.pending.size(), w.busy, g_stage.load());
        }
    }

    void gifTransfer(uint32_t path, const uint8_t *data, uint32_t sizeBytes)
    {
        if (!data || sizeBytes < 16u || path > PathHost || !active())
            return;
        if (threaded())
        {
            enqueue(kCmdGif, path, data, sizeBytes & ~15u);
            return;
        }
        State &s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        gifTransferLocked(s, path, data, sizeBytes);
    }

    void requestGifDump(unsigned long tick, const std::string &file)
    {
        State &s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        g_dumpAt = tick;
        g_dumpName = file;
    }

    void vsync()
    {
        if (!active())
            return;
        ++g_pgsVsyncCount;
        updateButtonIcons();
        State &s = state();
        GSRegisters *regs = g_regs.load();
        if (!regs)
            return;
        const RegSnap snap = snapRegisters(regs);
        if (threaded())
        {
            enqueue(kCmdVsync, 0u, &snap, sizeof(snap));
            return;
        }
        std::lock_guard<std::mutex> lock(s.mutex);
        vsyncLocked(s, snap);
    }

    // A swap waits for the GPU when it is behind: ~3 ms each in ordinary fights, 8-12 ms when the
    // boss fills the screen with smoke and the game drops to 14-20 of 25 frames. Half a second of
    // that halves the samples; they come back after 8 s of light swaps (longer if it was too soon).
    static void adaptSamplesLocked(State &s, double swapMs)
    {
        if (!s.autoSamples)
            return;
        static const bool s_test = []() { const char *v = std::getenv("PS2X_PGS_AUTO"); return v && std::strcmp(v, "test") == 0; }();
        static double s_sum = 0.0;
        static uint32_t s_count = 0, s_calm = 0, s_needed = 400, s_sinceBack = 0;
        s_sum += swapMs;
        ++s_sinceBack;
        if (++s_count < 25u)
            return;
        const double average = s_sum / s_count;
        s_sum = 0.0;
        s_count = 0;
        s_calm = average < 3.6 ? s_calm + 25u : 0u;
        const bool change = s_test ? (s_sinceBack >= 150u) : s.fewSamples ? s_calm >= s_needed : average > 6.5;
        if (!change)
            return;
        if (!s.fewSamples)
            s_needed = s_sinceBack < 1500u ? std::min(s_needed * 2u, 3000u) : 400u;
        s.fewSamples = !s.fewSamples;
        s_calm = 0;
        s_sinceBack = 0;
        const auto t0 = std::chrono::steady_clock::now();
        s.gs.set_super_sampling_rate(s.fewSamples ? SuperSampling::X4 : SuperSampling::X8, true, s.sampledTextures);
        std::fprintf(stderr, "[pgs] %d samples per pixel (swaps %.1f ms, change took %.1f ms)\n", s.fewSamples ? 4 : 8, average,
                     std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    }

    static void vsyncLocked(State &s, const RegSnap &snap)
    {
        if (!startLocked(s) || !s.regs)
            return;
        const auto began = std::chrono::steady_clock::now();
        s.gs.flush();
        copyPrivilegedLocked(s, &snap);
        VSyncInfo info = {};
        info.phase = s.field ^= 1u;
        info.dst_layout = VK_IMAGE_LAYOUT_READ_ONLY_OPTIMAL;
        info.dst_stage = VK_PIPELINE_STAGE_FRAGMENT_SHADER_BIT;
        info.dst_access = VK_ACCESS_2_SHADER_SAMPLED_READ_BIT;
        info.force_progressive = true;
        info.anti_blur = true;
        info.overscan = false;
        info.crtc_offsets = false;
        info.adapt_to_internal_horizontal_resolution = false;
        info.raw_circuit_scanout = true;
        info.high_resolution_scanout = s.scanoutShift >= 1u;
        // Ben 10: o paraLLEl-GS oficial (Arntzen-Software) nao tem high_resolution_scanout_shift
        // (so o fork usado pelo DevilKings); sem ele a escala 4x faz o scanout em 2x.
        // Field mode: hand the field over as drawn and let the presentation weave it, which
        // finds the field order from the picture. paraLLEl-GS's own deinterlacer needs the
        // phase of each field, and a game running below 60 frames per second does not show
        // its fields in VSync order, so the picture bobs.
        const bool field = (snap.smode2 & 3u) == 3u;
        info.skip_deinterlace = field;
        const ScanoutResult result = s.gs.vsync(info);
        static const bool s_trace = std::getenv("PS2X_PGS_TRACE") != nullptr;
        static uint32_t s_swaps = 0;
        if (s_trace && (s_swaps++ % 300u) == 0u)
        {
            std::fprintf(stderr,
                         "[pgs] swap %u: pmode=%llx smode1=%llx smode2=%llx dispfb1=%llx display1=%llx dispfb2=%llx "
                         "display2=%llx -> image %ux%u internal %ux%u mode %ux%u\n",
                         s_swaps, (unsigned long long)snap.pmode, (unsigned long long)snap.smode1,
                         (unsigned long long)snap.smode2, (unsigned long long)snap.dispfb1,
                         (unsigned long long)snap.display1, (unsigned long long)snap.dispfb2,
                         (unsigned long long)snap.display2, result.image ? result.image->get_width() : 0u,
                         result.image ? result.image->get_height() : 0u, result.internal_width, result.internal_height,
                         result.mode_width, result.mode_height);
        }
        if (result.image)
            readbackLocked(s, result, field);
        adaptSamplesLocked(s, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - began).count());
        static const bool s_perf = std::getenv("PS2X_PERF_LOG") != nullptr;
        if (s_perf && ++s.statVsyncs >= 250u)
        {
            std::fprintf(stderr, "[pgs-frames] vsyncs=%u taken=%u busy_drops=%u overflow_drops=%u queued=%zu\n",
                         s.statVsyncs, s.statTaken, s.statBusyDrops, s.statOverflowDrops, s.ready.size());
            s.statVsyncs = s.statTaken = s.statBusyDrops = s.statOverflowDrops = 0;
        }
    }

    bool takeFrame(std::vector<uint8_t> &rgba, uint32_t &width, uint32_t &height, bool &field)
    {
        State &s = state();
        std::lock_guard<std::mutex> lock(s.readyMutex);
        if (s.ready.empty())
            return false;
        State::Frame &front = s.ready.front();
        rgba.swap(front.rgba);
        width = front.width;
        height = front.height;
        field = front.field;
        // O buffer antigo do chamador volta para reuso.
        if (!front.rgba.empty() && s.spare.size() < State::kMaxQueued)
            s.spare.push_back(std::move(front.rgba));
        s.ready.pop_front();
        s.statTaken++;
        return true;
    }

    bool readVram(uint8_t *dst, uint32_t sizeBytes)
    {
        if (!dst || !active())
            return false;
        drain();
        State &s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        if (!startLocked(s))
            return false;
        s.gs.flush();
        const size_t size = std::min<size_t>(sizeBytes, 4u * 1024u * 1024u);
        const void *vram = s.gs.map_vram_read(0, size);
        if (!vram)
            return false;
        std::memcpy(dst, vram, size);
        return true;
    }

    void shutdown()
    {
        drain();
        State &s = state();
        std::lock_guard<std::mutex> lock(s.mutex);
        if (s.started)
            s.device.wait_idle();
    }
    void setTextureLanguageDir(const std::string &dir)
    {
        ParallelGS::TextureReplacement::request_language(dir);
    }
}
