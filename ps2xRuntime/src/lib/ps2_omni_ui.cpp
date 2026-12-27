#include "ps2_omni_ui.h"

#include "runtime/ps2_settings.h"
#include "runtime/ps2_button_icons.h"

#include "imgui.h"
#include "imgui_internal.h"
#include "raylib.h"
#include "rlgl.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <iostream>
#include <sstream>

namespace omni
{
    namespace
    {
#include "omni_fonts.inc"

        constexpr float kPi = 3.14159265358979f;

        ImVec2 g_origin{0.0f, 0.0f};
        float g_scale = 1.0f;
        ImDrawList *g_dl = nullptr;
        float g_alpha = 1.0f;
        ImFont *g_fonts[5] = {};
        Nav g_nav;
        std::filesystem::path g_root;

        struct SoundSlot
        {
            ::Sound sound{};
            bool loaded = false;
        };
        SoundSlot g_sounds[5];

        // ------------------------------------------------------------ roteiro de teste
        std::vector<std::string> g_steps;
        size_t g_step = 0;
        int g_wait = 0;
        int g_tick = 0;
        std::string g_action; // ação deste quadro
        std::string g_shot;   // captura pedida
        bool g_quit = false;

        ImVec2 P(ImVec2 d)
        {
            return ImVec2(g_origin.x + d.x * g_scale, g_origin.y + d.y * g_scale);
        }
        float S(float v)
        {
            return v * g_scale;
        }
        ImU32 fade(ImU32 color)
        {
            if (g_alpha >= 0.999f)
                return color;
            return withAlpha(color, static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f * g_alpha);
        }
        ImU32 lerpColor(ImU32 a, ImU32 b, float t)
        {
            auto ch = [&](int shift) {
                const float x = static_cast<float>((a >> shift) & 0xFF), y = static_cast<float>((b >> shift) & 0xFF);
                return static_cast<ImU32>(std::lround(x + (y - x) * t)) << shift;
            };
            return ch(IM_COL32_R_SHIFT) | ch(IM_COL32_G_SHIFT) | ch(IM_COL32_B_SHIFT) | ch(IM_COL32_A_SHIFT);
        }
        ImU32 colorAt(const std::vector<Stop> &stops, float t)
        {
            if (t <= stops.front().at)
                return stops.front().color;
            for (size_t i = 1; i < stops.size(); ++i)
            {
                if (t <= stops[i].at)
                {
                    const float span = std::max(1e-4f, stops[i].at - stops[i - 1].at);
                    return lerpColor(stops[i - 1].color, stops[i].color, (t - stops[i - 1].at) / span);
                }
            }
            return stops.back().color;
        }

        // Sons do menu: um arquivo mods/sons/ui_<nome>.wav vale mais que o som gerado aqui.
        // TODO (PENDENCIAS.md): extrair o bip e o som de transformar do próprio jogo.
        ::Sound synth(Sound which)
        {
            const int rate = 44100;
            float seconds = 0.05f;
            switch (which)
            {
            case Sound::Move: seconds = 0.055f; break;
            case Sound::Confirm: seconds = 0.42f; break;
            case Sound::Back: seconds = 0.12f; break;
            case Sound::Toggle: seconds = 0.08f; break;
            case Sound::Error: seconds = 0.18f; break;
            }
            const int frames = static_cast<int>(rate * seconds);
            short *data = static_cast<short *>(MemAlloc(static_cast<unsigned int>(frames * sizeof(short))));
            double phase = 0.0;
            for (int i = 0; i < frames; ++i)
            {
                const float t = static_cast<float>(i) / rate;
                const float u = t / seconds;
                float freq = 1800.0f, amp = 0.0f, value = 0.0f;
                switch (which)
                {
                case Sound::Move:
                    freq = 2100.0f;
                    amp = std::exp(-u * 5.0f) * std::min(1.0f, t * 2000.0f);
                    break;
                case Sound::Toggle:
                    freq = u < 0.5f ? 1400.0f : 2200.0f;
                    amp = std::exp(-u * 3.0f) * std::min(1.0f, t * 2000.0f);
                    break;
                case Sound::Back:
                    freq = 1500.0f - 900.0f * u;
                    amp = (1.0f - u) * std::min(1.0f, t * 2000.0f);
                    break;
                case Sound::Error:
                    freq = 180.0f;
                    amp = (1.0f - u) * std::min(1.0f, t * 1000.0f);
                    break;
                case Sound::Confirm:
                    // "Transformar": varredura que sobe, com trêmulo, e um brilho no fim.
                    freq = 260.0f + 1700.0f * u * u;
                    amp = std::min(1.0f, t * 60.0f) * (u < 0.8f ? 1.0f : (1.0f - u) * 5.0f) *
                          (0.75f + 0.25f * std::sin(t * 2.0f * kPi * 28.0f));
                    break;
                }
                phase += 2.0 * kPi * freq / rate;
                // Quadrada suavizada: o timbre eletrônico do relógio.
                value = std::tanh(3.0f * std::sin(static_cast<float>(phase))) * 0.55f +
                        0.25f * std::sin(static_cast<float>(phase * 2.0));
                if (which == Sound::Confirm && u > 0.55f)
                    value += 0.3f * std::sin(static_cast<float>(phase * 3.0)) * (u - 0.55f) * 2.0f;
                data[i] = static_cast<short>(std::clamp(value * amp, -1.0f, 1.0f) * 9000.0f);
            }
            Wave wave{};
            wave.frameCount = static_cast<unsigned int>(frames);
            wave.sampleRate = rate;
            wave.sampleSize = 16;
            wave.channels = 1;
            wave.data = data;
            ::Sound sound = LoadSoundFromWave(wave);
            UnloadWave(wave);
            return sound;
        }

        void loadFonts()
        {
            ImGuiIO &io = ImGui::GetIO();
            ImFontConfig config;
            config.FontDataOwnedByAtlas = false;
            const char *symbols = "C:\\Windows\\Fonts\\seguisym.ttf";
            std::error_code error;
            const bool haveSymbols = std::filesystem::exists(symbols, error);
            auto add = [&](const unsigned char *data, size_t size) {
                ImFont *font = io.Fonts->AddFontFromMemoryTTF(const_cast<unsigned char *>(data), static_cast<int>(size),
                                                              32.0f, &config);
                if (haveSymbols)
                {
                    // Setas (← →) e símbolos que o subconjunto latino não tem.
                    ImFontConfig merge;
                    merge.MergeMode = true;
                    io.Fonts->AddFontFromFileTTF(symbols, 32.0f, &merge);
                }
                return font;
            };
            g_fonts[static_cast<int>(Font::Title)] = add(kAudiowide, sizeof(kAudiowide));
            g_fonts[static_cast<int>(Font::Text500)] = add(kExo2_500, sizeof(kExo2_500));
            g_fonts[static_cast<int>(Font::Text700)] = add(kExo2_700, sizeof(kExo2_700));
            g_fonts[static_cast<int>(Font::Text800)] = add(kExo2_800, sizeof(kExo2_800));
            const char *mono = "C:\\Windows\\Fonts\\consola.ttf";
            g_fonts[static_cast<int>(Font::Mono)] = std::filesystem::exists(mono, error)
                                                       ? io.Fonts->AddFontFromFileTTF(mono, 32.0f)
                                                       : g_fonts[static_cast<int>(Font::Text500)];
        }

        int firstGamepad()
        {
            for (int pad = 0; pad < 4; ++pad)
            {
                if (IsGamepadAvailable(pad))
                    return pad;
            }
            return -1;
        }

        // Repetição de direção segurada no controle (d-pad ou analógico).
        bool held(int index, bool down)
        {
            static double since[4] = {-1, -1, -1, -1};
            static double last[4] = {0, 0, 0, 0};
            const double t = GetTime();
            if (!down)
            {
                since[index] = -1;
                return false;
            }
            if (since[index] < 0)
            {
                since[index] = last[index] = t;
                return true;
            }
            if (t - since[index] > 0.38 && t - last[index] > 0.085)
            {
                last[index] = t;
                return true;
            }
            return false;
        }

        void advanceScript()
        {
            static bool parsed = false;
            if (!parsed)
            {
                parsed = true;
                if (const char *script = std::getenv("PS2X_UI_TESTE"); script && *script)
                {
                    std::stringstream stream(script);
                    std::string item;
                    while (std::getline(stream, item, ','))
                    {
                        // "down*3" repete o passo.
                        int times = 1;
                        if (const size_t star = item.find('*'); star != std::string::npos)
                        {
                            times = std::max(1, std::atoi(item.c_str() + star + 1));
                            item = item.substr(0, star);
                        }
                        for (int i = 0; i < times; ++i)
                            g_steps.push_back(item);
                    }
                }
            }
            g_action.clear();
            if (g_step >= g_steps.size())
                return;
            if (g_wait > 0)
            {
                --g_wait;
                return;
            }
            if (++g_tick < 10)
                return;
            g_tick = 0;
            g_action = g_steps[g_step++];
            std::cerr << "[ui-teste] " << g_action << std::endl;
            if (g_action.rfind("espera:", 0) == 0)
                g_wait = std::atoi(g_action.c_str() + 7);
            else if (g_action.rfind("shot:", 0) == 0)
                g_shot = g_action.substr(5);
            else if (g_action == "sair")
                g_quit = true;
        }
    }

