#include "runtime/ps2_hd_video.h"
#include "runtime/ps2_settings.h"

#include "raylib.h"

#include <algorithm>
#include <cctype>
#include <condition_variable>
#include <cstdio>
#include <cstdlib>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#if PS2X_HAS_FFMPEG
extern "C"
{
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswscale/swscale.h>
}
#endif

namespace ps2x::hdvideo
{
    namespace
    {
        struct Shared
        {
            std::mutex mutex;
            std::condition_variable wake;
            std::filesystem::path folder;
            std::string name;      // movie on screen, empty when none
            uint64_t generation = 0; // bumped when the movie changes
            uint32_t frame = 0;    // current frame of the game's movie, from 1
            bool threadStarted = false;

            // Decoder output.
            std::vector<uint8_t> rgba;
            int width = 0;
            int height = 0;
            uint32_t readyFrame = 0; // frame (from 1) held in rgba, 0 = none
            uint64_t readyGeneration = 0;
            bool readyNew = false;
            bool missing = false; // no HD file for the current movie
        };

        Shared &shared()
        {
            static Shared s;
            return s;
        }

        std::string lower(std::string text)
        {
            for (char &c : text)
                c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
            return text;
        }

#if PS2X_HAS_FFMPEG
        // One open HD file, decoded front to back.
        struct Decoder
        {
            AVFormatContext *format = nullptr;
            AVCodecContext *codec = nullptr;
            SwsContext *scale = nullptr;
            AVPacket *packet = nullptr;
            AVFrame *frame = nullptr;
            int stream = -1;
            bool flushing = false;
            uint32_t decoded = 0; // frames decoded so far

            ~Decoder() { close(); }

            void close()
            {
                sws_freeContext(scale);
                scale = nullptr;
                av_frame_free(&frame);
                av_packet_free(&packet);
                avcodec_free_context(&codec);
                avformat_close_input(&format);
                stream = -1;
                flushing = false;
                decoded = 0;
            }

            bool open(const std::filesystem::path &file)
            {
                close();
                const std::string path = file.string();
                if (avformat_open_input(&format, path.c_str(), nullptr, nullptr) < 0)
                    return false;
                if (avformat_find_stream_info(format, nullptr) < 0)
                    return false;
                const AVCodec *decoder = nullptr;
                stream = av_find_best_stream(format, AVMEDIA_TYPE_VIDEO, -1, -1, &decoder, 0);
                if (stream < 0 || !decoder)
                    return false;
                codec = avcodec_alloc_context3(decoder);
                if (!codec || avcodec_parameters_to_context(codec, format->streams[stream]->codecpar) < 0)
                    return false;
                codec->thread_count = 0;
                if (avcodec_open2(codec, decoder, nullptr) < 0)
                    return false;
                packet = av_packet_alloc();
                frame = av_frame_alloc();
                return packet && frame;
            }

            // Decodes the next frame into this->frame; false at the end of the file.
            bool next()
            {
                for (;;)
                {
                    const int got = avcodec_receive_frame(codec, frame);
                    if (got == 0)
                    {
                        ++decoded;
                        return true;
                    }
                    if (got != AVERROR(EAGAIN))
                        return false;
                    if (flushing)
                        return false;
                    const int read = av_read_frame(format, packet);
                    if (read < 0)
                    {
                        flushing = true;
                        avcodec_send_packet(codec, nullptr);
                        continue;
                    }
                    if (packet->stream_index == stream)
                        avcodec_send_packet(codec, packet);
                    av_packet_unref(packet);
                }
            }

            void toRgba(std::vector<uint8_t> &out, int &width, int &height)
            {
                width = frame->width;
                height = frame->height;
                scale = sws_getCachedContext(scale, width, height, static_cast<AVPixelFormat>(frame->format), width,
                                             height, AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
                out.resize(static_cast<size_t>(width) * height * 4);
                uint8_t *planes[1] = {out.data()};
                const int strides[1] = {width * 4};
                sws_scale(scale, frame->data, frame->linesize, 0, height, planes, strides);
            }
        };

        std::filesystem::path findFile(const std::filesystem::path &folder, const std::string &name)
        {
            for (const char *extension : {".mkv", ".mp4"})
            {
                const std::filesystem::path file = folder / (lower(name) + extension);
                std::error_code ec;
                if (std::filesystem::exists(file, ec))
                    return file;
            }
            return {};
        }

        void decoderThread()
        {
            Shared &s = shared();
            Decoder decoder;
            std::vector<uint8_t> buffer;
            uint64_t generation = 0;
            std::string name;
            bool opened = false;
            bool ended = false;
            uint32_t lastTarget = 0;
            for (;;)
            {
                uint32_t target = 0;
                {
                    std::unique_lock<std::mutex> lock(s.mutex);
                    // Sleep while there is nothing to decode: no movie, no file, the file ended,
                    // or the newest frame is already ready.
                    s.wake.wait(lock, [&]
                                { return s.generation != generation ||
                                         (opened && !s.name.empty() && s.frame != lastTarget); });
                    if (s.generation != generation)
                    {
                        generation = s.generation;
                        name = s.name;
                        lock.unlock();
                        opened = false;
                        ended = false;
                        lastTarget = 0;
                        decoder.close();
                        bool missing = false;
                        if (!name.empty())
                        {
                            const std::filesystem::path file = findFile(s.folder, name);
                            opened = !file.empty() && decoder.open(file);
                            missing = !opened;
                            std::fprintf(stderr, "[hd-video] %s: %s%c", name.c_str(),
                                         opened ? file.string().c_str() : "sem arquivo HD, mostra o original", 10);
                        }
                        lock.lock();
                        if (s.generation == generation)
                        {
                            s.missing = missing;
                            s.readyFrame = 0;
                            s.readyNew = false;
                        }
                        continue;
                    }
                    target = s.frame;
                    lastTarget = target;
                }
                // The game went back (a movie restarted with the same name): start over.
                if (target + 2 < decoder.decoded)
                {
                    const std::filesystem::path file = findFile(s.folder, name);
                    opened = !file.empty() && decoder.open(file);
                    ended = !opened;
                    continue;
                }
                // Decode up to the game's frame; convert only the one that will be shown.
                while (decoder.decoded < target)
                {
                    if (!decoder.next())
                    {
                        ended = true;
                        break;
                    }
                }
                if (ended && decoder.decoded < target)
                    continue;
                int width = 0;
                int height = 0;
                decoder.toRgba(buffer, width, height);
                std::lock_guard<std::mutex> lock(s.mutex);
                if (s.generation != generation)
                    continue;
                s.rgba.swap(buffer);
                s.width = width;
                s.height = height;
                s.readyFrame = decoder.decoded;
                s.readyGeneration = generation;
                s.readyNew = true;
            }
        }
#endif

