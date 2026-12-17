#include "runtime/ps2_pad.h"
#include "ps2_host_backend.h"
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <string>
#include <utility>
#include <vector>
#include "runtime/ps2_settings.h"

namespace ps2x::iop
{
    uint16_t padMotors() noexcept; // ps2xIOP, iop_sio2.cpp
}

// Motors set through the EE pad library (scePadSetActDirect); the IOP pad driver path is ps2x::iop::padMotors.
static std::atomic<uint16_t> g_eePadMotors{0u};
void ps2xSetPadMotors(uint16_t motors)
{
    g_eePadMotors.store(motors, std::memory_order_relaxed);
}

#if defined(_WIN32)
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#define NOGDI
#define NOUSER
#include <windows.h>
#include <cfgmgr32.h>
#include <hidsdi.h>
#include <condition_variable>
#include <mutex>
#include <thread>
#pragma comment(lib, "cfgmgr32.lib")
#pragma comment(lib, "hid.lib")
namespace
{
    // Rumble for PlayStation controllers (DualShock 4, DualSense and DS4 clones), which
    // XInput does not reach: output reports written straight to the HID device, on a
    // worker thread so a slow (Bluetooth) write never stalls the game.
    class HidRumble
    {
    public:
        static HidRumble &get()
        {
            static HidRumble s;
            return s;
        }
        void set(uint8_t large, uint8_t small)
        {
            {
                std::lock_guard<std::mutex> lock(m_mutex);
                m_large = large;
                m_small = small;
                m_dirty = true;
            }
            m_cv.notify_one();
        }

    private:
        enum class Kind { None, Ds4Usb, Ds4Bt, DualSenseUsb, DualSenseBt };
        struct Device
        {
            HANDLE handle = INVALID_HANDLE_VALUE;
            Kind kind = Kind::None;
            USHORT outLen = 0;
        };

        HidRumble() { std::thread([this] { run(); }).detach(); }

        static uint32_t crc32(const uint8_t *data, size_t len, uint32_t crc = 0xFFFFFFFFu)
        {
            for (size_t i = 0; i < len; ++i)
            {
                crc ^= data[i];
                for (int k = 0; k < 8; ++k)
                    crc = (crc >> 1) ^ (0xEDB88320u & (0u - (crc & 1u)));
            }
            return crc;
        }

        static Kind classify(USHORT vid, USHORT pid, USHORT outLen, const wchar_t *product)
        {
            const bool sony = vid == 0x054C;
            const bool dualSense = sony && (pid == 0x0CE6 || pid == 0x0DF2);
            if (dualSense)
                return outLen >= 78 ? Kind::DualSenseBt : outLen >= 48 ? Kind::DualSenseUsb : Kind::None;
            const bool ds4 = (sony && (pid == 0x05C4 || pid == 0x09CC || pid == 0x0BA0)) ||
                             (product && std::wcsstr(product, L"Wireless Controller") != nullptr);
            if (ds4)
                return outLen >= 78 ? Kind::Ds4Bt : outLen >= 32 ? Kind::Ds4Usb : Kind::None;
            return Kind::None;
        }

