#include <cmath>
#include <cstdio>
#include <fstream>
#include "Common.h"
#include "runtime/ee_scheduler.h"
#include "runtime/ps2_settings.h"
#include <vector>
#include <string>
#include <cstdlib>
#include "Pad.h"
#include <cstring>

void ps2xSetPadMotors(uint16_t motors); // ps2_pad.cpp

namespace ps2_stubs
{
    namespace
    {
        constexpr uint8_t kPadModeDigital = 0x41;
        constexpr uint8_t kPadModeDualShock = 0x73;
        constexpr uint8_t kPadAnalogCenter = 0x80;
        constexpr int32_t kPadTypeDigital = 4;
        constexpr int32_t kPadTypeDualShock = 7;
        constexpr int32_t kPadStateDisconnected = 0;
        constexpr int32_t kPadStateExecCmd = 5;
        constexpr int32_t kPadStateStable = 6;
        constexpr size_t kPadPortCount = 2;
        constexpr size_t kPadSlotCount = 1;
        // libpad2 (scePad2*) talks to dbcman on the IOP; these handlers serve its sockets from the
        // same host input as libpad.
        constexpr int32_t kPad2StateNoLink = 0;
        constexpr int32_t kPad2StateStable = 1;
        constexpr int32_t kPad2ReadSize = 18;          // buttons, four sticks, twelve pressures
        constexpr int32_t kPad2ButtonProfileSize = 4;  // one bit per DualShock 2 input
        constexpr size_t kPad2SocketCount = 8;
        // libvib: a DualShock 2 has a small on/off motor and a large variable one.
        constexpr uint8_t kVibDualShock2Profile = 0x03;
        constexpr int32_t kVibProfileSize = 1;

        constexpr uint16_t kPadBtnSelect = 1u << 0;
        constexpr uint16_t kPadBtnL3 = 1u << 1;
        constexpr uint16_t kPadBtnR3 = 1u << 2;
        constexpr uint16_t kPadBtnStart = 1u << 3;
        constexpr uint16_t kPadBtnUp = 1u << 4;
        constexpr uint16_t kPadBtnRight = 1u << 5;
        constexpr uint16_t kPadBtnDown = 1u << 6;
        constexpr uint16_t kPadBtnLeft = 1u << 7;
        constexpr uint16_t kPadBtnL2 = 1u << 8;
        constexpr uint16_t kPadBtnR2 = 1u << 9;
        constexpr uint16_t kPadBtnL1 = 1u << 10;
        constexpr uint16_t kPadBtnR1 = 1u << 11;
        constexpr uint16_t kPadBtnTriangle = 1u << 12;
        constexpr uint16_t kPadBtnCircle = 1u << 13;
        constexpr uint16_t kPadBtnCross = 1u << 14;
        constexpr uint16_t kPadBtnSquare = 1u << 15;

        struct PadInputState
        {
            uint16_t buttons = 0xFFFF; // active-low
            uint8_t rx = kPadAnalogCenter;
            uint8_t ry = kPadAnalogCenter;
            uint8_t lx = kPadAnalogCenter;
            uint8_t ly = kPadAnalogCenter;
        };

        struct PadPortState
        {
            bool open = false;
            bool analogMode = false;  // real pads power up DIGITAL (CURID=4, mode 0x41)
            bool pressureEnabled = false;
            bool lastUsedOverride = false;
            bool lastUsedBackend = false;
            bool lastReadOk = false;
            uint16_t buttonMask = 0xFFFFu;
            uint32_t dmaAddr = 0u;
            uint32_t reqState = 0u;
            uint32_t transientState = 0u;
            PadInputState lastInput{};
            uint8_t lastData[32]{};
            uint32_t readCount = 0u;
            uint32_t lastReadDataAddr = 0u;
        };

        std::mutex g_padOverrideMutex;
        std::mutex g_padStateMutex;
        bool g_padOverrideEnabled = false;
        PadInputState g_padOverrideState{};
        PadPortState g_padPorts[kPadPortCount]{};

        struct Pad2Socket
        {
            bool open = false;
            int port = 0;
            int slot = 0;
        };
        Pad2Socket g_pad2Sockets[kPad2SocketCount]{};
        int g_padReadLogCount = 0;

        uint8_t axisToByte(float axis)
        {
            axis = std::clamp(axis, -1.0f, 1.0f);
            const float mapped = (axis + 1.0f) * 127.5f;
            return static_cast<uint8_t>(std::lround(mapped));
        }

        // Modern sticks have a round gate: pushed fully on a diagonal they read about
        // (0.71, 0.71). A DualShock 2 reaches the corners, and games that run only
        // near full tilt (Ben 10) drop to walking on diagonals. Stretch the circle to
        // the square, treat 95% as full tilt and ignore a small resting drift.
        void stickToBytes(float x, float y, uint8_t &outX, uint8_t &outY)
        {
            const float r = std::sqrt((x * x) + (y * y));
            if (r < 0.12f)
            {
                outX = outY = kPadAnalogCenter;
                return;
            }
            const float m = std::max(std::fabs(x), std::fabs(y));
            const float full = std::min(1.0f, (r - 0.12f) / (0.95f - 0.12f));
            const float k = full / m;
            outX = axisToByte(x * k);
            outY = axisToByte(y * k);
        }