    ImU32 rgba(int r, int g, int b, float a)
    {
        return IM_COL32(r, g, b, static_cast<int>(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f));
    }
    ImU32 green(float a)
    {
        return rgba(124, 255, 58, a);
    }
    ImU32 withAlpha(ImU32 color, float a)
    {
        return (color & ~IM_COL32_A_MASK) |
               (static_cast<ImU32>(std::clamp(a, 0.0f, 1.0f) * 255.0f + 0.5f) << IM_COL32_A_SHIFT);
    }

    std::string upper(const char *str)
    {
        std::string out(str ? str : "");
        for (size_t i = 0; i < out.size(); ++i)
        {
            const unsigned char c = static_cast<unsigned char>(out[i]);
            if (c < 0x80)
                out[i] = static_cast<char>(std::toupper(c));
            else if (c == 0xC3 && i + 1 < out.size())
            {
                // à..þ (U+00E0..U+00FE) -> À..Þ, menos ÷.
                const unsigned char next = static_cast<unsigned char>(out[i + 1]);
                if (next >= 0xA0 && next <= 0xBE && next != 0xB7)
                    out[i + 1] = static_cast<char>(next - 0x20);
                ++i;
            }
        }
        return out;
    }

    void initialize()
    {
        static bool done = false;
        if (done)
            return;
        done = true;
        loadFonts();
        if (IsAudioDeviceReady())
        {
            static const char *const kNames[] = {"mover", "confirmar", "voltar", "alternar", "erro"};
            for (int i = 0; i < 5; ++i)
            {
                const std::filesystem::path file = g_root / "mods" / "sons" / (std::string("ui_") + kNames[i] + ".wav");
                std::error_code error;
                if (!g_root.empty() && std::filesystem::exists(file, error))
                    g_sounds[i].sound = LoadSound(file.string().c_str());
                else
                    g_sounds[i].sound = synth(static_cast<Sound>(i));
                g_sounds[i].loaded = IsSoundValid(g_sounds[i].sound);
            }
        }
    }

    void setRoot(const std::filesystem::path &root)
    {
        g_root = root;
    }

    void play(Sound which)
    {
        SoundSlot &slot = g_sounds[static_cast<int>(which)];
        if (!slot.loaded || !IsAudioDeviceReady() || !ps2x::settings::getBool("audio", "menu_sounds"))
            return;
        const float volume = static_cast<float>(ps2x::settings::getNumber("audio", "volume")) / 100.0f;
        SetSoundVolume(slot.sound, 0.7f * volume);
        PlaySound(slot.sound);
    }

    // ---------------------------------------------------------------- entrada

    void poll()
    {
        const float width = static_cast<float>(GetScreenWidth()), height = static_cast<float>(GetScreenHeight());
        g_scale = std::max(0.05f, std::min(width / kWidth, height / kHeight));
        g_origin = ImVec2((width - kWidth * g_scale) * 0.5f, (height - kHeight * g_scale) * 0.5f);

        advanceScript();
        Nav n;
        auto key = [](int k) { return IsKeyPressed(k) || IsKeyPressedRepeat(k); };
        n.up = key(KEY_UP) || key(KEY_W);
        n.down = key(KEY_DOWN) || key(KEY_S);
        n.left = key(KEY_LEFT) || key(KEY_A);
        n.right = key(KEY_RIGHT) || key(KEY_D);
        n.confirm = IsKeyPressed(KEY_ENTER) || IsKeyPressed(KEY_SPACE) || IsKeyPressed(KEY_KP_ENTER);
        n.back = IsKeyPressed(KEY_BACKSPACE) || IsKeyPressed(KEY_ESCAPE);
        n.l1 = IsKeyPressed(KEY_Q) || IsKeyPressed(KEY_PAGE_UP);
        n.r1 = IsKeyPressed(KEY_E) || IsKeyPressed(KEY_PAGE_DOWN);
        n.clear = IsKeyPressed(KEY_DELETE);
        n.restore = IsKeyPressed(KEY_R);
        if (const int pad = firstGamepad(); pad >= 0)
        {
            const float lx = GetGamepadAxisMovement(pad, GAMEPAD_AXIS_LEFT_X);
            const float ly = GetGamepadAxisMovement(pad, GAMEPAD_AXIS_LEFT_Y);
            n.up |= held(0, IsGamepadButtonDown(pad, GAMEPAD_BUTTON_LEFT_FACE_UP) || ly < -0.55f);
            n.down |= held(1, IsGamepadButtonDown(pad, GAMEPAD_BUTTON_LEFT_FACE_DOWN) || ly > 0.55f);
            n.left |= held(2, IsGamepadButtonDown(pad, GAMEPAD_BUTTON_LEFT_FACE_LEFT) || lx < -0.55f);
            n.right |= held(3, IsGamepadButtonDown(pad, GAMEPAD_BUTTON_LEFT_FACE_RIGHT) || lx > 0.55f);
            n.confirm |= IsGamepadButtonPressed(pad, GAMEPAD_BUTTON_RIGHT_FACE_DOWN);
            n.back |= IsGamepadButtonPressed(pad, GAMEPAD_BUTTON_RIGHT_FACE_RIGHT);
            n.clear |= IsGamepadButtonPressed(pad, GAMEPAD_BUTTON_RIGHT_FACE_UP);
            n.restore |= IsGamepadButtonPressed(pad, GAMEPAD_BUTTON_RIGHT_FACE_LEFT);
            n.l1 |= IsGamepadButtonPressed(pad, GAMEPAD_BUTTON_LEFT_TRIGGER_1);
            n.r1 |= IsGamepadButtonPressed(pad, GAMEPAD_BUTTON_RIGHT_TRIGGER_1);
            n.guide |= IsGamepadButtonPressed(pad, GAMEPAD_BUTTON_MIDDLE);
        }
        // Mouse: só conta movimento de verdade dentro da janela (e nada durante o roteiro de teste).
        static Vector2 s_lastMouse{-1.0f, -1.0f};
        const Vector2 mouse = GetMousePosition();
        n.mouse = ImVec2((mouse.x - g_origin.x) / g_scale, (mouse.y - g_origin.y) / g_scale);
        const bool scripted = !g_steps.empty();
        const bool onScreen = IsCursorOnScreen() && !scripted;
        n.mouseMoved = onScreen && s_lastMouse.x >= 0.0f &&
                       (std::fabs(mouse.x - s_lastMouse.x) + std::fabs(mouse.y - s_lastMouse.y)) > 0.5f;
        s_lastMouse = mouse;
        n.click = onScreen && IsMouseButtonPressed(MOUSE_BUTTON_LEFT);
        n.rightClick = onScreen && IsMouseButtonPressed(MOUSE_BUTTON_RIGHT);
        n.wheel = onScreen ? GetMouseWheelMove() : 0.0f;
        if (!onScreen)
            n.mouse = ImVec2(-1000.0f, -1000.0f);

        const std::string &a = g_action;
        n.up |= a == "up";
        n.down |= a == "down";
        n.left |= a == "left";
        n.right |= a == "right";
        n.confirm |= a == "ok";
        n.back |= a == "back";
        n.l1 |= a == "l1";
        n.r1 |= a == "r1";
        n.clear |= a == "del";
        n.restore |= a == "restore";
        g_nav = n;
    }

    const Nav &nav()
    {
        return g_nav;
    }

    bool inside(ImVec2 point, ImVec2 min, ImVec2 max)
    {
        return point.x >= min.x && point.y >= min.y && point.x < max.x && point.y < max.y;
    }

    bool testF1()
    {
        return g_action == "f1";
    }

    bool testF11()
    {
        return g_action == "f11";
    }

    bool testKey(std::string &name)
    {
        if (g_action.rfind("tecla:", 0) != 0)
            return false;
        name = g_action.substr(6);
        return true;
    }

    bool testRunning()
    {
        advanceScript(); // só para ler a variável na primeira chamada
        return !g_steps.empty() && g_step < g_steps.size();
    }

    void afterDraw(bool f12Captures)
    {
        std::string name = g_shot;
        if (name.empty() && f12Captures && IsKeyPressed(KEY_F12))
        {
            char stamp[32];
            const std::time_t t = std::time(nullptr);
            std::tm local{};
#ifdef _WIN32
            localtime_s(&local, &t);
#else
            localtime_r(&t, &local);
#endif
            std::strftime(stamp, sizeof(stamp), "%Y%m%d_%H%M%S", &local);
            name = std::string("omnitrix_") + stamp;
        }
        if (!name.empty())
        {
            g_shot.clear();
            const std::filesystem::path dir = (g_root.empty() ? std::filesystem::current_path() : g_root) / "logs" / "capturas";
            std::error_code error;
            std::filesystem::create_directories(dir, error);
            const std::filesystem::path file = dir / (name + ".png");
            rlDrawRenderBatchActive();
            Image shot = LoadImageFromScreen();
            const bool saved = ExportImage(shot, file.string().c_str());
            UnloadImage(shot);
            std::cerr << "[ui-teste] captura " << (saved ? "salva em " : "falhou: ") << file.string() << std::endl;
        }
        if (g_quit)
        {
            ps2x::settings::save();
            std::cerr << "[ui-teste] fim do roteiro" << std::endl;
            std::cerr.flush();
            std::_Exit(0);
        }
    }

    // ---------------------------------------------------------------- quadro

    ImVec2 toScreen(ImVec2 design)
    {
        return P(design);
    }
    float scale()
    {
        return g_scale;
    }
    double now()
    {
        return GetTime();
    }