        std::vector<Device> scan()
        {
            std::vector<Device> found;
            GUID guid;
            HidD_GetHidGuid(&guid);
            ULONG chars = 0;
            if (CM_Get_Device_Interface_List_SizeW(&chars, &guid, nullptr, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || chars < 2)
                return found;
            std::vector<wchar_t> list(chars);
            if (CM_Get_Device_Interface_ListW(&guid, nullptr, list.data(), chars, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS)
                return found;
            for (const wchar_t *path = list.data(); *path; path += std::wcslen(path) + 1)
            {
                HANDLE h = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                       nullptr, OPEN_EXISTING, 0, nullptr);
                if (h == INVALID_HANDLE_VALUE)
                    continue;
                HIDD_ATTRIBUTES attr{};
                attr.Size = sizeof(attr);
                PHIDP_PREPARSED_DATA pre = nullptr;
                HIDP_CAPS caps{};
                bool ok = HidD_GetAttributes(h, &attr) && HidD_GetPreparsedData(h, &pre);
                if (ok)
                {
                    ok = HidP_GetCaps(pre, &caps) == HIDP_STATUS_SUCCESS;
                    HidD_FreePreparsedData(pre);
                }
                wchar_t product[128] = {};
                if (ok)
                    HidD_GetProductString(h, product, sizeof(product));
                const bool gamepad = ok && caps.UsagePage == 0x01 && (caps.Usage == 0x04 || caps.Usage == 0x05);
                const Kind kind = gamepad ? classify(attr.VendorID, attr.ProductID, caps.OutputReportByteLength, product) : Kind::None;
                if (gamepad)
                    std::fprintf(stderr, "[vibracao] controle HID %04x:%04x '%ls' relatorio de saida=%u bytes -> %s\n",
                                 attr.VendorID, attr.ProductID, product, caps.OutputReportByteLength,
                                 kind == Kind::None ? "sem suporte" : "vibracao direta");
                if (kind == Kind::None)
                {
                    CloseHandle(h);
                    continue;
                }
                found.push_back({h, kind, caps.OutputReportByteLength});
            }
            return found;
        }

        static bool write(const Device &d, uint8_t large, uint8_t small)
        {
            std::vector<uint8_t> r(d.outLen, 0);
            switch (d.kind)
            {
            case Kind::Ds4Usb:
                r[0] = 0x05; r[1] = 0x01; // rumble only
                r[4] = small; r[5] = large;
                break;
            case Kind::Ds4Bt:
                r[0] = 0x11; r[1] = 0xC0; r[3] = 0x01;
                r[6] = small; r[7] = large;
                break;
            case Kind::DualSenseUsb:
                r[0] = 0x02; r[1] = 0x03; // compatible vibration
                r[3] = small; r[4] = large;
                break;
            case Kind::DualSenseBt:
                r[0] = 0x31; r[1] = 0x02; r[2] = 0x03;
                r[4] = small; r[5] = large;
                break;
            default:
                return false;
            }
            if (d.kind == Kind::Ds4Bt || d.kind == Kind::DualSenseBt)
            {
                const uint8_t seed = 0xA2;
                uint32_t crc = crc32(&seed, 1);
                crc = ~crc32(r.data(), 74, crc);
                std::memcpy(&r[74], &crc, 4);
            }
            DWORD written = 0;
            if (WriteFile(d.handle, r.data(), static_cast<DWORD>(r.size()), &written, nullptr))
                return true;
            return HidD_SetOutputReport(d.handle, r.data(), static_cast<ULONG>(r.size())) != FALSE;
        }

        void run()
        {
            std::vector<Device> devices = scan();
            for (;;)
            {
                uint8_t large, small;
                {
                    std::unique_lock<std::mutex> lock(m_mutex);
                    m_cv.wait(lock, [this] { return m_dirty; });
                    m_dirty = false;
                    large = m_large;
                    small = m_small;
                }
                if (devices.empty())
                    devices = scan(); // a controller plugged in after start-up
                static int s_logged = 0;
                for (const Device &d : devices)
                {
                    const bool ok = write(d, large, small);
                    if ((large | small) && s_logged < 5)
                    {
                        ++s_logged;
                        std::fprintf(stderr, "[vibracao] HID forte=%u fraco=%u -> %s\n", large, small, ok ? "ok" : "falhou");
                    }
                }
            }
        }

        std::mutex m_mutex;
        std::condition_variable m_cv;
        uint8_t m_large = 0, m_small = 0;
        bool m_dirty = false;
    };

    // Rumble through XInput, loaded at run time so the exe still starts without it.
    // PS2X_VIBRATION=0 turns it off.
    struct XinputVibration
    {
        WORD left;
        WORD right;
    };
    using XInputSetStateFn = DWORD(WINAPI *)(DWORD, XinputVibration *);
    using XInputGetStateFn = DWORD(WINAPI *)(DWORD, void *);

    // The raylib gamepad index need not be the XInput slot (other devices, a pad that
    // reconnected): use that slot if connected, else the first connected XInput pad.
    int xinputSlotFor(int gamepad, XInputGetStateFn getState)
    {
        if (!getState)
            return gamepad;
        unsigned char state[16];
        if (gamepad >= 0 && gamepad <= 3 && getState(static_cast<DWORD>(gamepad), state) == 0u)
            return gamepad;
        for (int slot = 0; slot < 4; ++slot)
            if (getState(static_cast<DWORD>(slot), state) == 0u)
                return slot;
        return -1;
    }