        // Linha [analogico] por segundo de jogo com o analogico ou o direcional em uso:
        // menor/maior inclinacao lida do controle, o que foi para o jogo e o direcional.
        void logStickUse(float rawX, float rawY, const PadInputState &state)
        {
            static int reads = 0, used = 0, dpad = 0;
            static float minR = 9.0f, maxR = 0.0f;
            static int minByte = 999;
            const float r = std::sqrt((rawX * rawX) + (rawY * rawY));
            const int dx = std::abs(int(state.lx) - 128), dy = std::abs(int(state.ly) - 128);
            if (r > 0.3f)
            {
                ++used;
                minR = std::min(minR, r);
                maxR = std::max(maxR, r);
                minByte = std::min(minByte, std::max(dx, dy));
            }
            if ((state.buttons & (kPadBtnUp | kPadBtnDown | kPadBtnLeft | kPadBtnRight)) !=
                (kPadBtnUp | kPadBtnDown | kPadBtnLeft | kPadBtnRight))
                ++dpad;
            if (++reads < 50)
                return;
            if (used || dpad)
                std::fprintf(stderr, "[analogico] usado=%d/50 inclinacao=%.2f..%.2f menor_para_o_jogo=%d/127 direcional=%d/50\n",
                             used, used ? minR : 0.0f, maxR, used ? minByte : 0, dpad);
            reads = used = dpad = 0;
            minR = 9.0f;
            maxR = 0.0f;
            minByte = 999;
        }

        void setButton(PadInputState &state, uint16_t mask, bool pressed)
        {
            if (pressed)
            {
                state.buttons = static_cast<uint16_t>(state.buttons & ~mask);
            }
        }

        // PS2X_PAD_SCRIPT="from-to:BTN+BTN;..." presses buttons on port 0 for
        // the given VSync tick ranges, e.g. "1700-1730:LEFT;1760-1790:CROSS".
        // LXP/LXN/LYP/LYN push the left stick right/left/down/up.
        // Lets automated runs drive menus without host keyboard focus.
        // PS2X_PAD_SCRIPT_CLOCK=frames counts the game's frames (display swaps)
        // instead: on a slower host, loading takes more VSyncs, but the presses
        // still come at the same point of the game.
        struct PadScriptStep
        {
            uint64_t from = 0u;
            uint64_t to = 0u;
            uint16_t mask = 0u;
            uint8_t stick = 0u; // bits: 1 LX+ (direita), 2 LX- (esquerda), 4 LY+ (baixo), 8 LY- (cima)
        };

        void parseButtons(const std::string &item, PadScriptStep &step)
        {
            static const std::pair<const char *, uint16_t> kNames[] = {
                {"UP", kPadBtnUp}, {"DOWN", kPadBtnDown}, {"LEFT", kPadBtnLeft}, {"RIGHT", kPadBtnRight},
                {"CROSS", kPadBtnCross}, {"CIRCLE", kPadBtnCircle}, {"SQUARE", kPadBtnSquare},
                {"TRIANGLE", kPadBtnTriangle}, {"START", kPadBtnStart}, {"SELECT", kPadBtnSelect},
                {"L1", kPadBtnL1}, {"R1", kPadBtnR1}, {"L2", kPadBtnL2}, {"R2", kPadBtnR2},
                {"L3", kPadBtnL3}, {"R3", kPadBtnR3}};
            size_t namePos = 0u;
            while (namePos < item.size())
            {
                const size_t nameEnd = std::min(item.find('+', namePos), item.size());
                const std::string name = item.substr(namePos, nameEnd - namePos);
                // Analogico esquerdo: LXP/LXN (direita/esquerda), LYP/LYN (baixo/cima).
                if (name == "LXP") step.stick |= 1u;
                if (name == "LXN") step.stick |= 2u;
                if (name == "LYP") step.stick |= 4u;
                if (name == "LYN") step.stick |= 8u;
                for (const auto &[label, mask] : kNames)
                {
                    if (name == label)
                    {
                        step.mask = static_cast<uint16_t>(step.mask | mask);
                    }
                }
                namePos = nameEnd + 1u;
            }
        }

        const std::vector<PadScriptStep> &padScript()
        {
            static const std::vector<PadScriptStep> steps = []()
            {
                std::vector<PadScriptStep> parsed;
                const char *env = std::getenv("PS2X_PAD_SCRIPT");
                if (!env)
                {
                    return parsed;
                }
                std::string text(env);
                size_t pos = 0u;
                while (pos < text.size())
                {
                    const size_t end = std::min(text.find(';', pos), text.size());
                    const std::string item = text.substr(pos, end - pos);
                    pos = end + 1u;
                    const size_t dash = item.find('-');
                    const size_t colon = item.find(':');
                    if (dash == std::string::npos || colon == std::string::npos || colon < dash)
                    {
                        continue;
                    }
                    PadScriptStep step{};
                    step.from = std::strtoull(item.substr(0, dash).c_str(), nullptr, 10);
                    step.to = std::strtoull(item.substr(dash + 1u, colon - dash - 1u).c_str(), nullptr, 10);
                    parseButtons(item.substr(colon + 1u), step);
                    parsed.push_back(step);
                }
                return parsed;
            }();
            return steps;
        }

        void applyStep(PadInputState &state, const PadScriptStep &step)
        {
            setButton(state, step.mask, true);
            if (step.stick & 1u) state.lx = 0xFF;
            if (step.stick & 2u) state.lx = 0x00;
            if (step.stick & 4u) state.ly = 0xFF;
            if (step.stick & 8u) state.ly = 0x00;
        }

        // PS2X_PAD_LIVE=<file>: the buttons held now, in the names of PS2X_PAD_SCRIPT ("UP+CROSS").
        // The file is read again every VSync, so a test driver can react to the game.
        const char *padLiveFile()
        {
            static const char *path = std::getenv("PS2X_PAD_LIVE");
            return path;
        }