    void beginFrame(float glowX, float alpha)
    {
        g_dl = ImGui::GetForegroundDrawList();
        g_alpha = 1.0f;
        const ImVec2 screen(static_cast<float>(GetScreenWidth()), static_cast<float>(GetScreenHeight()));
        g_dl->AddRectFilled(ImVec2(0, 0), screen, rgba(2, 6, 4, alpha));
        g_alpha = alpha;
        radial(ImVec2(1152.0f, 540.0f), ImVec2(1400.0f, 900.0f),
               {{0.0f, rgba(20, 90, 10, 0.35f)}, {0.75f, rgba(20, 90, 10, 0.0f)}});
        radial(ImVec2(glowX, 560.0f), ImVec2(900.0f, 700.0f),
               {{0.0f, rgba(80, 255, 40, 0.20f)}, {0.7f, rgba(80, 255, 40, 0.0f)}});
        // Grade hexagonal (56x97), opacidade .22 sob uma máscara elíptica.
        const float thickness = std::max(1.0f, S(1.2f));
        for (int row = 0; row * 97.0f < kHeight; ++row)
        {
            for (int column = 0; column * 56.0f < kWidth; ++column)
            {
                const float x = column * 56.0f, y = row * 97.0f;
                const float dx = (x + 28.0f - 960.0f) / 1100.0f, dy = (y + 48.0f - 540.0f) / 800.0f;
                const float d = std::sqrt(dx * dx + dy * dy);
                const float mask = std::clamp((0.9f - d) / 0.6f, 0.0f, 1.0f);
                if (mask <= 0.01f)
                    continue;
                const ImU32 c = fade(rgba(102, 255, 51, 0.22f * mask));
                const ImVec2 pts[] = {P({x + 28, y}),      P({x + 56, y + 16}), P({x + 56, y + 48}),
                                      P({x + 28, y + 64}), P({x, y + 48}),      P({x, y + 16})};
                g_dl->AddPolyline(pts, 6, c, ImDrawFlags_Closed, thickness);
                g_dl->AddLine(P({x + 28, y + 64}), P({x + 28, y + 97}), c, thickness);
                g_dl->AddLine(P({x, y + 16}), P({x, y}), c, thickness);
            }
        }
    }

    void endFrame()
    {
        const float saved = g_alpha;
        // Vinheta: transparente até 55%, preto .85 nos cantos.
        radial(ImVec2(960.0f, 540.0f), ImVec2(1357.0f, 764.0f),
               {{0.0f, rgba(0, 0, 0, 0.0f)}, {0.55f, rgba(0, 0, 0, 0.0f)}, {1.0f, rgba(0, 0, 0, 0.85f)}}, 72);
        // Sem linhas de varredura (efeito de TV): a imagem fica limpa.
        (void)saved;
        g_alpha = 1.0f;
    }

    // ---------------------------------------------------------------- texto

    ImFont *font(Font which)
    {
        return g_fonts[static_cast<int>(which)];
    }

    namespace
    {
        // O ImGui dá à fonte a altura ascendente+descendente; o CSS do esboço dá o "em". Estes
        // fatores (hhea das fontes) deixam o texto do tamanho do esboço.
        float pixelSize(Font which, float size)
        {
            const float em = which == Font::Title ? 1.275f : which == Font::Mono ? 1.0f : 1.2f;
            return std::max(6.0f, std::round(size * em * g_scale));
        }
    }

    ImVec2 measure(Font which, float size, const char *text, float spacing)
    {
        ImFont *f = font(which);
        if (!f || !text)
            return ImVec2(0, 0);
        std::string translated;
        if (english())
        {
            translated = tr(text);
            text = translated.c_str();
        }
        const float px = pixelSize(which, size);
        ImVec2 total = f->CalcTextSizeA(px, FLT_MAX, 0.0f, text);
        if (spacing != 0.0f)
        {
            int count = 0;
            for (const char *p = text; *p;)
            {
                unsigned int c = 0;
                p += ImTextCharFromUtf8(&c, p, nullptr);
                ++count;
            }
            total.x += S(spacing) * count;
        }
        return ImVec2(total.x / g_scale, total.y / g_scale);
    }

    void text(Font which, float size, ImVec2 pos, ImU32 color, const char *text, float spacing)
    {
        ImFont *f = font(which);
        if (!f || !text || !*text)
            return;
        std::string translated;
        if (english())
        {
            translated = tr(text);
            text = translated.c_str();
        }
        const float px = pixelSize(which, size);
        ImVec2 at = P(pos);
        at.x = std::round(at.x);
        at.y = std::round(at.y);
        color = fade(color);
        if (spacing == 0.0f)
        {
            g_dl->AddText(f, px, at, color, text);
            return;
        }
        for (const char *p = text; *p;)
        {
            unsigned int c = 0;
            const int length = ImTextCharFromUtf8(&c, p, nullptr);
            g_dl->AddText(f, px, at, color, p, p + length);
            at.x += f->CalcTextSizeA(px, FLT_MAX, 0.0f, p, p + length).x + S(spacing);
            p += length;
        }
    }