    void updateHostRumble(int gamepad)
    {
        static XInputSetStateFn setState = nullptr;
        static XInputGetStateFn getState = nullptr;
        static bool tried = false;
        static bool enabled = true;
        static uint16_t last = 0xFFFFu;
        static int lastPad = -1;
        if (!tried)
        {
            tried = true;
            const char *env = std::getenv("PS2X_VIBRATION");
            enabled = !(env && env[0] == '0');
            HMODULE lib = LoadLibraryA("xinput1_4.dll");
            if (!lib)
                lib = LoadLibraryA("xinput9_1_0.dll");
            if (lib)
            {
                setState = reinterpret_cast<XInputSetStateFn>(reinterpret_cast<void *>(GetProcAddress(lib, "XInputSetState")));
                getState = reinterpret_cast<XInputGetStateFn>(reinterpret_cast<void *>(GetProcAddress(lib, "XInputGetState")));
            }
        }
        if (!enabled)
            return;
        const uint16_t motors = gamepad >= 0 ? static_cast<uint16_t>(ps2x::iop::padMotors() | g_eePadMotors.load(std::memory_order_relaxed)) : 0u;
        static int lastRaw = -2;
        if (motors == last && gamepad == lastRaw)
            return;
        lastRaw = gamepad;
        // DualShock 2: the small motor is on/off, the large one has 256 levels.
        HidRumble::get().set(static_cast<uint8_t>(motors & 0xFFu), (motors >> 8u) ? 0xFFu : 0u);
        if (!setState)
        {
            last = motors;
            return;
        }
        if (gamepad >= 0)
            gamepad = xinputSlotFor(gamepad, getState);
        if (lastPad >= 0 && lastPad != gamepad)
        {
            XinputVibration off{0, 0};
            setState(static_cast<DWORD>(lastPad), &off);
        }
        // Diagnostico: uma linha no log a cada vez que o jogo liga a vibracao (no maximo 20).
        static int s_logged = 0;
        if (motors != 0u && last == 0u && s_logged < 20)
        {
            ++s_logged;
            std::fprintf(stderr, "[vibracao] jogo ligou os motores (fraco=%u forte=%u) controle=%d xinput=%s\n",
                         motors >> 8u, motors & 0xFFu, gamepad, setState ? "sim" : "nao");
        }
        last = motors;
        lastPad = gamepad;
        if (gamepad < 0 || gamepad > 3)
            return;
        // Left is the heavy motor (large), right the light one (small), as on the DualShock 2.
        XinputVibration v{static_cast<WORD>((motors & 0xFFu) * 257u), static_cast<WORD>((motors >> 8u) * 257u)};
        const DWORD result = setState(static_cast<DWORD>(gamepad), &v);
        static int s_resultLogged = 0;
        if (motors != 0u && s_resultLogged < 3)
        {
            ++s_resultLogged;
            std::fprintf(stderr, "[vibracao] XInputSetState slot=%d resultado=%lu (0 = ok, 1167 = sem controle XInput)\n", gamepad,
                         static_cast<unsigned long>(result));
        }
    }
}
#else
namespace
{
    void updateHostRumble(int) {}
}
#endif

namespace
{
    constexpr uint8_t kPadAnalogMarker = 0x73;
    constexpr uint8_t kPadStickCenterValue = 0x80;

    uint8_t axisByte(float v)
    {
        v = std::clamp(v, -1.0f, 1.0f);
        return static_cast<uint8_t>(std::lround((v + 1.0f) * 127.5f));
    }

    // Modern sticks have a round gate: pushed fully on a diagonal they read about
    // (0.71, 0.71), where a DualShock 2 reaches the corners. Stretch the circle to the
    // square, treat 95% as full tilt and ignore a small resting drift.
    void stickToBytes(float x, float y, uint8_t &outX, uint8_t &outY)
    {
        const float r = std::sqrt((x * x) + (y * y));
        if (r < 0.12f)
        {
            outX = outY = kPadStickCenterValue;
            return;
        }
        const float m = std::max(std::fabs(x), std::fabs(y));
        const float full = std::min(1.0f, (r - 0.12f) / (0.95f - 0.12f));
        outX = axisByte(x * full / m);
        outY = axisByte(y * full / m);
    }