        void applyPadLive(PadInputState &state, int port, PS2Runtime *runtime)
        {
            if (port != 0 || !runtime || !padLiveFile())
                return;
            static std::mutex s_mutex;
            static uint64_t s_tick = ~0ull;
            static PadScriptStep s_step{};
            const std::lock_guard<std::mutex> lock(s_mutex);
            const uint64_t tick = runtime->eeScheduler().currentVSyncTick();
            if (tick != s_tick)
            {
                s_tick = tick;
                std::ifstream in(padLiveFile());
                std::string line;
                if (in)
                {
                    std::getline(in, line);
                    while (!line.empty() && static_cast<unsigned char>(line.back()) <= ' ')
                        line.pop_back();
                    s_step = PadScriptStep{};
                    parseButtons(line, s_step);
                }
            }
            applyStep(state, s_step);
        }

        void applyPadScript(PadInputState &state, int port, PS2Runtime *runtime)
        {
            if (port != 0 || !runtime || padScript().empty())
            {
                return;
            }
            static const bool s_gameFrames = []()
            {
                const char *clock = std::getenv("PS2X_PAD_SCRIPT_CLOCK");
                return clock && std::string(clock) == "frames";
            }();
            const uint64_t tick = s_gameFrames ? ps2x::settings::gameFrames() : runtime->eeScheduler().currentVSyncTick();
            for (const PadScriptStep &step : padScript())
            {
                if (tick >= step.from && tick <= step.to)
                {
                    applyStep(state, step);
                }
            }
        }

        // Port 0 is always plugged in (keyboard or first gamepad). Any other port is plugged
        // in only while a host gamepad with the same index exists, so a lone controller
        // never shows up as a second player.
        bool padPortHasController(int port)
        {
            ps2xPollPlayer2Key();
            return port == 0 || ps2xHostGamepadForPort(port) >= 0;
        }

        int findFirstGamepad()
        {
            return ps2xHostGamepadForPort(0);
        }