    void textFx(Font which, float size, ImVec2 pos, ImU32 color, const char *str, const TextFx &fx, float spacing)
    {
        if (fx.glow && fx.glowRadius > 0.0f)
        {
            const float alpha = static_cast<float>((fx.glow >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f;
            for (int ring = 1; ring <= 2; ++ring)
            {
                const float r = fx.glowRadius * ring / 2.0f;
                const int steps = 10;
                for (int i = 0; i < steps; ++i)
                {
                    const float a = 2.0f * kPi * i / steps;
                    text(which, size, ImVec2(pos.x + std::cos(a) * r, pos.y + std::sin(a) * r),
                         withAlpha(fx.glow, alpha * (ring == 1 ? 0.16f : 0.07f)), str, spacing);
                }
            }
        }
        if (fx.shadow)
            text(which, size, ImVec2(pos.x + fx.shadowOffset.x, pos.y + fx.shadowOffset.y), fx.shadow, str, spacing);
        if (fx.stroke && fx.strokeWidth > 0.0f)
        {
            for (int i = 0; i < 8; ++i)
            {
                const float a = 2.0f * kPi * i / 8;
                text(which, size, ImVec2(pos.x + std::cos(a) * fx.strokeWidth, pos.y + std::sin(a) * fx.strokeWidth),
                     fx.stroke, str, spacing);
            }
        }
        text(which, size, pos, color, str, spacing);
    }

    std::vector<std::string> wrap(Font which, float size, const std::string &str, float maxWidth)
    {
        std::vector<std::string> lines;
        std::string current;
        std::stringstream words(tr(str));
        std::string word;
        while (words >> word)
        {
            // Palavra maior que a linha (um endereço, por exemplo): quebra depois de '/' ou '-',
            // ou onde couber, sem cortar um caractere UTF-8 no meio.
            while (measure(which, size, word.c_str()).x > maxWidth && word.size() > 1)
            {
                if (!current.empty())
                {
                    lines.push_back(current);
                    current.clear();
                }
                size_t fit = 0, breakAt = 0;
                for (size_t i = 1; i < word.size(); ++i)
                {
                    if ((static_cast<unsigned char>(word[i]) & 0xC0) == 0x80)
                        continue;
                    if (measure(which, size, word.substr(0, i).c_str()).x > maxWidth)
                        break;
                    fit = i;
                    if (word[i - 1] == '/' || word[i - 1] == '-')
                        breakAt = i;
                }
                const size_t cut = breakAt > fit / 2 ? breakAt : std::max<size_t>(fit, 1);
                lines.push_back(word.substr(0, cut));
                word.erase(0, cut);
            }
            const std::string candidate = current.empty() ? word : current + " " + word;
            if (!current.empty() && measure(which, size, candidate.c_str()).x > maxWidth)
            {
                lines.push_back(current);
                current = word;
            }
            else
                current = candidate;
        }
        if (!current.empty())
            lines.push_back(current);
        return lines;
    }

    // ---------------------------------------------------------------- formas

    void radial(ImVec2 center, ImVec2 radius, const std::vector<Stop> &stops, int segments)
    {
        if (stops.empty())
            return;
        std::vector<float> rings;
        for (const Stop &stop : stops)
        {
            if (stop.at > 0.0f)
                rings.push_back(stop.at);
        }
        // Anéis extras para a passagem de cor ficar suave.
        std::vector<float> all = {0.0f};
        float previous = 0.0f;
        for (float r : rings)
        {
            const int extra = std::max(1, static_cast<int>((r - previous) * 10.0f));
            for (int k = 1; k <= extra; ++k)
                all.push_back(previous + (r - previous) * k / extra);
            previous = r;
        }
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        const int ringCount = static_cast<int>(all.size());
        const int vertices = 1 + (ringCount - 1) * segments;
        const int indices = segments * 3 + (ringCount - 2) * segments * 6;
        g_dl->PrimReserve(indices, vertices);
        const ImDrawIdx base = static_cast<ImDrawIdx>(g_dl->_VtxCurrentIdx);
        g_dl->PrimWriteVtx(P(center), uv, fade(colorAt(stops, 0.0f)));
        for (int r = 1; r < ringCount; ++r)
        {
            const ImU32 c = fade(colorAt(stops, all[r]));
            for (int s = 0; s < segments; ++s)
            {
                const float a = 2.0f * kPi * s / segments;
                g_dl->PrimWriteVtx(P(ImVec2(center.x + std::cos(a) * radius.x * all[r], center.y + std::sin(a) * radius.y * all[r])),
                                   uv, c);
            }
        }
        for (int s = 0; s < segments; ++s)
        {
            g_dl->PrimWriteIdx(base);
            g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + s));
            g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + (s + 1) % segments));
        }
        for (int r = 1; r < ringCount - 1; ++r)
        {
            const int inner = 1 + (r - 1) * segments, outer = 1 + r * segments;
            for (int s = 0; s < segments; ++s)
            {
                const int s1 = (s + 1) % segments;
                g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + inner + s));
                g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + outer + s));
                g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + outer + s1));
                g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + inner + s));
                g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + outer + s1));
                g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + inner + s1));
            }
        }
    }

    void discGradient(ImVec2 c, float r, ImVec2 focus, float gradientRadius, const std::vector<Stop> &stops)
    {
        const int segments = 64, rings = 10;
        const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
        auto colorOf = [&](ImVec2 p) {
            const float dx = p.x - focus.x, dy = p.y - focus.y;
            return fade(colorAt(stops, std::sqrt(dx * dx + dy * dy) / std::max(1e-3f, gradientRadius)));
        };
        g_dl->PrimReserve(segments * 3 + (rings - 1) * segments * 6, 1 + rings * segments);
        const ImDrawIdx base = static_cast<ImDrawIdx>(g_dl->_VtxCurrentIdx);
        g_dl->PrimWriteVtx(P(c), uv, colorOf(c));
        for (int ring = 1; ring <= rings; ++ring)
        {
            const float rr = r * ring / rings;
            for (int seg = 0; seg < segments; ++seg)
            {
                const float a = 2.0f * kPi * seg / segments;
                const ImVec2 p(c.x + std::cos(a) * rr, c.y + std::sin(a) * rr);
                g_dl->PrimWriteVtx(P(p), uv, colorOf(p));
            }
        }
        for (int seg = 0; seg < segments; ++seg)
        {
            g_dl->PrimWriteIdx(base);
            g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + seg));
            g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + 1 + (seg + 1) % segments));
        }
        for (int ring = 1; ring < rings; ++ring)
        {
            const int inner = 1 + (ring - 1) * segments, outer = 1 + ring * segments;
            for (int seg = 0; seg < segments; ++seg)
            {
                const int s1 = (seg + 1) % segments;
                g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + inner + seg));
                g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + outer + seg));
                g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + outer + s1));
                g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + inner + seg));
                g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + outer + s1));
                g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(base + inner + s1));
            }
        }
    }

    void circle(ImVec2 center, float radius, ImU32 color, float thickness)
    {
        g_dl->AddCircle(P(center), S(radius), fade(color), 0, std::max(1.0f, S(thickness)));
    }
    void circleFilled(ImVec2 center, float radius, ImU32 color)
    {
        g_dl->AddCircleFilled(P(center), S(radius), fade(color));
    }
    void glowCircle(ImVec2 center, float radius, ImU32 color, float thickness, float spread)
    {
        const float alpha = static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f;
        for (int i = 3; i >= 1; --i)
            circle(center, radius, withAlpha(color, alpha * 0.11f * (4 - i)), thickness + spread * i * 0.66f);
        circle(center, radius, color, thickness);
    }
    void line(ImVec2 a, ImVec2 b, ImU32 color, float thickness)
    {
        g_dl->AddLine(P(a), P(b), fade(color), std::max(1.0f, S(thickness)));
    }
    void glowLine(ImVec2 a, ImVec2 b, ImU32 color, float thickness, float spread)
    {
        const float alpha = static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f;
        for (int i = 3; i >= 1; --i)
            line(a, b, withAlpha(color, alpha * 0.11f * (4 - i)), thickness + spread * i * 0.66f);
        line(a, b, color, thickness);
    }
    void rectFilled(ImVec2 min, ImVec2 max, ImU32 color, float rounding)
    {
        g_dl->AddRectFilled(P(min), P(max), fade(color), S(rounding));
    }
    void rect(ImVec2 min, ImVec2 max, ImU32 color, float thickness, float rounding)
    {
        g_dl->AddRect(P(min), P(max), fade(color), S(rounding), 0, std::max(1.0f, S(thickness)));
    }
    void rectGradientH(ImVec2 min, ImVec2 max, ImU32 left, ImU32 right)
    {
        g_dl->AddRectFilledMultiColor(P(min), P(max), fade(left), fade(right), fade(right), fade(left));
    }
    void rectGradientV(ImVec2 min, ImVec2 max, ImU32 top, ImU32 bottom)
    {
        g_dl->AddRectFilledMultiColor(P(min), P(max), fade(top), fade(top), fade(bottom), fade(bottom));
    }
    void poly(const std::vector<ImVec2> &points, ImU32 color)
    {
        std::vector<ImVec2> screen;
        screen.reserve(points.size());
        for (const ImVec2 &p : points)
            screen.push_back(P(p));
        g_dl->AddConvexPolyFilled(screen.data(), static_cast<int>(screen.size()), fade(color));
    }
    void polyGradient(const std::vector<ImVec2> &points, ImVec2 from, ImVec2 to, ImU32 colorFrom, ImU32 colorTo)
    {
        const int start = g_dl->VtxBuffer.Size;
        poly(points, colorFrom);
        const int end = g_dl->VtxBuffer.Size;
        // Interpola também o alfa.
        const ImVec2 a = P(from), b = P(to);
        const ImVec2 d(b.x - a.x, b.y - a.y);
        const float length2 = std::max(1e-4f, d.x * d.x + d.y * d.y);
        const ImU32 c0 = fade(colorFrom), c1 = fade(colorTo);
        for (int i = start; i < end; ++i)
        {
            ImDrawVert &v = g_dl->VtxBuffer[i];
            const float t = std::clamp(((v.pos.x - a.x) * d.x + (v.pos.y - a.y) * d.y) / length2, 0.0f, 1.0f);
            const ImU32 c = lerpColor(c0, c1, t);
            const float keep = static_cast<float>((v.col >> IM_COL32_A_SHIFT) & 0xFF) /
                               std::max(1.0f, static_cast<float>((c0 >> IM_COL32_A_SHIFT) & 0xFF));
            v.col = withAlpha(c, std::min(1.0f, keep) * static_cast<float>((c >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f);
        }
    }
    void polyline(const std::vector<ImVec2> &points, ImU32 color, float thickness, bool closed)
    {
        std::vector<ImVec2> screen;
        screen.reserve(points.size());
        for (const ImVec2 &p : points)
            screen.push_back(P(p));
        g_dl->AddPolyline(screen.data(), static_cast<int>(screen.size()), fade(color),
                          closed ? ImDrawFlags_Closed : ImDrawFlags_None, std::max(1.0f, S(thickness)));
    }
    void glowPolyline(const std::vector<ImVec2> &points, ImU32 color, float thickness, bool closed, float spread)
    {
        const float alpha = static_cast<float>((color >> IM_COL32_A_SHIFT) & 0xFF) / 255.0f;
        for (int i = 3; i >= 1; --i)
            polyline(points, withAlpha(color, alpha * 0.11f * (4 - i)), thickness + spread * i * 0.66f, closed);
        polyline(points, color, thickness, closed);
    }

    void arrow(ImVec2 c, float size, bool right, ImU32 color)
    {
        const float h = size * 0.5f, w = size * 0.45f;
        if (right)
            poly({ImVec2(c.x - w, c.y - h), ImVec2(c.x + w, c.y), ImVec2(c.x - w, c.y + h)}, color);
        else
            poly({ImVec2(c.x + w, c.y - h), ImVec2(c.x + w, c.y + h), ImVec2(c.x - w, c.y)}, color);
    }

    void checkMark(ImVec2 c, float size, ImU32 color, float thickness)
    {
        polyline({ImVec2(c.x - size * 0.42f, c.y), ImVec2(c.x - size * 0.12f, c.y + size * 0.3f),
                  ImVec2(c.x + size * 0.45f, c.y - size * 0.32f)},
                 color, thickness, false);
    }

    // ---------------------------------------------------------------- peças

    float buttonGlyph(Prompt::Kind kind, ImVec2 c, float height, const char *key)
    {
        const float r = height * 0.5f;
        auto roundButton = [&]() {
            discGradient(c, r, ImVec2(c.x - r * 0.3f, c.y - r * 0.4f), r * 1.6f,
                         {{0.0f, rgba(90, 95, 102)}, {0.7f, rgba(21, 24, 28)}, {1.0f, rgba(21, 24, 28)}});
            circle(c, r, rgba(138, 144, 152), 2.0f);
        };
        // Estilo Xbox / Nintendo: a letra do botão que fica na mesma posição.
        const char *face = kind == Prompt::Cross      ? "cross"
                           : kind == Prompt::Circle   ? "circle"
                           : kind == Prompt::Square   ? "square"
                           : kind == Prompt::Triangle ? "triangle"
                                                      : nullptr;
        if (const std::string letter = face ? ps2x::icons::label(face) : std::string(); !letter.empty())
        {
            const bool xbox = ps2x::icons::style() == ps2x::icons::Style::Xbox;
            const ImU32 color = !xbox                      ? rgba(240, 240, 240)
                                : kind == Prompt::Cross    ? rgba(108, 200, 72)
                                : kind == Prompt::Circle   ? rgba(240, 84, 74)
                                : kind == Prompt::Square   ? rgba(70, 156, 240)
                                                           : rgba(250, 200, 50);
            roundButton();
            const ImVec2 size = measure(Font::Text800, height * 0.62f, letter.c_str());
            text(Font::Text800, height * 0.62f, ImVec2(c.x - size.x * 0.5f, c.y - size.y * 0.5f), color, letter.c_str());
            return height;
        }
        switch (kind)
        {
        case Prompt::Cross:
            roundButton();
            line(ImVec2(c.x - r * 0.32f, c.y - r * 0.32f), ImVec2(c.x + r * 0.32f, c.y + r * 0.32f), rgba(127, 178, 255), r * 0.11f);
            line(ImVec2(c.x + r * 0.32f, c.y - r * 0.32f), ImVec2(c.x - r * 0.32f, c.y + r * 0.32f), rgba(127, 178, 255), r * 0.11f);
            return height;
        case Prompt::Circle:
            roundButton();
            circle(c, r * 0.36f, rgba(255, 106, 106), r * 0.1f);
            return height;
        case Prompt::Triangle:
            roundButton();
            polyline({ImVec2(c.x, c.y - r * 0.38f), ImVec2(c.x + r * 0.4f, c.y + r * 0.3f), ImVec2(c.x - r * 0.4f, c.y + r * 0.3f)},
                     rgba(62, 224, 176), r * 0.1f, true);
            return height;
        case Prompt::Square:
            roundButton();
            rect(ImVec2(c.x - r * 0.32f, c.y - r * 0.32f), ImVec2(c.x + r * 0.32f, c.y + r * 0.32f), rgba(255, 128, 214), r * 0.1f);
            return height;
        case Prompt::LeftRight:
        case Prompt::UpDown:
        case Prompt::Key:
        {
            const float width = kind == Prompt::Key ? std::max(height * 1.6f, measure(Font::Text700, height * 0.43f, key ? key : "").x + height * 0.7f)
                                                    : height * 1.6f;
            const ImVec2 min(c.x - width * 0.5f, c.y - r), max(c.x + width * 0.5f, c.y + r);
            rectGradientV(min, max, rgba(70, 75, 82), rgba(21, 24, 28));
            rect(min, max, rgba(138, 144, 152), 2.0f, height * 0.2f);
            const ImU32 light = rgba(232, 232, 232);
            if (kind == Prompt::LeftRight)
            {
                arrow(ImVec2(c.x - height * 0.22f, c.y), height * 0.3f, false, light);
                arrow(ImVec2(c.x + height * 0.22f, c.y), height * 0.3f, true, light);
            }
            else if (kind == Prompt::UpDown)
            {
                const float s = height * 0.13f;
                poly({ImVec2(c.x - height * 0.22f, c.y - s), ImVec2(c.x - height * 0.22f + s, c.y + s), ImVec2(c.x - height * 0.22f - s, c.y + s)}, light);
                poly({ImVec2(c.x + height * 0.22f - s, c.y - s), ImVec2(c.x + height * 0.22f + s, c.y - s), ImVec2(c.x + height * 0.22f, c.y + s)}, light);
            }
            else if (key)
            {
                const ImVec2 size = measure(Font::Text700, height * 0.43f, key);
                text(Font::Text700, height * 0.43f, ImVec2(c.x - size.x * 0.5f, c.y - size.y * 0.5f), light, key);
            }
            return width;
        }
        }
        return height;
    }

    void chrome(const char *title, const char *subtitle, const std::vector<Prompt> &prompts)
    {
        // Título
        const float titleSize = 64.0f, subSize = 26.0f;
        const ImVec2 titleDim = measure(Font::Title, titleSize, title, 3.0f);
        const ImVec2 subDim = subtitle ? measure(Font::Title, subSize, subtitle, 6.0f) : ImVec2(0, 0);
        const float total = titleDim.x + (subtitle ? 16.0f + subDim.x : 0.0f);
        const float left = 960.0f - total * 0.5f;
        const float titleTop = 71.0f - titleDim.y * 0.5f;
        TextFx fx;
        fx.stroke = rgba(15, 63, 4);
        fx.strokeWidth = 2.0f;
        fx.shadow = rgba(10, 42, 2);
        fx.shadowOffset = ImVec2(3.0f, 4.0f);
        fx.glow = green(0.9f);
        fx.glowRadius = 14.0f;
        textFx(Font::Title, titleSize, ImVec2(left, titleTop), IM_COL32_WHITE, title, fx, 3.0f);
        if (subtitle)
            text(Font::Title, subSize, ImVec2(left + titleDim.x + 16.0f, 71.0f - subDim.y * 0.5f), green(), subtitle, 6.0f);

        // Dicas de botões
        const float promptHeight = 46.0f, labelSize = 30.0f;
        float promptsWidth = 0.0f;
        std::vector<float> glyphWidths;
        for (const Prompt &p : prompts)
        {
            const float gw = p.kind == Prompt::Key ? std::max(promptHeight * 1.6f, measure(Font::Text700, promptHeight * 0.43f, p.key.c_str()).x + promptHeight * 0.7f)
                             : (p.kind == Prompt::LeftRight || p.kind == Prompt::UpDown) ? promptHeight * 1.6f
                                                                                         : promptHeight;
            glyphWidths.push_back(gw);
            promptsWidth += gw + 12.0f + measure(Font::Text700, labelSize, p.label.c_str()).x;
        }
        promptsWidth += 46.0f * std::max(0, static_cast<int>(prompts.size()) - 1);
        float x = 960.0f - promptsWidth * 0.5f;
        const float cy = 1003.0f;
        for (size_t i = 0; i < prompts.size(); ++i)
        {
            const Prompt &p = prompts[i];
            buttonGlyph(p.kind, ImVec2(x + glyphWidths[i] * 0.5f, cy), promptHeight, p.key.c_str());
            x += glyphWidths[i] + 12.0f;
            const ImVec2 dim = measure(Font::Text700, labelSize, p.label.c_str());
            TextFx glow;
            glow.glow = green(0.6f);
            glow.glowRadius = 6.0f;
            textFx(Font::Text700, labelSize, ImVec2(x, cy - dim.y * 0.5f), IM_COL32_WHITE, p.label.c_str(), glow);
            x += dim.x + 46.0f;
        }

        // Faixas: cantos abertos e duas linhas com um vão para o título/dicas.
        auto bar = [&](float top, float halfGap) {
            const ImU32 g = green();
            for (int side = 0; side < 2; ++side)
            {
                const float x0 = side == 0 ? 40.0f : 1846.0f;
                const float inner = side == 0 ? x0 + 34.0f : x0;
                const float outer = side == 0 ? x0 : x0 + 34.0f;
                glowPolyline({ImVec2(inner, top + 2.0f), ImVec2(outer + (side == 0 ? 2.0f : -2.0f), top + 2.0f),
                              ImVec2(outer + (side == 0 ? 2.0f : -2.0f), top + 32.0f), ImVec2(inner, top + 32.0f)},
                             g, 4.0f, false, 8.0f);
            }
            const float gapLeft = 960.0f - halfGap, gapRight = 960.0f + halfGap;
            for (int k = 0; k < 2; ++k)
            {
                const float y = top + (k == 0 ? 10.0f : 23.0f);
                const float t = k == 0 ? 4.0f : 2.0f;
                const ImU32 c = green(k == 0 ? 1.0f : 0.7f);
                if (gapLeft - 10.0f > 70.0f)
                {
                    glowLine(ImVec2(70.0f, y), ImVec2(gapLeft - 10.0f, y), c, t, k == 0 ? 10.0f : 5.0f);
                    glowLine(ImVec2(gapRight + 10.0f, y), ImVec2(1850.0f, y), c, t, k == 0 ? 10.0f : 5.0f);
                    rectGradientH(ImVec2(gapLeft - 10.0f, y - t * 0.5f), ImVec2(gapLeft, y + t * 0.5f), c, withAlpha(c, 0.0f));
                    rectGradientH(ImVec2(gapRight, y - t * 0.5f), ImVec2(gapRight + 10.0f, y + t * 0.5f), withAlpha(c, 0.0f), c);
                }
            }
        };
        bar(58.0f, total * 0.5f + 60.0f);
        bar(990.0f, promptsWidth * 0.5f + 30.0f);
    }

    void panel(ImVec2 pos, ImVec2 size, float alpha)
    {
        const float saved = g_alpha;
        g_alpha *= alpha;
        const float c = 40.0f, w = size.x, h = size.y;
        auto at = [&](float x, float y) { return ImVec2(pos.x + x, pos.y + y); };
        const float angle = 160.0f * kPi / 180.0f;
        const ImVec2 dir(std::sin(angle), -std::cos(angle));
        const float length = std::fabs(w * dir.x) + std::fabs(h * dir.y);
        const ImVec2 mid = at(w * 0.5f, h * 0.5f);
        polyGradient({at(c, 0), at(w, 0), at(w, h - c), at(w - c, h), at(0, h), at(0, c)},
                     ImVec2(mid.x - dir.x * length * 0.5f, mid.y - dir.y * length * 0.5f),
                     ImVec2(mid.x + dir.x * length * 0.5f, mid.y + dir.y * length * 0.5f), rgba(14, 40, 8, 0.92f),
                     rgba(3, 14, 2, 0.95f));
        glowPolyline({at(c, 2), at(w - 2, 2), at(w - 2, h - c), at(w - c, h - 2), at(2, h - 2), at(2, c)}, green(), 3.0f,
                     true, 8.0f);
        line(at(c + 30, 2), at(c + 190, 2), rgba(217, 255, 176), 7.0f);
        line(at(w - 200, h - 2), at(w - 50, h - 2), rgba(217, 255, 176), 7.0f);
        g_alpha = saved;
    }

    void icon(Icon which, ImVec2 c, float k, ImU32 color)
    {
        auto L = [&](float x, float y) { return ImVec2(c.x + x * k, c.y + y * k); };
        auto stroke = [&](std::vector<ImVec2> pts, float w, bool closed) { polyline(pts, color, w * k, closed); };
        auto arcPoints = [&](std::vector<ImVec2> &out, float cx, float cy, float r, float a0, float a1, int n) {
            for (int i = 0; i <= n; ++i)
            {
                const float a = (a0 + (a1 - a0) * i / n) * kPi / 180.0f;
                out.push_back(L(cx + std::cos(a) * r, cy + std::sin(a) * r));
            }
        };
        auto centeredText = [&](const char *str, float size, float baseline) {
            const ImVec2 dim = measure(Font::Title, size * k, str);
            text(Font::Title, size * k, ImVec2(c.x - dim.x * 0.5f, c.y + (baseline - size * 0.78f) * k), color, str);
        };
        switch (which)
        {
        case Icon::Language:
        {
            std::vector<ImVec2> p;
            arcPoints(p, -26, -12, 8, 180, 270, 4);
            arcPoints(p, 14, -12, 8, 270, 360, 4);
            arcPoints(p, 14, 8, 8, 0, 90, 4);
            p.push_back(L(-4, 16));
            p.push_back(L(-18, 28));
            p.push_back(L(-18, 16));
            arcPoints(p, -26, 8, 8, 90, 180, 4);
            stroke(p, 5, true);
            centeredText("Aa", 20, 5);
            break;
        }
        case Icon::Video:
            rect(L(-30, -22), L(30, 16), color, 5 * k, 5 * k);
            stroke({L(-12, 26), L(12, 26)}, 5, false);
            stroke({L(0, 16), L(0, 26)}, 5, false);
            poly({L(-6, -11), L(8, -3), L(-6, 5)}, color);
            break;
        case Icon::HdPack:
            rect(L(-30, -22), L(30, 22), color, 5 * k, 6 * k);
            centeredText("HD", 26, 10);
            break;
        case Icon::Performance:
        {
            std::vector<ImVec2> p;
            arcPoints(p, 0, 14, 30, 180, 360, 20);
            stroke(p, 5, false);
            stroke({L(0, 14), L(16, -12)}, 6, false);
            circleFilled(L(0, 14), 6 * k, color);
            break;
        }
        case Icon::Audio:
        {
            poly({L(-28, -10), L(-16, -10), L(-16, 10), L(-28, 10)}, color);
            poly({L(-16, -10), L(0, -24), L(0, 24), L(-16, 10)}, color);
            std::vector<ImVec2> a, b;
            arcPoints(a, -2.6f, 0, 16.2f, -48, 48, 10);
            arcPoints(b, -3.6f, 0, 28.0f, -45, 45, 14);
            stroke(a, 5, false);
            stroke(b, 5, false);
            break;
        }
        case Icon::Controls:
        {
            std::vector<ImVec2> p;
            p.push_back(L(-24, -14));
            p.push_back(L(24, -14));
            arcPoints(p, 24, 0, 14, -90, -20, 4);
            p.push_back(L(32, 20));
            arcPoints(p, 24, 18, 8.5f, 10, 120, 5);
            p.push_back(L(10, 16));
            p.push_back(L(-10, 16));
            arcPoints(p, -24, 18, 8.5f, 60, 170, 5);
            p.push_back(L(-37, 4));
            arcPoints(p, -24, 0, 14, 200, 270, 4);
            stroke(p, 5, true);
            stroke({L(-20, -2), L(-8, -2)}, 4, false);
            stroke({L(-14, -8), L(-14, 4)}, 4, false);
            circleFilled(L(14, -4), 3.5f * k, color);
            circleFilled(L(21, 3), 3.5f * k, color);
            break;
        }
        case Icon::Saves:
            stroke({L(-20, -28), L(8, -28), L(22, -14), L(22, 28), L(-20, 28)}, 5, true);
            rectFilled(L(-11, -6), L(11, 16), color);
            stroke({L(-12, -18), L(0, -18)}, 5, false);
            break;
        case Icon::Hacks:
            stroke({L(-12, -20), L(-30, 0), L(-12, 20)}, 5, false);
            stroke({L(12, -20), L(30, 0), L(12, 20)}, 5, false);
            stroke({L(6, -26), L(-6, 26)}, 5, false);
            break;
        case Icon::Advanced:
            circle(c, 11 * k, color, 5 * k);
            for (int i = 0; i < 8; ++i)
            {
                const float a = i * kPi / 4.0f;
                stroke({L(std::cos(a) * 20, std::sin(a) * 20), L(std::cos(a) * 29, std::sin(a) * 29)}, 5, false);
            }
            circle(c, 20 * k, color, 4 * k);
            break;
        }
    }

    namespace
    {
        // Recorte de um polígono convexo por outro (Sutherland-Hodgman).
        std::vector<ImVec2> clipConvex(const std::vector<ImVec2> &subject, const std::vector<ImVec2> &clip)
        {
            std::vector<ImVec2> output = subject;
            for (size_t i = 0; i < clip.size() && !output.empty(); ++i)
            {
                const ImVec2 a = clip[i], b = clip[(i + 1) % clip.size()];
                auto insideEdge = [&](ImVec2 p) { return (b.x - a.x) * (p.y - a.y) - (b.y - a.y) * (p.x - a.x) >= 0.0f; };
                auto intersect = [&](ImVec2 p, ImVec2 q) {
                    const float a1 = b.y - a.y, b1 = a.x - b.x, c1 = a1 * a.x + b1 * a.y;
                    const float a2 = q.y - p.y, b2 = p.x - q.x, c2 = a2 * p.x + b2 * p.y;
                    const float det = a1 * b2 - a2 * b1;
                    if (std::fabs(det) < 1e-6f)
                        return p;
                    return ImVec2((b2 * c1 - b1 * c2) / det, (a1 * c2 - a2 * c1) / det);
                };
                std::vector<ImVec2> input = output;
                output.clear();
                for (size_t j = 0; j < input.size(); ++j)
                {
                    const ImVec2 current = input[j], previous = input[(j + input.size() - 1) % input.size()];
                    if (insideEdge(current))
                    {
                        if (!insideEdge(previous))
                            output.push_back(intersect(previous, current));
                        output.push_back(current);
                    }
                    else if (insideEdge(previous))
                        output.push_back(intersect(previous, current));
                }
            }
            return output;
        }

        // Emblema do Omnitrix (desenhado no estilo da imagem de referência "Emblema
        // Omnitrix Neon Verde"): corpo preto com borda cinza, abas em cima e embaixo, 4 botões
        // verdes, anel cinza claro, anel preto e o rosto com a ampulheta verde entre triângulos
        // cinza. Unidades: raio externo = 550; k converte para coordenadas de projeto.
        constexpr ImU32 kInk = IM_COL32(8, 9, 8, 255);

        void ringBand(ImVec2 c, float r0, float r1, ImU32 color, int segments = 96)
        {
            // Faixa entre os raios r0 e r1 (r0 < r1).
            const ImVec2 uv = ImGui::GetFontTexUvWhitePixel();
            g_dl->PrimReserve(segments * 6, segments * 2);
            const ImDrawIdx base = static_cast<ImDrawIdx>(g_dl->_VtxCurrentIdx);
            const ImU32 col = fade(color);
            for (int i = 0; i < segments; ++i)
            {
                const float a = 2.0f * kPi * i / segments;
                g_dl->PrimWriteVtx(P(ImVec2(c.x + std::cos(a) * r0, c.y + std::sin(a) * r0)), uv, col);
                g_dl->PrimWriteVtx(P(ImVec2(c.x + std::cos(a) * r1, c.y + std::sin(a) * r1)), uv, col);
            }
            for (int i = 0; i < segments; ++i)
            {
                const ImDrawIdx i0 = static_cast<ImDrawIdx>(base + i * 2), i1 = static_cast<ImDrawIdx>(base + ((i + 1) % segments) * 2);
                g_dl->PrimWriteIdx(i0);
                g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(i0 + 1));
                g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(i1 + 1));
                g_dl->PrimWriteIdx(i0);
                g_dl->PrimWriteIdx(static_cast<ImDrawIdx>(i1 + 1));
                g_dl->PrimWriteIdx(i1);
            }
        }

        void arc(ImVec2 c, float r, float fromDeg, float toDeg, ImU32 color, float thickness)
        {
            std::vector<ImVec2> pts;
            const int steps = std::max(4, static_cast<int>(std::fabs(toDeg - fromDeg) / 3.0f));
            for (int i = 0; i <= steps; ++i)
            {
                const float a = (fromDeg + (toDeg - fromDeg) * i / steps) * kPi / 180.0f;
                pts.push_back(ImVec2(c.x + std::cos(a) * r, c.y + std::sin(a) * r));
            }
            polyline(pts, color, thickness, false);
        }

        std::vector<ImVec2> discPoints(ImVec2 c, float r, int segments = 72)
        {
            std::vector<ImVec2> pts;
            for (int i = 0; i < segments; ++i)
            {
                const float a = 2.0f * kPi * i / segments;
                pts.push_back(ImVec2(c.x + std::cos(a) * r, c.y + std::sin(a) * r));
            }
            return pts;
        }

        // Botão verde (gema) num encaixe cinza.
        void gem(ImVec2 at, float k, float glow)
        {
            circleFilled(at, 92 * k, kInk);
            circleFilled(at, 84 * k, rgba(128, 130, 128));
            arc(at, 76 * k, 200, 290, rgba(190, 192, 190), 6 * k);
            circleFilled(at, 66 * k, kInk);
            if (glow > 0.01f)
                glowCircle(at, 58 * k, green(0.5f * glow), 3 * k, 14 * k);
            discGradient(at, 58 * k, ImVec2(at.x - 14 * k, at.y - 18 * k), 80 * k,
                         {{0.0f, rgba(205, 255, 150)}, {0.45f, rgba(132, 238, 30)}, {1.0f, rgba(62, 150, 8)}});
            g_dl->AddEllipseFilled(P(ImVec2(at.x - 16 * k, at.y - 24 * k)), ImVec2(S(22 * k), S(13 * k)),
                                   fade(rgba(255, 255, 255, 0.75f)), -20.0f * kPi / 180.0f);
            circle(at, 58 * k, kInk, 5 * k);
        }

        void emblem(ImVec2 c, float k, float glow)
        {
            // Sempre o nosso Omnitrix desenhado (pedido do dono, 17/12/2026); a imagem de mods\icone
            // vale só para a janela, a barra de tarefas e o atalho.
            auto L = [&](float x, float y) { return ImVec2(c.x + x * k, c.y + y * k); };
            auto rot = [&](float deg, float x, float y) {
                const float a = deg * kPi / 180.0f;
                return L(x * std::cos(a) - y * std::sin(a), x * std::sin(a) + y * std::cos(a));
            };
            // Brilho neon por trás.
            glowCircle(c, 556 * k, green(0.55f * glow), 4 * k, 26 * k);
            // Abas de cima e de baixo.
            for (float side : {-1.0f, 1.0f})
            {
                const std::vector<ImVec2> tab = {L(-118, side * 470), L(118, side * 470), L(100, side * 598), L(-100, side * 598)};
                poly(tab, rgba(118, 120, 118));
                polyline(tab, kInk, 10 * k, true);
                const std::vector<ImVec2> shine = {L(-82, side * 560), L(-40, side * 560), L(-46, side * 586), L(-84, side * 586)};
                poly(shine, rgba(190, 192, 190));
            }
            // Corpo preto com borda cinza.
            circleFilled(c, 552 * k, kInk);
            ringBand(c, 506 * k, 540 * k, rgba(96, 98, 96));
            arc(c, 523 * k, 195, 255, rgba(176, 178, 176), 10 * k);
            arc(c, 523 * k, 15, 70, rgba(70, 72, 70), 10 * k);
            ringBand(c, 404 * k, 506 * k, rgba(24, 25, 24));
            // Placas cinza nas diagonais.
            for (float base : {-30.0f, 30.0f, 150.0f, 210.0f})
            {
                const std::vector<ImVec2> plate = {rot(base - 11, 408, 0), rot(base - 15, 535, 0), rot(base + 15, 535, 0),
                                                   rot(base + 11, 408, 0)};
                poly(plate, rgba(104, 106, 104));
                polyline(plate, kInk, 7 * k, true);
                poly({rot(base - 13, 500, 0), rot(base - 15, 533, 0), rot(base + 15, 533, 0), rot(base + 13, 500, 0)},
                     rgba(150, 152, 150));
            }
            circle(c, 552 * k, kInk, 12 * k);
            // Anel cinza claro e anel preto.
            ringBand(c, 342 * k, 404 * k, rgba(150, 152, 150));
            arc(c, 386 * k, 200, 300, rgba(200, 202, 200), 8 * k);
            circle(c, 404 * k, kInk, 9 * k);
            circleFilled(c, 342 * k, kInk);
            // Botões verdes.
            for (int i = 0; i < 4; ++i)
            {
                const float a = i * 90.0f;
                gem(rot(a, 452, 0), k, glow);
            }
            // Rosto: fundo preto (vira as barras do X), triângulos cinza e ampulheta verde.
            const std::vector<ImVec2> face = discPoints(c, 290 * k);
            const ImVec2 d(0.658f, -0.752f);
            for (float side : {-1.0f, 1.0f})
            {
                const std::vector<ImVec2> tri = {L(side * 103, 0), L(side * (103 + d.x * 420), d.y * 420), L(side * 470, 0),
                                                 L(side * (103 + d.x * 420), -d.y * 420)};
                std::vector<ImVec2> clipped = clipConvex(side > 0 ? tri : std::vector<ImVec2>(tri.rbegin(), tri.rend()), face);
                if (clipped.size() >= 3)
                    polyGradient(clipped, L(0, -290), L(0, 290), rgba(132, 134, 132), rgba(96, 98, 96));
            }
            for (float side : {-1.0f, 1.0f})
            {
                std::vector<ImVec2> half = {L(-30, side * 12), L(30, side * 12), L(30 + d.x * 420, side * (12 - d.y * 420)),
                                            L(-30 - d.x * 420, side * (12 - d.y * 420))};
                if (side < 0)
                    half = {L(-30 - d.x * 420, -(12 - d.y * 420)), L(30 + d.x * 420, -(12 - d.y * 420)), L(30, -12), L(-30, -12)};
                std::vector<ImVec2> clipped = clipConvex(half, face);
                if (clipped.size() >= 3)
                    polyGradient(clipped, L(0, -290), L(0, 290), rgba(150, 250, 55), rgba(112, 232, 22));
            }
            // Reflexos no verde.
            arc(c, 262 * k, -78, -56, rgba(220, 255, 190, 0.8f), 16 * k);
            arc(c, 262 * k, 58, 76, rgba(220, 255, 190, 0.6f), 14 * k);
            circle(c, 296 * k, kInk, 10 * k);
        }

        void metalDisc(ImVec2 c, float r, float strokeWidth)
        {
            discGradient(c, r, ImVec2(c.x, c.y - r * 0.2f), r * 1.2f,
                         {{0.0f, rgba(43, 51, 45)}, {0.8f, rgba(18, 23, 20)}, {1.0f, rgba(5, 8, 6)}});
            circle(c, r, rgba(58, 74, 60), strokeWidth);
        }
    }

    void dial(ImVec2 c, float s, const std::vector<DialPod> &pods, float rotation, bool labels, float pulse)
    {
        auto L = [&](float x, float y) { return ImVec2(c.x + x * s, c.y + y * s); };
        const float R = 330.0f, ring = 445.0f;
        glowCircle(c, (ring + 22) * s, green(0.35f), 3 * s, 10 * s);
        metalDisc(c, ring * s, 10 * s);
        circle(c, (ring - 14) * s, green(0.7f), 2.5f * s);
        for (int i = 0; i < 72; ++i)
        {
            const float a = i * 5.0f * kPi / 180.0f, l = i % 2 ? 10.0f : 20.0f;
            line(L(std::cos(a) * (ring - 20), std::sin(a) * (ring - 20)), L(std::cos(a) * (ring - 20 - l), std::sin(a) * (ring - 20 - l)),
                 green(i % 2 ? 0.25f : 0.55f), 2 * s);
        }
        // Trilha tracejada dos pods
        const int dashes = static_cast<int>(2 * kPi * R / 14.0f);
        for (int i = 0; i < dashes; ++i)
        {
            const float a0 = 2 * kPi * i / dashes, a1 = a0 + 4.0f / R;
            line(L(std::cos(a0) * R, std::sin(a0) * R), L(std::cos(a1) * R, std::sin(a1) * R), green(0.45f), 2 * s);
        }
        // Feixe para o selecionado
        poly({L(-40, 0), L(-70, -R + 40), L(70, -R + 40), L(40, 0)}, rgba(124, 255, 58, 0.12f));
        glowLine(L(0, -190), L(0, -R + 86), green(), 5 * s, 8 * s);

        const int n = static_cast<int>(pods.size());
        struct Placed
        {
            int index;
            ImVec2 at;
            float t;
        };
        std::vector<Placed> placed;
        for (int i = 0; i < n; ++i)
        {
            float d = std::fmod(static_cast<float>(i) - rotation, static_cast<float>(n));
            if (d < -n * 0.5f)
                d += n;
            if (d >= n * 0.5f)
                d -= n;
            const float a = (-90.0f + d * (360.0f / n)) * kPi / 180.0f;
            placed.push_back({i, L(std::cos(a) * R, std::sin(a) * R), std::clamp(1.0f - std::fabs(d), 0.0f, 1.0f)});
        }
        std::sort(placed.begin(), placed.end(), [](const Placed &a, const Placed &b) { return a.t < b.t; });
        for (const Placed &p : placed)
        {
            const float t = p.t;
            const float e = t * t * (3 - 2 * t);
            const float r = (60.0f + 22.0f * e) * s;
            // Pod apagado
            const float off = 1.0f - e;
            if (off > 0.01f)
            {
                circleFilled(p.at, 60 * s, rgba(10, 21, 8, off));
                circle(p.at, 60 * s, rgba(79, 209, 28, off), 4 * s);
                circle(p.at, 52 * s, green(0.35f * off), 1 * s);
            }
            if (e > 0.01f)
            {
                const float saved = g_alpha;
                g_alpha *= e;
                glowCircle(p.at, r + 2 * s, green(0.5f), 3 * s, 14 * s);
                circle(p.at, (96.0f / 82.0f) * r, green(0.5f), 3 * s);
                discGradient(p.at, r, ImVec2(p.at.x - r * 0.2f, p.at.y - r * 0.3f), r * 1.4f,
                             {{0.0f, rgba(217, 255, 176)}, {0.45f, green()}, {1.0f, rgba(29, 138, 6)}});
                glowCircle(p.at, (96.0f / 82.0f) * r, green(0.5f), 3 * s, 10 * s);
                circle(p.at, r, rgba(234, 255, 208), 5 * s);
                g_alpha = saved;
            }
            icon(pods[static_cast<size_t>(p.index)].icon, p.at, (1.05f + 0.5f * e) * s, lerpColor(green(), rgba(6, 35, 0), e));
            if (labels)
            {
                const char *label = pods[static_cast<size_t>(p.index)].label;
                if (off > 0.01f)
                {
                    const ImVec2 dim = measure(Font::Text800, 26 * s, label);
                    TextFx fx;
                    fx.stroke = rgba(0, 0, 0, off);
                    fx.strokeWidth = 2.5f * s;
                    textFx(Font::Text800, 26 * s, ImVec2(p.at.x - dim.x * 0.5f, p.at.y + 92 * s - dim.y * 0.75f),
                           rgba(191, 230, 174, off), label, fx);
                }
                if (e > 0.01f)
                {
                    const std::string upper = omni::upper(label);
                    const ImVec2 dim = measure(Font::Title, 34 * s, upper.c_str());
                    TextFx fx;
                    fx.stroke = rgba(15, 63, 4, e);
                    fx.strokeWidth = 1.2f * s;
                    fx.glow = green(0.8f * e);
                    fx.glowRadius = 6 * s;
                    textFx(Font::Title, 34 * s, ImVec2(p.at.x - dim.x * 0.5f, p.at.y + 124 * s - dim.y * 0.78f),
                           rgba(255, 255, 255, e), upper.c_str(), fx);
                }
            }
        }

        // Emblema do Omnitrix no centro
        const float p = 0.5f + 0.5f * std::sin(static_cast<float>(GetTime()) * 2.4f);
        circle(c, (206 + 6 * pulse) * s, green(0.25f + 0.15f * p + 0.3f * pulse), 3 * s);
        circle(c, (226 + 8 * pulse) * s, green(0.12f + 0.08f * p + 0.2f * pulse), 1.5f * s);
        emblem(c, 176.0f / 552.0f * s, 0.6f + 0.4f * p); // abas até ~190: não cobrem o nome do pod de cima
    }

    int dialHit(ImVec2 c, float s, int n, float rotation, ImVec2 mouse)
    {
        const float R = 330.0f;
        for (int i = 0; i < n; ++i)
        {
            float d = std::fmod(static_cast<float>(i) - rotation, static_cast<float>(n));
            if (d < -n * 0.5f)
                d += n;
            if (d >= n * 0.5f)
                d -= n;
            const float a = (-90.0f + d * (360.0f / n)) * kPi / 180.0f;
            const ImVec2 at(c.x + std::cos(a) * R * s, c.y + std::sin(a) * R * s);
            const float r = (std::fabs(d) < 0.5f ? 82.0f : 60.0f) * s;
            if ((mouse.x - at.x) * (mouse.x - at.x) + (mouse.y - at.y) * (mouse.y - at.y) <= r * r)
                return i;
        }
        return -1;
    }

    void bigOmnitrix(ImVec2 c, float s, float pulse)
    {
        auto L = [&](float x, float y) { return ImVec2(c.x + x * s, c.y + y * s); };
        const float p = 0.5f + 0.5f * std::sin(static_cast<float>(GetTime()) * 2.0f);
        circle(c, (300 + 4 * pulse) * s, green(0.18f + 0.1f * p), 3 * s);
        circle(c, (340 + 8 * pulse) * s, green(0.10f + 0.06f * p), 1.5f * s);
        emblem(c, 250.0f / 552.0f * s, 0.7f + 0.3f * p);
        (void)L;
    }

    float energy(ImVec2 pos, int filled, int total, ImVec2 cell, float gap, float alpha)
    {
        const float saved = g_alpha;
        g_alpha *= alpha;
        const float skew = std::tan(20.0f * kPi / 180.0f) * cell.y * 0.5f;
        for (int i = 0; i < total; ++i)
        {
            const float x = pos.x + i * (cell.x + gap);
            const float y = pos.y;
            auto quad = [&](float t0, float t1) {
                const float y0 = y + cell.y * t0, y1 = y + cell.y * t1;
                const float s0 = skew * (1 - 2 * t0), s1 = skew * (1 - 2 * t1);
                return std::vector<ImVec2>{ImVec2(x + s0, y0), ImVec2(x + cell.x + s0, y0), ImVec2(x + cell.x + s1, y1),
                                           ImVec2(x + s1, y1)};
            };
            const std::vector<ImVec2> outline = quad(0.0f, 1.0f);
            if (i < filled)
            {
                glowPolyline(outline, green(0.6f), 2.0f, true, 8.0f);
                polyGradient(quad(0.0f, 0.4f), ImVec2(x, y), ImVec2(x, y + cell.y * 0.4f), rgba(212, 255, 158), green());
                polyGradient(quad(0.4f, 1.0f), ImVec2(x, y + cell.y * 0.4f), ImVec2(x, y + cell.y), green(), rgba(47, 184, 10));
                polyline(outline, rgba(180, 255, 112), 2.0f, true);
            }
            else
            {
                poly(outline, rgba(11, 26, 6));
                polyline(outline, rgba(62, 122, 38), 2.0f, true);
            }
        }
        g_alpha = saved;
        return total * cell.x + (total - 1) * gap;
    }

    void pill(ImVec2 c, bool on, float alpha)
    {
        const float saved = g_alpha;
        g_alpha *= alpha;
        const char *label = on ? "LIGADO" : "DESLIGADO";
        const ImVec2 dim = measure(Font::Text700, 22.0f, label, 2.0f);
        const float w = std::max(150.0f, dim.x + 28.0f), h = 30.0f;
        const ImVec2 min(c.x - w * 0.5f, c.y - h * 0.5f), max(c.x + w * 0.5f, c.y + h * 0.5f);
        if (on)
        {
            for (int i = 3; i >= 1; --i)
                rect(ImVec2(min.x - i * 2.0f, min.y - i * 2.0f), ImVec2(max.x + i * 2.0f, max.y + i * 2.0f), green(0.08f * (4 - i)),
                     3.0f, h * 0.5f + i * 2.0f);
            rectFilled(min, max, green(), h * 0.5f);
            text(Font::Text700, 22.0f, ImVec2(c.x - dim.x * 0.5f, c.y - dim.y * 0.5f), rgba(6, 35, 0), label, 2.0f);
        }
        else
        {
            rect(min, max, rgba(74, 106, 64), 2.0f, h * 0.5f);
            text(Font::Text700, 22.0f, ImVec2(c.x - dim.x * 0.5f, c.y - dim.y * 0.5f), rgba(125, 155, 114), label, 2.0f);
        }
        g_alpha = saved;
    }

    void slantButton(ImVec2 min, ImVec2 max, float slant, const char *label, float textSize, bool bright, Prompt::Kind glyph)
    {
        const std::vector<ImVec2> shape = {ImVec2(min.x + slant, min.y), ImVec2(max.x, min.y), ImVec2(max.x - slant, max.y),
                                           ImVec2(min.x, max.y)};
        if (bright)
        {
            glowPolyline(shape, green(0.7f), 2.0f, true, 22.0f);
            const float mid = min.x + (max.x - min.x) * 0.4f;
            polyGradient(shape, ImVec2(min.x, min.y), ImVec2(mid, min.y), rgba(184, 255, 122), green());
            // Segunda metade: #7CFF3A -> #2fb80a
            const int start = g_dl->VtxBuffer.Size;
            (void)start;
            polyGradient({ImVec2(mid, min.y), ImVec2(max.x, min.y), ImVec2(max.x - slant, max.y), ImVec2(mid - slant * 0.6f, max.y)},
                         ImVec2(mid, min.y), ImVec2(max.x, min.y), green(), rgba(47, 184, 10));
        }
        else
        {
            polyGradient(shape, ImVec2(min.x, min.y), ImVec2(max.x, min.y), rgba(124, 255, 58, 0.18f), rgba(124, 255, 58, 0.04f));
        }
        const ImU32 textColor = bright ? rgba(6, 35, 0) : rgba(223, 255, 208);
        const ImVec2 dim = measure(Font::Title, textSize, label, 1.0f);
        float glyphWidth = 0.0f;
        const float h = max.y - min.y;
        if (glyph != Prompt::Key)
            glyphWidth = h * 0.62f + 14.0f;
        float x = (min.x + max.x) * 0.5f - (dim.x + glyphWidth) * 0.5f;
        if (glyph != Prompt::Key)
        {
            buttonGlyph(glyph, ImVec2(x + h * 0.31f, (min.y + max.y) * 0.5f), h * 0.62f);
            x += glyphWidth;
        }
        text(Font::Title, textSize, ImVec2(x, (min.y + max.y) * 0.5f - dim.y * 0.5f), textColor, label, 1.0f);
    }
}