    // One [analogico] line per 50 reads while the left stick or the d-pad is in use:
    // tilt read from the controller, the smallest value sent to the game, d-pad reads.
    void logStickUse(float x, float y, uint8_t bx, uint8_t by, uint16_t btns)
    {
        static int reads = 0, used = 0, dpad = 0, minByte = 999;
        static float minR = 9.0f, maxR = 0.0f;
        const float r = std::sqrt((x * x) + (y * y));
        if (r > 0.3f)
        {
            ++used;
            minR = std::min(minR, r);
            maxR = std::max(maxR, r);
            minByte = std::min(minByte, std::max(std::abs(int(bx) - 128), std::abs(int(by) - 128)));
        }
        if ((btns & 0x00F0u) != 0x00F0u)
            ++dpad;
        if (++reads < 50)
            return;
        if (used || dpad)
            std::fprintf(stderr, "[analogico] usado=%d/50 inclinacao=%.2f..%.2f menor_para_o_jogo=%d/127 direcional=%d/50\n",
                         used, used ? minR : 0.0f, maxR, used ? minByte : 0, dpad);
        reads = used = dpad = 0;
        minByte = 999;
        minR = 9.0f;
        maxR = 0.0f;
    }
    constexpr uint8_t kPadStickCenter = 0x80;

    constexpr uint16_t PAD_LEFT = 0x0080u;
    constexpr uint16_t PAD_DOWN = 0x0040u;
    constexpr uint16_t PAD_RIGHT = 0x0020u;
    constexpr uint16_t PAD_UP = 0x0010u;
    constexpr uint16_t PAD_START = 0x0008u;
    constexpr uint16_t PAD_R3 = 0x0004u;
    constexpr uint16_t PAD_L3 = 0x0002u;
    constexpr uint16_t PAD_SELECT = 0x0001u;
    constexpr uint16_t PAD_SQUARE = 0x8000u;
    constexpr uint16_t PAD_CROSS = 0x4000u;
    constexpr uint16_t PAD_CIRCLE = 0x2000u;
    constexpr uint16_t PAD_TRIANGLE = 0x1000u;
    constexpr uint16_t PAD_R1 = 0x0800u;
    constexpr uint16_t PAD_L1 = 0x0400u;
    constexpr uint16_t PAD_R2 = 0x0200u;
    constexpr uint16_t PAD_L2 = 0x0100u;