        void applyGamepadState(PadInputState &state)
        {
            if (!IsWindowReady())
            {
                return;
            }

            const int gamepad = findFirstGamepad();
            if (gamepad < 0)
            {
                return;
            }

            // Raylib mapping (PS2 -> raylib buttons/axes):
            // D-Pad -> LEFT_FACE_*, Cross/Circle/Square/Triangle -> RIGHT_FACE_*
            // L1/R1 -> TRIGGER_1, L2/R2 -> TRIGGER_2, L3/R3 -> THUMB
            // Select/Start -> MIDDLE_LEFT/MIDDLE_RIGHT
            const float rawX = GetGamepadAxisMovement(gamepad, GAMEPAD_AXIS_LEFT_X);
            const float rawY = GetGamepadAxisMovement(gamepad, GAMEPAD_AXIS_LEFT_Y);
            stickToBytes(rawX, rawY, state.lx, state.ly);
            logStickUse(rawX, rawY, state);
            stickToBytes(GetGamepadAxisMovement(gamepad, GAMEPAD_AXIS_RIGHT_X),
                         GetGamepadAxisMovement(gamepad, GAMEPAD_AXIS_RIGHT_Y), state.rx, state.ry);

            setButton(state, kPadBtnUp, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_LEFT_FACE_UP));
            setButton(state, kPadBtnDown, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_LEFT_FACE_DOWN));
            setButton(state, kPadBtnLeft, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_LEFT_FACE_LEFT));
            setButton(state, kPadBtnRight, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_LEFT_FACE_RIGHT));

            setButton(state, kPadBtnCross, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_RIGHT_FACE_DOWN));
            setButton(state, kPadBtnCircle, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT));
            setButton(state, kPadBtnSquare, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_RIGHT_FACE_LEFT));
            setButton(state, kPadBtnTriangle, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_RIGHT_FACE_UP));

            setButton(state, kPadBtnL1, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_LEFT_TRIGGER_1));
            setButton(state, kPadBtnR1, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_RIGHT_TRIGGER_1));
            setButton(state, kPadBtnL2, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_LEFT_TRIGGER_2));
            setButton(state, kPadBtnR2, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_RIGHT_TRIGGER_2));

            setButton(state, kPadBtnL3, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_LEFT_THUMB));
            setButton(state, kPadBtnR3, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_RIGHT_THUMB));

            setButton(state, kPadBtnSelect, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_MIDDLE_LEFT));
            setButton(state, kPadBtnStart, IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_MIDDLE_RIGHT));
        }

        void applyKeyboardState(PadInputState &state, bool allowAnalog)
        {
            if (!IsWindowReady())
            {
                return;
            }

            // Keyboard mapping (PS2 -> keys):
            // D-Pad: arrows, Square/Cross/Circle/Triangle: Z/X/C/V
            // L1/R1: Q/E, L2/R2: 1/3, Start/Select: Enter/RightShift
            // L3/R3: LeftCtrl/RightCtrl, Analog left: WASD
            setButton(state, kPadBtnUp, IsKeyDown(KEY_UP));
            setButton(state, kPadBtnDown, IsKeyDown(KEY_DOWN));
            setButton(state, kPadBtnLeft, IsKeyDown(KEY_LEFT));
            setButton(state, kPadBtnRight, IsKeyDown(KEY_RIGHT));

            setButton(state, kPadBtnSquare, IsKeyDown(KEY_Z));
            setButton(state, kPadBtnCross, IsKeyDown(KEY_X));
            setButton(state, kPadBtnCircle, IsKeyDown(KEY_C));
            setButton(state, kPadBtnTriangle, IsKeyDown(KEY_V));

            setButton(state, kPadBtnL1, IsKeyDown(KEY_Q));
            setButton(state, kPadBtnR1, IsKeyDown(KEY_E));
            setButton(state, kPadBtnL2, IsKeyDown(KEY_ONE));
            setButton(state, kPadBtnR2, IsKeyDown(KEY_THREE));

            setButton(state, kPadBtnStart, IsKeyDown(KEY_ENTER));
            setButton(state, kPadBtnSelect, IsKeyDown(KEY_RIGHT_SHIFT));
            setButton(state, kPadBtnL3, IsKeyDown(KEY_LEFT_CONTROL));
            setButton(state, kPadBtnR3, IsKeyDown(KEY_RIGHT_CONTROL));

            if (!allowAnalog)
            {
                return;
            }

            float ax = 0.0f;
            float ay = 0.0f;
            if (IsKeyDown(KEY_D))
                ax += 1.0f;
            if (IsKeyDown(KEY_A))
                ax -= 1.0f;
            if (IsKeyDown(KEY_S))
                ay += 1.0f;
            if (IsKeyDown(KEY_W))
                ay -= 1.0f;

            if (ax != 0.0f || ay != 0.0f)
            {
                state.lx = axisToByte(ax);
                state.ly = axisToByte(ay);
            }
        }

        void resetPadStateLocked()
        {
            for (PadPortState &portState : g_padPorts)
            {
                portState = PadPortState{};
            }
        }

        PadPortState *lookupPadPortStateLocked(int port, int slot)
        {
            if (port < 0 || port >= static_cast<int>(kPadPortCount))
            {
                return nullptr;
            }
            if (slot < 0 || slot >= static_cast<int>(kPadSlotCount))
            {
                return nullptr;
            }
            return &g_padPorts[port];
        }

        void initializePadPortLocked(PadPortState &portState, uint32_t dmaAddr)
        {
            portState.open = true;
            portState.analogMode = false;  // real pads open DIGITAL
            portState.pressureEnabled = false;
            portState.buttonMask = 0xFFFFu;
            portState.dmaAddr = dmaAddr;
            portState.reqState = 0u;
            portState.transientState = 0u;
        }

        void queueExecCmdStateLocked(PadPortState &portState)
        {
            portState.transientState = static_cast<uint32_t>(kPadStateExecCmd);
        }

        uint8_t pressureValue(const PadInputState &state, const PadPortState &portState, uint16_t mask)
        {
            if (!portState.pressureEnabled)
            {
                return 0u;
            }
            if ((portState.buttonMask & mask) == 0u)
            {
                return 0u;
            }
            return ((state.buttons & mask) == 0u) ? 0xFFu : 0u;
        }

        void fillPadStatus(uint8_t *data, const PadInputState &state, const PadPortState &portState)
        {
            std::memset(data, 0, 32);
            data[1] = portState.analogMode ? kPadModeDualShock : kPadModeDigital;
            data[2] = static_cast<uint8_t>(state.buttons & 0xFFu);
            data[3] = static_cast<uint8_t>((state.buttons >> 8) & 0xFFu);
            data[4] = state.rx;
            data[5] = state.ry;
            data[6] = state.lx;
            data[7] = state.ly;
            data[8] = pressureValue(state, portState, kPadBtnRight);
            data[9] = pressureValue(state, portState, kPadBtnLeft);
            data[10] = pressureValue(state, portState, kPadBtnUp);
            data[11] = pressureValue(state, portState, kPadBtnDown);
            data[12] = pressureValue(state, portState, kPadBtnTriangle);
            data[13] = pressureValue(state, portState, kPadBtnCircle);
            data[14] = pressureValue(state, portState, kPadBtnCross);
            data[15] = pressureValue(state, portState, kPadBtnSquare);
            data[16] = pressureValue(state, portState, kPadBtnL1);
            data[17] = pressureValue(state, portState, kPadBtnL2);
            data[18] = pressureValue(state, portState, kPadBtnR1);
            data[19] = pressureValue(state, portState, kPadBtnR2);
        }

        bool readPadPortData(int port, int slot, PS2Runtime *runtime, uint8_t *outData, uint32_t dataAddr)
        {
            if (!outData)
            {
                return false;
            }

            if (!padPortHasController(port))
            {
                return false;
            }

            PadPortState portState;
            {
                std::lock_guard<std::mutex> lock(g_padStateMutex);
                const PadPortState *sharedPortState = lookupPadPortStateLocked(port, slot);
                if (!sharedPortState || !sharedPortState->open)
                {
                    return false;
                }
                portState = *sharedPortState;
            }

            PadInputState state;
            bool useOverride = false;
            {
                std::lock_guard<std::mutex> lock(g_padOverrideMutex);
                if (g_padOverrideEnabled)
                {
                    state = g_padOverrideState;
                    useOverride = true;
                }
            }

            bool usedBackend = false;
            if (!useOverride)
            {
                uint8_t backendData[32]{};
                if (runtime && runtime->padBackend().readState(port, slot, backendData, sizeof(backendData)))
                {
                    state.buttons = static_cast<uint16_t>(backendData[2] | (backendData[3] << 8));
                    state.rx = backendData[4];
                    state.ry = backendData[5];
                    state.lx = backendData[6];
                    state.ly = backendData[7];
                    usedBackend = true;
                }
                else if (padScript().empty() && !padLiveFile())
                {
                    // A scripted run (PS2X_PAD_SCRIPT) ignores the host keyboard and gamepad,
                    // so it plays the same whatever window has the focus.
                    applyGamepadState(state);
                    applyKeyboardState(state, portState.analogMode);
                }
                applyPadScript(state, port, runtime);
                applyPadLive(state, port, runtime);
            }

            fillPadStatus(outData, state, portState);

            {
                std::lock_guard<std::mutex> lock(g_padStateMutex);
                if (PadPortState *sharedPortState = lookupPadPortStateLocked(port, slot))
                {
                    sharedPortState->lastInput = state;
                    std::memcpy(sharedPortState->lastData, outData, sizeof(sharedPortState->lastData));
                    sharedPortState->lastUsedOverride = useOverride;
                    sharedPortState->lastUsedBackend = usedBackend;
                    sharedPortState->lastReadOk = true;
                    sharedPortState->lastReadDataAddr = dataAddr;
                    ++sharedPortState->readCount;
                }
            }

            return true;
        }
    }

    void PadSyncCallback(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        setReturnS32(ctx, 0);
    }

    void scePadEnd(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        {
            std::lock_guard<std::mutex> lock(g_padStateMutex);
            resetPadStateLocked();
        }
        setReturnS32(ctx, 1);
    }

    void scePadEnterPressMode(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                           static_cast<int>(getRegU32(ctx, 5)));
        if (!portState || !portState->open)
        {
            setReturnS32(ctx, 0);
            return;
        }

        portState->pressureEnabled = true;
        portState->reqState = 0u;
        queueExecCmdStateLocked(*portState);
        setReturnS32(ctx, 1);
    }

    void scePadExitPressMode(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                           static_cast<int>(getRegU32(ctx, 5)));
        if (!portState || !portState->open)
        {
            setReturnS32(ctx, 0);
            return;
        }

        portState->pressureEnabled = false;
        portState->reqState = 0u;
        queueExecCmdStateLocked(*portState);
        setReturnS32(ctx, 1);
    }

    void scePadGetButtonMask(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        const PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                                 static_cast<int>(getRegU32(ctx, 5)));
        const uint16_t mask = portState ? portState->buttonMask : 0xFFFFu;
        setReturnS32(ctx, static_cast<int32_t>(mask));
    }

    void scePadGetDmaStr(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        const PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                                 static_cast<int>(getRegU32(ctx, 5)));
        const uint32_t dmaAddr = portState ? portState->dmaAddr : getRegU32(ctx, 6);
        setReturnU32(ctx, dmaAddr);
    }

    void scePadGetFrameCount(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        static std::atomic<uint32_t> frameCount{0};
        setReturnU32(ctx, frameCount++);
    }

    void scePadGetModVersion(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        // Arbitrary non-zero module version.
        setReturnS32(ctx, 0x0200);
    }

    void scePadGetPortMax(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        setReturnS32(ctx, 2);
    }

    void scePadGetReqState(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        const PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                                 static_cast<int>(getRegU32(ctx, 5)));
        setReturnS32(ctx, static_cast<int32_t>(portState ? portState->reqState : 0u));
    }

    void scePadGetSlotMax(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        // Most games use one slot unless multitap is active.
        setReturnS32(ctx, 1);
    }

    void scePadGetState(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                           static_cast<int>(getRegU32(ctx, 5)));
        int32_t state = kPadStateDisconnected;
        if (portState && portState->open && padPortHasController(static_cast<int>(getRegU32(ctx, 4))))
        {
            if (portState->transientState != 0u)
            {
                state = static_cast<int32_t>(portState->transientState);
                portState->transientState = 0u;
            }
            else
            {
                state = kPadStateStable;
            }
        }
        setReturnS32(ctx, state);
    }

    void scePadInfoAct(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const int32_t act = static_cast<int32_t>(getRegU32(ctx, 6));
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        const PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                                 static_cast<int>(getRegU32(ctx, 5)));
        if (!portState || !portState->open)
        {
            setReturnS32(ctx, 0);
            return;
        }

        if (act < 0)
        {
            setReturnS32(ctx, 2); // small + large motors
            return;
        }
        // DualShock 2 actuator table (ps2sdk/libpad): term 0 function, 1 sub-function,
        // 2 data size (0: 1 bit, 1: 8 bits), 3 current. Small motor {0,1,0,0}, large {1,1,1,1}.
        // Games such as Ben 10 check (act 0, term 3) == 0 before calling scePadSetActAlign.
        static const int32_t kActData[2][4] = {{0, 1, 0, 0}, {1, 1, 1, 1}};
        const uint32_t term = getRegU32(ctx, 7);
        setReturnS32(ctx, (act < 2 && term < 4u) ? kActData[act][term] : 0);
    }

    void scePadInfoComb(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        // No combined modes reported.
        setReturnS32(ctx, 0);
    }

    void scePadInfoMode(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;

        const int32_t infoMode = static_cast<int32_t>(getRegU32(ctx, 6)); // a2
        const int32_t index = static_cast<int32_t>(getRegU32(ctx, 7));    // a3
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        const PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                                 static_cast<int>(getRegU32(ctx, 5)));
        if (!portState || !portState->open)
        {
            setReturnS32(ctx, 0);
            return;
        }

        const int32_t currentId = portState->analogMode ? kPadTypeDualShock : kPadTypeDigital;
        switch (infoMode)
        {
        case 1: // PAD_MODECURID
            setReturnS32(ctx, currentId);
            return;
        case 2: // PAD_MODECUREXID
            setReturnS32(ctx, currentId);
            return;
        case 3: // PAD_MODECUROFFS: index of the current mode in PAD_MODETABLE
            setReturnS32(ctx, portState->analogMode ? 1 : 0);
            return;
        case 4: // PAD_MODETABLE: a DualShock 2 offers digital and analog modes
            if (index == -1)
            {
                setReturnS32(ctx, 2);
            }
            else if (index == 0)
            {
                setReturnS32(ctx, kPadTypeDigital);
            }
            else if (index == 1)
            {
                setReturnS32(ctx, kPadTypeDualShock);
            }
            else
            {
                setReturnS32(ctx, 0);
            }
            return;
        default:
            setReturnS32(ctx, 0);
            return;
        }
    }

    void scePadInfoPressMode(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        const PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                                 static_cast<int>(getRegU32(ctx, 5)));
        setReturnS32(ctx, (portState && portState->open) ? 1 : 0);
    }

    void scePadInit(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        {
            std::lock_guard<std::mutex> lock(g_padStateMutex);
            resetPadStateLocked();
        }
        setReturnS32(ctx, 1);
    }

    void scePadInit2(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        scePadInit(rdram, ctx, runtime);
    }

    void scePadPortClose(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                           static_cast<int>(getRegU32(ctx, 5)));
        if (!portState)
        {
            setReturnS32(ctx, 0);
            return;
        }

        portState->open = false;
        portState->pressureEnabled = false;
        portState->reqState = 0u;
        portState->transientState = 0u;
        setReturnS32(ctx, 1);
    }

    void scePadPortOpen(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        const uint32_t dmaAddr = getRegU32(ctx, 6);
        uint8_t *dmaStr = getMemPtr(rdram, dmaAddr);
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                           static_cast<int>(getRegU32(ctx, 5)));
        if (!portState || (dmaAddr != 0u && !dmaStr))
        {
            setReturnS32(ctx, 0);
            return;
        }

        portState->open = true;
        portState->analogMode = false;     // real pads open DIGITAL
        portState->pressureEnabled = false;
        portState->buttonMask = 0xFFFFu;
        portState->dmaAddr = dmaAddr;
        portState->reqState = 0u;
        portState->transientState = 0u;
        if (dmaStr)
        {
            ps2TraceGuestRangeWrite(rdram, dmaAddr, 32u, "scePadPortOpen", ctx);
            std::memset(dmaStr, 0, 32);
        }
        setReturnS32(ctx, 1);
    }

    void scePadRead(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const int port = static_cast<int>(getRegU32(ctx, 4));
        const int slot = static_cast<int>(getRegU32(ctx, 5));
        const uint32_t dataAddr = getRegU32(ctx, 6);
        uint8_t *data = getMemPtr(rdram, dataAddr);
        if (!data)
        {
            setReturnS32(ctx, 0);
            return;
        }

        ps2TraceGuestRangeWrite(rdram, dataAddr, 32u, "scePadRead", ctx);
        if (!readPadPortData(port, slot, runtime, data, dataAddr))
        {
            setReturnS32(ctx, 0);
            return;
        }

        PS2_IF_AGRESSIVE_LOGS({
            if (g_padReadLogCount < 48)
            {
                const int gamepad = findFirstGamepad();
                const bool gamepadStartPressed =
                    (gamepad >= 0) && IsGamepadButtonDown(gamepad, GAMEPAD_BUTTON_MIDDLE_RIGHT);
                const bool startPressed = (data[2] != 0xFFu || data[3] != 0xFFu ||
                                           IsKeyDown(KEY_ENTER) || gamepadStartPressed);
                if (startPressed)
                {
                    const uint32_t guestButtons =
                        (static_cast<uint32_t>(static_cast<uint8_t>(data[2] ^ 0xFFu)) << 8) |
                        static_cast<uint32_t>(static_cast<uint8_t>(data[3] ^ 0xFFu));
                    std::printf("[padread] port=%d slot=%d data2=0x%02x data3=0x%02x guestButtons=0x%04x enter=%d gamepadStart=%d\n",
                                port, slot, data[2], data[3], guestButtons,
                                IsKeyDown(KEY_ENTER) ? 1 : 0, gamepadStartPressed ? 1 : 0);
                    ++g_padReadLogCount;
                }
            }
        });

        setReturnS32(ctx, 1);
    }

    void scePadReqIntToStr(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        const uint32_t state = getRegU32(ctx, 4);
        const uint32_t strAddr = getRegU32(ctx, 5);
        char *buf = reinterpret_cast<char *>(getMemPtr(rdram, strAddr));
        if (!buf)
        {
            setReturnS32(ctx, -1);
            return;
        }

        const char *text = (state == 0) ? "COMPLETE" : "BUSY";
        std::strncpy(buf, text, 31);
        buf[31] = '\0';
        setReturnS32(ctx, 0);
    }

    // The motor map (SetActAlign) says which of the 6 bytes of SetActDirect drive which motor:
    // 0 = small motor (on/off), 1 = large motor (0-255). Only port 0 reaches the host rumble.
    static uint8_t g_actAlign[6] = {0x00, 0x01, 0xFF, 0xFF, 0xFF, 0xFF};

    void scePadSetActAlign(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        const uint8_t *align = getConstMemPtr(rdram, getRegU32(ctx, 6));
        if (std::getenv("PS2X_PAD_ACT_LOG") && align)
            std::fprintf(stderr, "[vibracao] SetActAlign port=%u slot=%u map=%02x %02x %02x %02x %02x %02x\n", getRegU32(ctx, 4),
                         getRegU32(ctx, 5), align[0], align[1], align[2], align[3], align[4], align[5]);
        if (getRegU32(ctx, 4) == 0u && align)
            std::memcpy(g_actAlign, align, sizeof(g_actAlign));
        setReturnS32(ctx, 1);
    }

    void scePadSetActDirect(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        const uint8_t *data = getConstMemPtr(rdram, getRegU32(ctx, 6));
        if (std::getenv("PS2X_PAD_ACT_LOG") && data && (data[0] | data[1]))
        {
            static int s_n = 0;
            if (s_n++ < 30)
                std::fprintf(stderr, "[vibracao] SetActDirect port=%u data=%02x %02x %02x %02x %02x %02x\n", getRegU32(ctx, 4),
                             data[0], data[1], data[2], data[3], data[4], data[5]);
        }
        if (getRegU32(ctx, 4) == 0u && data)
        {
            uint8_t small = 0u;
            uint8_t large = 0u;
            for (int i = 0; i < 6; ++i)
            {
                if (g_actAlign[i] == 0x00u)
                    small = (data[i] & 1u) != 0u ? 0xFFu : 0x00u;
                else if (g_actAlign[i] == 0x01u)
                    large = data[i];
            }
            ps2xSetPadMotors(static_cast<uint16_t>((small << 8u) | large));
        }
        setReturnS32(ctx, 1);
    }

    void scePadSetButtonInfo(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                           static_cast<int>(getRegU32(ctx, 5)));
        if (portState && portState->open)
        {
            portState->buttonMask = static_cast<uint16_t>(getRegU32(ctx, 6));
            portState->reqState = 0u;
            queueExecCmdStateLocked(*portState);
        }
        setReturnS32(ctx, 1);
    }

    void scePadSetMainMode(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                           static_cast<int>(getRegU32(ctx, 5)));
        if (!portState || !portState->open)
        {
            setReturnS32(ctx, 0);
            return;
        }

        portState->analogMode = (getRegU32(ctx, 6) != 0u);
        portState->reqState = 0u;
        queueExecCmdStateLocked(*portState);
        setReturnS32(ctx, 1);
    }

    void scePadSetReqState(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        PadPortState *portState = lookupPadPortStateLocked(static_cast<int>(getRegU32(ctx, 4)),
                                                           static_cast<int>(getRegU32(ctx, 5)));
        if (portState && portState->open)
        {
            portState->reqState = static_cast<uint32_t>(getRegU32(ctx, 6) ? 1u : 0u);
            queueExecCmdStateLocked(*portState);
        }
        setReturnS32(ctx, 1);
    }

    void scePadSetVrefParam(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        setReturnS32(ctx, 1);
    }

    void scePadSetWarningLevel(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        setReturnS32(ctx, 0);
    }

    void scePadStateIntToStr(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        const uint32_t state = getRegU32(ctx, 4);
        const uint32_t strAddr = getRegU32(ctx, 5);
        char *buf = reinterpret_cast<char *>(getMemPtr(rdram, strAddr));
        if (!buf)
        {
            setReturnS32(ctx, -1);
            return;
        }

        const char *text = "UNKNOWN";
        if (state == 6)
        {
            text = "STABLE";
        }
        else if (state == 1)
        {
            text = "FINDPAD";
        }
        else if (state == 5)
        {
            text = "EXECCMD";
        }
        else if (state == 0)
        {
            text = "DISCONNECTED";
        }

        std::strncpy(buf, text, 31);
        buf[31] = '\0';
        setReturnS32(ctx, 0);
    }

    void scePad2Init(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        {
            std::lock_guard<std::mutex> lock(g_padStateMutex);
            resetPadStateLocked();
            for (Pad2Socket &socket : g_pad2Sockets)
            {
                socket = Pad2Socket{};
            }
        }
        setReturnS32(ctx, 1);
    }

    void scePad2End(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        scePad2Init(rdram, ctx, runtime);
    }

    void scePad2CreateSocket(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        // scePad2SocketParam: { int option; int port; int slot; int number; }
        const uint32_t paramAddr = getRegU32(ctx, 4);
        const uint8_t *param = getConstMemPtr(rdram, paramAddr);
        if (!param)
        {
            setReturnS32(ctx, -1);
            return;
        }

        int32_t port = 0;
        int32_t slot = 0;
        std::memcpy(&port, param + 4, sizeof(port));
        std::memcpy(&slot, param + 8, sizeof(slot));

        std::lock_guard<std::mutex> lock(g_padStateMutex);
        PadPortState *portState = lookupPadPortStateLocked(port, slot);
        if (!portState)
        {
            setReturnS32(ctx, -1);
            return;
        }

        for (size_t i = 0; i < kPad2SocketCount; ++i)
        {
            Pad2Socket &socket = g_pad2Sockets[i];
            if (socket.open)
            {
                continue;
            }
            socket = Pad2Socket{true, port, slot};
            initializePadPortLocked(*portState, getRegU32(ctx, 5));
            // dbcman drives the DualShock 2 in analog mode with pressure reporting from the start.
            portState->analogMode = true;
            portState->pressureEnabled = true;
            setReturnS32(ctx, static_cast<int32_t>(i));
            return;
        }
        setReturnS32(ctx, -1);
    }

    void scePad2DeleteSocket(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        const uint32_t index = getRegU32(ctx, 4);
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        if (index >= kPad2SocketCount || !g_pad2Sockets[index].open)
        {
            setReturnS32(ctx, 0);
            return;
        }
        g_pad2Sockets[index] = Pad2Socket{};
        setReturnS32(ctx, 1);
    }

    void scePad2GetState(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        const uint32_t index = getRegU32(ctx, 4);
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        const bool open = index < kPad2SocketCount && g_pad2Sockets[index].open;
        setReturnS32(ctx, open ? kPad2StateStable : kPad2StateNoLink);
    }

    void scePad2GetButtonProfile(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        const uint32_t index = getRegU32(ctx, 4);
        uint8_t *profile = getMemPtr(rdram, getRegU32(ctx, 5));
        {
            std::lock_guard<std::mutex> lock(g_padStateMutex);
            if (index >= kPad2SocketCount || !g_pad2Sockets[index].open || !profile)
            {
                setReturnS32(ctx, 0);
                return;
            }
        }
        std::memset(profile, 0xFF, kPad2ButtonProfileSize);
        setReturnS32(ctx, kPad2ButtonProfileSize);
    }

    void scePad2Read(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t index = getRegU32(ctx, 4);
        const uint32_t dataAddr = getRegU32(ctx, 5);
        uint8_t *data = getMemPtr(rdram, dataAddr);

        Pad2Socket socket;
        {
            std::lock_guard<std::mutex> lock(g_padStateMutex);
            if (index < kPad2SocketCount)
            {
                socket = g_pad2Sockets[index];
            }
        }

        // libpad2 data is libpad's status block without the two-byte header.
        uint8_t status[32]{};
        if (!socket.open || !data || !readPadPortData(socket.port, socket.slot, runtime, status, dataAddr))
        {
            setReturnS32(ctx, 0);
            return;
        }
        ps2TraceGuestRangeWrite(rdram, dataAddr, kPad2ReadSize, "scePad2Read", ctx);
        std::memcpy(data, status + 2, kPad2ReadSize);
        setReturnS32(ctx, kPad2ReadSize);
    }

    void sceVibGetProfile(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        // Games size the actuator data they send from this return value, so it must never be negative
        // garbage: a failed dbcman RPC here makes sceVibSetActParam overrun its stack buffer.
        const uint32_t index = getRegU32(ctx, 4);
        uint8_t *profile = getMemPtr(rdram, getRegU32(ctx, 5));
        {
            std::lock_guard<std::mutex> lock(g_padStateMutex);
            if (index >= kPad2SocketCount || !g_pad2Sockets[index].open || !profile)
            {
                setReturnS32(ctx, 0);
                return;
            }
        }
        profile[0] = kVibDualShock2Profile;
        setReturnS32(ctx, kVibProfileSize);
    }

    void sceVibSetActParam(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        // No host rumble yet; accept the motor values so the game's actuator updates succeed.
        const uint32_t index = getRegU32(ctx, 4);
        std::lock_guard<std::mutex> lock(g_padStateMutex);
        const bool open = index < kPad2SocketCount && g_pad2Sockets[index].open;
        setReturnS32(ctx, open ? 1 : 0);
    }

    PadDebugSnapshot getPadDebugSnapshot()
    {
        PadDebugSnapshot snapshot{};
        {
            std::lock_guard<std::mutex> lock(g_padOverrideMutex);
            snapshot.overrideEnabled = g_padOverrideEnabled;
            snapshot.overrideButtons = g_padOverrideState.buttons;
            snapshot.overrideRx = g_padOverrideState.rx;
            snapshot.overrideRy = g_padOverrideState.ry;
            snapshot.overrideLx = g_padOverrideState.lx;
            snapshot.overrideLy = g_padOverrideState.ly;
        }

        {
            std::lock_guard<std::mutex> lock(g_padStateMutex);
            snapshot.readLogCount = g_padReadLogCount;
            for (size_t port = 0; port < kPadDebugPortCount; ++port)
            {
                for (size_t slot = 0; slot < kPadDebugSlotCount; ++slot)
                {
                    const PadPortState &src = g_padPorts[port];
                    PadDebugPortSnapshot &dst = snapshot.ports[port][slot];
                    dst.open = src.open;
                    dst.analogMode = src.analogMode;
                    dst.pressureEnabled = src.pressureEnabled;
                    dst.lastUsedOverride = src.lastUsedOverride;
                    dst.lastUsedBackend = src.lastUsedBackend;
                    dst.lastReadOk = src.lastReadOk;
                    dst.buttonMask = src.buttonMask;
                    dst.lastButtons = src.lastInput.buttons;
                    dst.dmaAddr = src.dmaAddr;
                    dst.reqState = src.reqState;
                    dst.readCount = src.readCount;
                    dst.lastReadDataAddr = src.lastReadDataAddr;
                    dst.rx = src.lastInput.rx;
                    dst.ry = src.lastInput.ry;
                    dst.lx = src.lastInput.lx;
                    dst.ly = src.lastInput.ly;
                    std::memcpy(dst.lastData, src.lastData, sizeof(dst.lastData));
                }
            }
        }
        return snapshot;
    }

    void setPadOverrideState(uint16_t buttons, uint8_t lx, uint8_t ly, uint8_t rx, uint8_t ry)
    {
        std::lock_guard<std::mutex> lock(g_padOverrideMutex);
        g_padOverrideEnabled = true;
        g_padOverrideState.buttons = buttons;
        g_padOverrideState.lx = lx;
        g_padOverrideState.ly = ly;
        g_padOverrideState.rx = rx;
        g_padOverrideState.ry = ry;
    }

    void clearPadOverrideState()
    {
        std::lock_guard<std::mutex> lock(g_padOverrideMutex);
        g_padOverrideEnabled = false;
        g_padOverrideState = PadInputState{};
    }
}