        // Where the game puts its movie inside the picture, as fractions (x, y, width, height).
        struct Placement
        {
            float x = 0.0f, y = 0.0f, width = 1.0f, height = 1.0f;
        };

        Placement placement()
        {
            static const Placement p = []
            {
                Placement result;
                if (const char *text = std::getenv("PS2X_HD_VIDEO_RECT"))
                    std::sscanf(text, "%f,%f,%f,%f", &result.x, &result.y, &result.width, &result.height);
                return result;
            }();
            return p;
        }

        Texture2D g_texture{};
    }

    void setFolder(const std::filesystem::path &folder)
    {
        Shared &s = shared();
        std::lock_guard<std::mutex> lock(s.mutex);
        s.folder = folder;
    }

    void report(const char *name, uint32_t frame, uint32_t frames)
    {
        (void)frames;
#if PS2X_HAS_FFMPEG
        Shared &s = shared();
        const std::string wanted = name ? name : "";
        bool notify = false;
        {
            std::lock_guard<std::mutex> lock(s.mutex);
            if (wanted != s.name)
            {
                s.name = wanted;
                ++s.generation;
                s.frame = 0;
                notify = true;
                if (!s.threadStarted && !wanted.empty())
                {
                    s.threadStarted = true;
                    std::thread(decoderThread).detach();
                }
            }
            if (frame != s.frame)
            {
                s.frame = frame;
                notify = true;
            }
        }
        if (notify)
            s.wake.notify_one();
#else
        (void)name;
        (void)frame;
#endif
    }

    bool draw(float x, float y, float width, float height)
    {
        Shared &s = shared();
        if (!ps2x::settings::getBool("video", "hd_videos"))
            return false;
        std::lock_guard<std::mutex> lock(s.mutex);
        if (s.name.empty() || s.missing || s.readyGeneration != s.generation || s.readyFrame == 0)
            return false;
        if (s.readyNew)
        {
            if (!IsTextureValid(g_texture) || g_texture.width != s.width || g_texture.height != s.height)
            {
                if (IsTextureValid(g_texture))
                    UnloadTexture(g_texture);
                Image image{};
                image.data = s.rgba.data();
                image.width = s.width;
                image.height = s.height;
                image.mipmaps = 1;
                image.format = PIXELFORMAT_UNCOMPRESSED_R8G8B8A8;
                g_texture = LoadTextureFromImage(image);
                SetTextureFilter(g_texture, TEXTURE_FILTER_BILINEAR);
            }
            else
            {
                UpdateTexture(g_texture, s.rgba.data());
            }
            s.readyNew = false;
        }
        // A frame far behind the game's (decoder still catching up) would show the wrong picture.
        if (!IsTextureValid(g_texture) || s.readyFrame + 3 < s.frame)
            return false;
        // The game's movies are 4:3 ("playing full screen movie"); on a wider picture the
        // original is stretched, the HD one keeps its shape with black bars at the sides.
        const Placement p = placement();
        float areaX = x + p.x * width;
        float areaY = y + p.y * height;
        float areaW = p.width * width;
        float areaH = p.height * height;
        DrawRectangleRec(Rectangle{areaX, areaY, areaW, areaH}, BLACK);
        Rectangle src{0.0f, 0.0f, static_cast<float>(g_texture.width), static_cast<float>(g_texture.height)};
        const std::string fit = ps2x::settings::get("video", "video_fit");
        if (areaW > areaH * (4.0f / 3.0f) + 1.0f && fit == "fill")
        {
            // Fill the width: keep the middle band of the 4:3 picture, cutting top and bottom.
            const float keep = src.height * (areaH * (4.0f / 3.0f) / areaW);
            src.y = (src.height - keep) * 0.5f;
            src.height = keep;
        }
        else if (areaW > areaH * (4.0f / 3.0f) + 1.0f && fit != "stretch")
        {
            const float w = areaH * (4.0f / 3.0f);
            areaX += (areaW - w) * 0.5f;
            areaW = w;
        }
        const Rectangle dst{areaX, areaY, areaW, areaH};
        DrawTexturePro(g_texture, src, dst, Vector2{0.0f, 0.0f}, 0.0f, WHITE);
        return true;
    }

    std::string current(uint32_t &frame)
    {
        Shared &s = shared();
        std::lock_guard<std::mutex> lock(s.mutex);
        frame = s.frame;
        return s.name;
    }
}