    std::atomic<bool> g_player2Allowed{true};
    std::atomic<bool> g_f8WasDown{false};
}

void ps2xPollPlayer2Key()
{
    if (!IsWindowReady())
        return;
    const bool down = IsKeyDown(KEY_F8);
    if (down && !g_f8WasDown.exchange(true))
    {
        const bool allowed = !g_player2Allowed.load();
        g_player2Allowed.store(allowed);
        std::fprintf(stderr, "[pad] F8: jogador 2 %s%c", allowed ? "permitido (precisa de um 2o controle)" : "desligado", 10);
    }
    else if (!down)
    {
        g_f8WasDown.store(false);
    }
}

bool ps2xPlayer2Allowed()
{
    return g_player2Allowed.load();
}

int ps2xHostGamepadForPort(int port)
{
    if (!IsWindowReady() || port < 0 || port > 1)
        return -1;
    if (port == 1 && !g_player2Allowed.load())
        return -1;
    int found = 0;
    for (int i = 0; i < 8; ++i)
    {
        if (IsGamepadAvailable(i))
        {
            if (found == port)
                return i;
            ++found;
        }
    }
    return -1;
}

bool PSPadBackend::readState(int port, int /*slot*/, uint8_t *data, size_t size)
{
    if (!data || size < 32)
        return false;

    std::memset(data, 0, 32);
    data[0] = 0x01;
    data[1] = kPadAnalogMarker;
    data[2] = 0xFF;
    data[3] = 0xFF;
    data[4] = data[5] = data[6] = data[7] = kPadStickCenter;

    uint16_t btns = 0xFFFFu;
    // Player 1 reads the first host gamepad (or the keyboard); player 2 only a second
    // gamepad. The keyboard never drives player 2, so player 2 never turns on by itself.
    const int kGamepad = ps2xHostGamepadForPort(port);
    const bool useGamepad = kGamepad >= 0;
    if (port == 0)
        updateHostRumble(kGamepad);
    if (port != 0 && !useGamepad)
        return false;
    auto clearBit = [&btns](uint16_t mask)
    { btns &= ~mask; };

    if (useGamepad)
    {
        if (IsGamepadButtonDown(kGamepad, GAMEPAD_BUTTON_LEFT_FACE_UP))
            clearBit(PAD_UP);
        if (IsGamepadButtonDown(kGamepad, GAMEPAD_BUTTON_LEFT_FACE_DOWN))
            clearBit(PAD_DOWN);
        if (IsGamepadButtonDown(kGamepad, GAMEPAD_BUTTON_LEFT_FACE_LEFT))
            clearBit(PAD_LEFT);
        if (IsGamepadButtonDown(kGamepad, GAMEPAD_BUTTON_LEFT_FACE_RIGHT))
            clearBit(PAD_RIGHT);
        if (IsGamepadButtonDown(kGamepad, GAMEPAD_BUTTON_RIGHT_FACE_DOWN))
            clearBit(PAD_CROSS);
        if (IsGamepadButtonDown(kGamepad, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT))
            clearBit(PAD_CIRCLE);
        if (IsGamepadButtonDown(kGamepad, GAMEPAD_BUTTON_RIGHT_FACE_LEFT))
            clearBit(PAD_SQUARE);
        if (IsGamepadButtonDown(kGamepad, GAMEPAD_BUTTON_RIGHT_FACE_UP))
            clearBit(PAD_TRIANGLE);
        if (IsGamepadButtonDown(kGamepad, GAMEPAD_BUTTON_LEFT_TRIGGER_1))
            clearBit(PAD_L1);
        if (IsGamepadButtonDown(kGamepad, GAMEPAD_BUTTON_RIGHT_TRIGGER_1))
            clearBit(PAD_R1);
        if (IsGamepadButtonDown(kGamepad, GAMEPAD_BUTTON_LEFT_TRIGGER_2))
            clearBit(PAD_L2);
        if (IsGamepadButtonDown(kGamepad, GAMEPAD_BUTTON_RIGHT_TRIGGER_2))
            clearBit(PAD_R2);
        if (IsGamepadButtonDown(kGamepad, GAMEPAD_BUTTON_MIDDLE_RIGHT))
            clearBit(PAD_START);
        if (IsGamepadButtonDown(kGamepad, GAMEPAD_BUTTON_MIDDLE_LEFT))
            clearBit(PAD_SELECT);
        if (IsGamepadButtonDown(kGamepad, GAMEPAD_BUTTON_LEFT_THUMB))
            clearBit(PAD_L3);
        if (IsGamepadButtonDown(kGamepad, GAMEPAD_BUTTON_RIGHT_THUMB))
            clearBit(PAD_R3);

        const float lx = GetGamepadAxisMovement(kGamepad, GAMEPAD_AXIS_LEFT_X);
        const float ly = GetGamepadAxisMovement(kGamepad, GAMEPAD_AXIS_LEFT_Y);
        const float rx = GetGamepadAxisMovement(kGamepad, GAMEPAD_AXIS_RIGHT_X);
        const float ry = GetGamepadAxisMovement(kGamepad, GAMEPAD_AXIS_RIGHT_Y);
        stickToBytes(lx, ly, data[6], data[7]);
        stickToBytes(rx, ry, data[4], data[5]);
        if (port == 0)
            logStickUse(lx, ly, data[6], data[7], btns);
    }
    else if (port == 0 && !ps2x::settings::inputBlocked())
    {
        // Keyboard bindings from the settings ([controls], the F1 menu), parsed again when
        // the settings change.
        static uint64_t s_version = 0u;
        static std::vector<std::pair<uint16_t, std::vector<int>>> s_bindings;
        const uint64_t version = ps2x::settings::version();
        if (version != s_version)
        {
            s_bindings.clear();
            for (const ps2x::settings::PadButton &button : ps2x::settings::padButtons())
            {
                std::vector<int> keys;
                const std::string list = ps2x::settings::get("controls", button.key);
                size_t begin = 0;
                while (begin <= list.size())
                {
                    size_t comma = list.find(',', begin);
                    if (comma == std::string::npos)
                        comma = list.size();
                    if (const int code = ps2x::settings::keyCode(list.substr(begin, comma - begin)))
                        keys.push_back(code);
                    begin = comma + 1;
                }
                s_bindings.emplace_back(button.bit, std::move(keys));
            }
            s_version = version;
        }
        for (const auto &[bit, keys] : s_bindings)
        {
            for (int key : keys)
            {
                if (IsKeyDown(key))
                {
                    clearBit(bit);
                    break;
                }
            }
        }
    }

    data[2] = static_cast<uint8_t>(btns & 0xFF);
    data[3] = static_cast<uint8_t>(btns >> 8);
    return true;
}
