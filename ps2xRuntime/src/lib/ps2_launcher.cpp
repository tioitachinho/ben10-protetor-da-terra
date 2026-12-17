#include "ps2_launcher.h"

#include "ps2_iso_extract.h"
#include "ps2_omni_ui.h"
#include "ps2_runtime.h"
#include "ps2_settings_menu.h"
#include "ps2_win_dialogs.h"
#include "runtime/ps2_hd_pack.h"
#include "runtime/ps2_settings.h"

#include "imgui.h"
#include "raylib.h"
#include "rlImGui.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

namespace
{
    namespace settings = ps2x::settings;
    using omni::green;
    using omni::rgba;
    using OFont = omni::Font;

    constexpr const char *kExpectedElf = "SLES_549.52";

    enum Screen
    {
        Home,
        Files,
    };

    enum HomeItem
    {
        kLPlay,
        kLSettings,
        kLFiles,
        kLHdPack,
        kLRestart,
        kLQuit,
        kLHomeCount,
    };

    enum FilesItem
    {
        kLFindIso,
        kLDownloadHd,
        kLChangeSaves,
        kLFilesPlay,
        kLFilesCount,
    };

    std::string twoDigits(int value)
    {
        char text[8];
        std::snprintf(text, sizeof(text), "%02d", value);
        return text;
    }

    std::tm localTime(std::time_t t)
    {
        std::tm local{};
#ifdef _WIN32
        localtime_s(&local, &t);
#else
        localtime_r(&t, &local);
#endif
        return local;
    }

    // "hoje, 22:14", "ontem, 08:02" ou "12/12, 19:40".
    std::string friendlyTime(std::time_t t)
    {
        const std::tm when = localTime(t);
        const std::tm today = localTime(std::time(nullptr));
        const std::string clock = twoDigits(when.tm_hour) + ":" + twoDigits(when.tm_min);
        if (when.tm_year == today.tm_year && when.tm_yday == today.tm_yday)
            return omni::trf("hoje, {}", {clock});
        if (when.tm_year == today.tm_year && when.tm_yday == today.tm_yday - 1)
            return omni::trf("ontem, {}", {clock});
        return twoDigits(when.tm_mday) + "/" + twoDigits(when.tm_mon + 1) + ", " + clock;
    }

    std::string buildDate()
    {
        // __DATE__ = "Dec 15 2026"
        static const char *const kMonths[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun", "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        const std::string date = __DATE__;
        int month = 1;
        for (int i = 0; i < 12; ++i)
        {
            if (date.compare(0, 3, kMonths[i]) == 0)
                month = i + 1;
        }
        return twoDigits(std::atoi(date.c_str() + 4)) + "/" + twoDigits(month) + "/" + date.substr(7);
    }

    std::string labelOf(const char *section, const char *key)
    {
        for (const settings::Definition &d : settings::definitions())
        {
            if (std::strcmp(d.section, section) == 0 && std::strcmp(d.key, key) == 0)
            {
                const std::string value = settings::get(section, key);
                for (size_t i = 0; i < d.choices.size() && i < d.choiceLabels.size(); ++i)
                {
                    if (d.choices[i] == value)
                        return d.choiceLabels[i];
                }
                return value;
            }
        }
        return std::string();
    }

    struct Snapshot
    {
        bool game = false;
        size_t videos = 0, textures = 0;
        bool saveFound = false;
        std::time_t saveTime = 0;
        int backups = 0;
        std::filesystem::path memcard;
        double takenAt = -10.0;
    };

    // Estado das pastas (relido a cada 2 s: contar arquivos a cada quadro pesaria).
    Snapshot snapshot(const std::filesystem::path &elfPath, Snapshot &cache, bool force)
    {
        const double now = omni::now();
        if (!force && now - cache.takenAt < 2.0)
            return cache;
        Snapshot s;
        s.takenAt = now;
        s.game = PS2Launcher::gamePresent(elfPath);
        const std::filesystem::path elfDir = elfPath.parent_path();
        ps2x::hdpack::count(elfDir.parent_path(), s.videos, s.textures);
        std::filesystem::path card(settings::get("saves", "memcard_folder"));
        if (card.empty())
            card = "mc0";
        if (card.is_relative())
            card = elfDir / card;
        s.memcard = card.lexically_normal();
        std::error_code error;
        for (auto it = std::filesystem::recursive_directory_iterator(s.memcard, error);
             !error && it != std::filesystem::recursive_directory_iterator(); it.increment(error))
        {
            if (!it->is_regular_file(error))
                continue;
            s.saveFound = true;
            const auto stamp = it->last_write_time(error);
            if (error)
                continue;
            const auto system = std::chrono::time_point_cast<std::chrono::system_clock::duration>(
                stamp - std::filesystem::file_time_type::clock::now() + std::chrono::system_clock::now());
            s.saveTime = std::max(s.saveTime, std::chrono::system_clock::to_time_t(system));
        }
        error.clear();
        for (const auto &entry : std::filesystem::directory_iterator(elfDir / "saves_backup", error))
            s.backups += entry.is_directory() ? 1 : 0;
        cache = s;
        return s;
    }

    // Janela/tela cheia, como o jogo faz (ps2_runtime.cpp, PresentationSettings::apply).
    void applyWindowMode(std::string &current)
    {
        const std::string wanted = settings::get("video", "window");
        if (wanted == current)
            return;
        static int restoreWidth = 0, restoreHeight = 0;
        if (current == "fullscreen")
            ToggleFullscreen();
        else if (current == "borderless")
            ToggleBorderlessWindowed();
        if (current != "windowed" && restoreWidth > 0)
            SetWindowSize(restoreWidth, restoreHeight);
        if (wanted != "windowed")
        {
            restoreWidth = GetScreenWidth();
            restoreHeight = GetScreenHeight();
        }
        if (wanted == "fullscreen")
        {
            const int monitor = GetCurrentMonitor();
            SetWindowSize(GetMonitorWidth(monitor), GetMonitorHeight(monitor));
            ToggleFullscreen();
        }
        else if (wanted == "borderless")
            ToggleBorderlessWindowed();
        current = wanted;
    }

    // Ícone de estado do painel STATUS: 1 ok, 2 aviso, 0 erro.
    void statusRow(float x, float &y, float width, int state, const std::string &title, const std::string &detail)
    {
        const ImVec2 c(x + 20.0f, y + 14.0f + 20.0f);
        if (state == 1)
        {
            omni::glowCircle(c, 20.0f, green(0.5f), 2.0f, 10.0f);
            omni::circleFilled(c, 20.0f, green());
            omni::checkMark(c, 18.0f, rgba(6, 35, 0), 3.0f);
        }
        else
        {
            const ImU32 color = state == 2 ? rgba(255, 210, 58) : rgba(255, 90, 74);
            omni::circle(c, 18.5f, color, 3.0f);
            const char *mark = state == 2 ? "!" : "x";
            const ImVec2 d = omni::measure(OFont::Text800, 24.0f, mark);
            omni::text(OFont::Text800, 24.0f, ImVec2(c.x - d.x * 0.5f, c.y - d.y * 0.5f), color, mark);
        }
        const float tx = x + 58.0f, tw = width - 58.0f;
        float ty = y + 14.0f;
        for (const std::string &l : omni::wrap(OFont::Text800, 26.0f, title, tw))
        {
            omni::text(OFont::Text800, 26.0f, ImVec2(tx, ty), IM_COL32_WHITE, l.c_str());
            ty += 32.0f;
        }
        ty += 2.0f;
        for (const std::string &l : omni::wrap(OFont::Text500, 21.0f, detail, tw))
        {
            omni::text(OFont::Text500, 21.0f, ImVec2(tx, ty), rgba(169, 214, 154), l.c_str());
            ty += 26.0f;
        }
        y = std::max(ty, y + 68.0f) + 14.0f;
        omni::rectFilled(ImVec2(x, y - 1.0f), ImVec2(x + width, y), rgba(124, 255, 58, 0.18f));
    }

    // Botão do menu da tela inicial (paralelogramo).
    void homeButton(ImVec2 pos, float width, float height, float lit, const char *label, const std::string &sub, bool enabled)
    {
        const float slant = 24.0f;
        const ImVec2 min = pos, max(pos.x + width, pos.y + height);
        const std::vector<ImVec2> shape = {ImVec2(min.x + slant, min.y), ImVec2(max.x, min.y), ImVec2(max.x - slant, max.y),
                                           ImVec2(min.x, max.y)};
        const float alpha = enabled ? 1.0f : 0.4f;
        if (lit > 0.01f)
        {
            omni::glowPolyline(shape, green(0.6f * lit * alpha), 2.0f, true, 26.0f);
            const float mid = min.x + width * 0.4f;
            omni::polyGradient({ImVec2(min.x + slant, min.y), ImVec2(mid, min.y), ImVec2(mid - slant, max.y), ImVec2(min.x, max.y)},
                               ImVec2(min.x, min.y), ImVec2(mid, min.y), rgba(184, 255, 122, lit * alpha), green(lit * alpha));
            omni::polyGradient({ImVec2(mid, min.y), ImVec2(max.x, min.y), ImVec2(max.x - slant, max.y), ImVec2(mid - slant, max.y)},
                               ImVec2(mid, min.y), ImVec2(max.x, min.y), green(lit * alpha), rgba(47, 184, 10, lit * alpha));
        }
        if (lit < 0.99f)
        {
            const float a = (1.0f - lit) * alpha;
            omni::polyGradient(shape, ImVec2(min.x, min.y), ImVec2(max.x, min.y), rgba(124, 255, 58, 0.18f * a),
                               rgba(124, 255, 58, 0.04f * a));
            omni::poly({ImVec2(min.x + slant, min.y), ImVec2(min.x + slant + 5.0f, min.y), ImVec2(min.x + 5.0f, max.y), ImVec2(min.x, max.y)},
                       green(a));
        }
        const bool big = lit > 0.5f;
        float size = big ? 50.0f : 32.0f;
        const ImU32 color = big ? rgba(6, 35, 0, alpha) : rgba(223, 255, 208, alpha);
        {
            // Texto longo ("Arquivos do jogo") em destaque não pode passar da borda inclinada.
            const float subWidth = sub.empty() ? 0.0f : omni::measure(OFont::Text700, 21.0f, sub.c_str()).x + 16.0f;
            const float room = width - 34.0f - slant - 12.0f - subWidth;
            const float textWidth = omni::measure(OFont::Title, size, label, 2.0f).x;
            if (textWidth > room && textWidth > 0.0f)
                size = std::max(24.0f, size * room / textWidth);
        }
        const ImVec2 dim = omni::measure(OFont::Title, size, label, 2.0f);
        omni::text(OFont::Title, size, ImVec2(min.x + 34.0f, (min.y + max.y) * 0.5f - dim.y * 0.5f), color, label, 2.0f);
        if (!sub.empty())
        {
            const ImVec2 sd = omni::measure(OFont::Text700, 21.0f, sub.c_str());
            omni::text(OFont::Text700, 21.0f, ImVec2(max.x - 34.0f - sd.x, (min.y + max.y) * 0.5f - sd.y * 0.5f),
                       omni::withAlpha(color, 0.8f * alpha), sub.c_str());
        }
    }

    // Campo de caminho (fonte de máquina de escrever) com o texto cortado à esquerda se não couber.
    void pathField(ImVec2 min, ImVec2 max, const std::string &value)
    {
        omni::rectFilled(min, max, rgba(6, 18, 4));
        omni::rect(min, max, rgba(62, 122, 38), 2.0f);
        std::string shown = value;
        const float room = max.x - min.x - 32.0f;
        while (shown.size() > 4 && omni::measure(OFont::Mono, 22.0f, shown.c_str()).x > room)
            shown = "…" + shown.substr(4);
        const ImVec2 d = omni::measure(OFont::Mono, 22.0f, shown.c_str());
        omni::text(OFont::Mono, 22.0f, ImVec2(min.x + 16.0f, (min.y + max.y) * 0.5f - d.y * 0.5f), rgba(223, 255, 208), shown.c_str());
    }

    void stepCircle(ImVec2 c, int number, int state) // state: 1 ok, 2 rodando, 0 esperando, 3 erro
    {
        if (state == 1)
        {
            omni::glowCircle(c, 32.0f, green(0.6f), 2.0f, 14.0f);
            omni::circleFilled(c, 32.0f, green());
            omni::checkMark(c, 26.0f, rgba(6, 35, 0), 4.0f);
            return;
        }
        const ImU32 color = state == 2 ? green() : state == 3 ? rgba(255, 90, 74) : rgba(62, 106, 44);
        if (state == 2)
            omni::glowCircle(c, 30.0f, color, 4.0f, 14.0f);
        else
            omni::circle(c, 30.5f, color, 3.0f);
        const std::string n = std::to_string(number);
        const ImVec2 d = omni::measure(OFont::Title, 30.0f, n.c_str());
        omni::text(OFont::Title, 30.0f, ImVec2(c.x - d.x * 0.5f, c.y - d.y * 0.5f), state == 0 ? rgba(95, 138, 80) : color, n.c_str());
    }

    // Botão pequeno verde (PROCURAR, BAIXAR, TROCAR); focused acende um contorno.
    void smallButton(ImVec2 min, ImVec2 max, const char *label, bool focused, bool enabled)
    {
        const float slant = 12.0f;
        const std::vector<ImVec2> shape = {ImVec2(min.x + slant, min.y), ImVec2(max.x, min.y), ImVec2(max.x - slant, max.y),
                                           ImVec2(min.x, max.y)};
        if (focused)
            omni::glowPolyline(shape, rgba(234, 255, 208), 3.0f, true, 14.0f);
        omni::poly(shape, enabled ? green() : rgba(62, 106, 44));
        const ImVec2 d = omni::measure(OFont::Title, 22.0f, label, 1.0f);
        omni::text(OFont::Title, 22.0f, ImVec2((min.x + max.x) * 0.5f - d.x * 0.5f, (min.y + max.y) * 0.5f - d.y * 0.5f),
                   rgba(6, 35, 0), label, 1.0f);
    }
}

bool PS2Launcher::gamePresent(const std::filesystem::path &elfPath)
{
    std::error_code error;
    return std::filesystem::is_regular_file(elfPath, error) &&
           std::filesystem::is_regular_file(elfPath.parent_path() / "GAME.WAD", error);
}

bool PS2Launcher::wanted(const std::filesystem::path &elfPath)
{
    if (const char *value = std::getenv("PS2X_LAUNCHER"); value && *value)
        return value[0] != '0';
    if (const char *script = std::getenv("PS2X_PAD_SCRIPT"); script && *script)
        return false;
    return true; // sempre: a tela inicial é o caminho para o jogo
}

PS2Launcher::Result PS2Launcher::run(const std::filesystem::path &elfPathIn, const char *title, PS2SettingsMenu &menu)
{
    std::error_code error;
    const std::filesystem::path elfPath = std::filesystem::absolute(elfPathIn, error).lexically_normal();
    const std::filesystem::path elfDir = elfPath.parent_path();
    const std::filesystem::path root = elfDir.parent_path();
    {
        // O menu de configurações lê as pastas daqui antes de o jogo carregar o ELF.
        PS2Runtime::IoPaths paths = PS2Runtime::getIoPaths();
        paths.elfPath = elfPath;
        paths.elfDirectory = elfDir;
        PS2Runtime::setIoPaths(paths);
    }

    PS2Runtime::openHostWindow(title);
    SetTargetFPS(60);
    SetExitKey(KEY_NULL);
    rlImGuiSetup(true);
    omni::setRoot(root);
    menu.initialize();
    std::string windowMode = "windowed";
    applyWindowMode(windowMode);

    Screen screen = gamePresent(elfPath) ? Home : Files;
    int homeSel = kLPlay, filesSel = gamePresent(elfPath) ? kLFilesPlay : kLFindIso;
    float lit[kLHomeCount] = {1.0f};
    std::string isoMessage;
    bool isoError = false;
    bool extractionSeen = false;
    Snapshot cache;
    double lastTime = omni::now();
    std::cerr << "[inicio] tela inicial" << (screen == Files ? " (arquivos do jogo: jogo nao encontrado)" : "") << std::endl;
    if (const char *iso = std::getenv("PS2X_ISO_TESTE"); iso && *iso)
        std::cerr << "[inicio] PS2X_ISO_TESTE=" << iso << std::endl;

    Result result = Result::Quit;
    bool decided = false;
    while (!decided)
    {
        if (WindowShouldClose())
            break;
        omni::poll();
        const omni::Nav &nav = omni::nav();
        const double now = omni::now();
        const float dt = static_cast<float>(std::clamp(now - lastTime, 0.0, 0.1));
        lastTime = now;
        applyWindowMode(windowMode);

        // Diálogos (ISO e pasta dos saves)
        {
            ps2x::dialogs::Kind kind;
            std::filesystem::path chosen;
            bool have = ps2x::dialogs::result(kind, chosen);
            if (have && !chosen.empty() && kind == ps2x::dialogs::Kind::IsoFile)
            {
                const ps2x::iso::Check check = ps2x::iso::inspect(chosen, kExpectedElf);
                isoMessage = check.message;
                isoError = !check.ok;
                std::cerr << "[inicio] ISO " << chosen.string() << ": " << check.message << std::endl;
                if (check.ok)
                {
                    settings::set("launcher", "iso_path", chosen.string());
                    settings::save();
                    const char *other = std::getenv("PS2X_EXTRAIR_PARA"); // testes: outra pasta
                    ps2x::iso::startExtract(chosen, other && *other ? std::filesystem::path(other) : elfDir);
                    extractionSeen = true;
                    omni::play(omni::Sound::Confirm);
                }
                else
                    omni::play(omni::Sound::Error);
            }
            else if (have && !chosen.empty() && kind == ps2x::dialogs::Kind::Folder)
            {
                std::filesystem::path relative = std::filesystem::relative(chosen, elfDir, error);
                settings::set("saves", "memcard_folder",
                              (!error && !relative.empty() && relative.string().rfind("..", 0) != 0) ? relative.string() : chosen.string());
                settings::save();
                omni::play(omni::Sound::Toggle);
            }
        }
        const ps2x::iso::Progress extraction = ps2x::iso::progress();
        const bool extracting = extraction.state == ps2x::iso::State::Running;
        const Snapshot snap = snapshot(elfPath, cache, extracting || ps2x::hdpack::status().state == ps2x::hdpack::State::Done);
        const bool dialogOpen = ps2x::dialogs::busy();
        {
            // Extração terminou com o jogo no lugar: foco em JOGAR (senão Enter extrairia de novo).
            static bool wasExtracting = false;
            if (wasExtracting && !extracting && extraction.state == ps2x::iso::State::Done && gamePresent(elfPath))
                filesSel = kLFilesPlay;
            wasExtracting = extracting;
        }

        auto startIsoPick = [&]() {
            if (const char *iso = std::getenv("PS2X_ISO_TESTE"); iso && *iso)
            {
                // Teste: escolhe esta ISO sem abrir o diálogo.
                ps2x::iso::Check check = ps2x::iso::inspect(iso, kExpectedElf);
                isoMessage = check.message;
                isoError = !check.ok;
                std::cerr << "[inicio] ISO (teste) " << iso << ": " << check.message << std::endl;
                if (check.ok)
                {
                    const char *other = std::getenv("PS2X_EXTRAIR_PARA");
                    ps2x::iso::startExtract(iso, other && *other ? std::filesystem::path(other) : elfDir);
                    extractionSeen = true;
                }
                omni::play(check.ok ? omni::Sound::Confirm : omni::Sound::Error);
                return;
            }
            std::filesystem::path initial(settings::get("launcher", "iso_path"));
            if (initial.empty())
                initial = root.parent_path();
            if (ps2x::dialogs::start(ps2x::dialogs::Kind::IsoFile, GetWindowHandle(), omni::trw("Escolha a ISO do Ben 10: Protector of Earth").c_str(),
                                     initial))
                omni::play(omni::Sound::Confirm);
        };
        auto play = [&]() {
            if (!snap.game || extracting)
            {
                omni::play(omni::Sound::Error);
                screen = Files;
                filesSel = kLFindIso;
                return;
            }
            omni::play(omni::Sound::Confirm);
            result = Result::Play;
            decided = true;
        };

        BeginDrawing();
        ClearBackground(BLACK);
        rlImGuiBegin();
        if (menu.isVisible())
            menu.drawFrame();
        else if (screen == Home)
        {
            // ------------------------------------------------ entrada
            const float buttonX = 860.0f, buttonWidth = 500.0f;
            float y = 330.0f;
            float heights[kLHomeCount];
            float tops[kLHomeCount];
            for (int i = 0; i < kLHomeCount; ++i)
            {
                lit[i] += ((i == homeSel ? 1.0f : 0.0f) - lit[i]) * std::min(1.0f, dt * 14.0f);
                heights[i] = 70.0f + 26.0f * lit[i];
                tops[i] = y;
                y += heights[i] + 16.0f;
            }
            int hovered = -1;
            for (int i = 0; i < kLHomeCount; ++i)
            {
                if (omni::inside(nav.mouse, ImVec2(buttonX, tops[i]), ImVec2(buttonX + buttonWidth, tops[i] + heights[i])))
                    hovered = i;
            }
            if (!dialogOpen)
            {
                if (nav.mouseMoved && hovered >= 0 && hovered != homeSel)
                {
                    homeSel = hovered;
                    omni::play(omni::Sound::Move);
                }
                if (nav.up || nav.down)
                {
                    homeSel = (homeSel + (nav.up ? kLHomeCount - 1 : 1)) % kLHomeCount;
                    omni::play(omni::Sound::Move);
                }
                const bool activate = nav.confirm || (nav.click && hovered >= 0 && (homeSel = hovered, true));
                if (activate)
                {
                    switch (homeSel)
                    {
                    case kLPlay:
                        play();
                        break;
                    case kLSettings:
                        menu.open(true, -1);
                        omni::play(omni::Sound::Confirm);
                        break;
                    case kLFiles:
                        screen = Files;
                        filesSel = snap.game ? kLFilesPlay : kLFindIso;
                        omni::play(omni::Sound::Confirm);
                        break;
                    case kLHdPack:
                        menu.open(true, PS2SettingsMenu::HdPack);
                        omni::play(omni::Sound::Confirm);
                        break;
                    case kLRestart:
                        // Abre o launcher de novo (as opções de reinício passam a valer) e fecha este.
                        settings::save();
                        if (ps2x::dialogs::relaunch())
                        {
                            omni::play(omni::Sound::Confirm);
                            decided = true;
                        }
                        else
                            omni::play(omni::Sound::Error);
                        break;
                    case kLQuit:
                        omni::play(omni::Sound::Back);
                        decided = true;
                        break;
                    }
                }
                else if (nav.back && IsKeyPressed(KEY_ESCAPE))
                {
                    omni::play(omni::Sound::Back);
                    decided = true;
                }
            }

            // ------------------------------------------------ desenho
            omni::beginFrame(430.0f);
            omni::chrome("BEN 10", "PROTETOR DA TERRA",
                         {{omni::Prompt::UpDown, "Escolher", ""}, {omni::Prompt::Cross, "Confirmar", ""}, {omni::Prompt::Key, "Sair", "ESC"}});
            omni::bigOmnitrix(ImVec2(430.0f, 520.0f), 1.25f, 0.0f);
            {
                const char *caption = "RECOMPILADO PARA PC";
                const ImVec2 d = omni::measure(OFont::Title, 30.0f, caption, 4.0f);
                omni::TextFx fx;
                fx.glow = green(0.9f);
                fx.glowRadius = 10.0f;
                omni::textFx(OFont::Title, 30.0f, ImVec2(430.0f - d.x * 0.5f, 882.0f), IM_COL32_WHITE, caption, fx, 4.0f);
                const std::string version = omni::trf("compilado em {}  •  PAL SLES-549.52", {buildDate()});
                const ImVec2 v = omni::measure(OFont::Text500, 20.0f, version.c_str(), 2.0f);
                omni::text(OFont::Text500, 20.0f, ImVec2(430.0f - v.x * 0.5f, 924.0f), rgba(127, 174, 106), version.c_str(), 2.0f);
            }
            const char *labels[kLHomeCount] = {"JOGAR", "Configurações", "Arquivos do jogo", "Pacote HD", "Reiniciar", "Sair"};
            for (int i = 0; i < kLHomeCount; ++i)
            {
                const bool enabled = i != kLPlay || (snap.game && !extracting);
                homeButton(ImVec2(buttonX, tops[i]), buttonWidth, heights[i], lit[i], labels[i], std::string(), enabled);
            }
            // STATUS
            {
                const ImVec2 pos(1420.0f, 200.0f);
                omni::panel(pos, ImVec2(450.0f, 700.0f));
                const float x = pos.x + 46.0f, width = 450.0f - 92.0f;
                float sy = pos.y + 34.0f;
                omni::TextFx fx;
                fx.glow = green(0.8f);
                fx.glowRadius = 8.0f;
                omni::textFx(OFont::Title, 30.0f, ImVec2(x, sy), IM_COL32_WHITE, "STATUS", fx);
                sy += 48.0f;
                omni::rectFilled(ImVec2(x, sy), ImVec2(x + width, sy + 3.0f), rgba(124, 255, 58, 0.55f));
                sy += 7.0f;
                if (extracting)
                {
                    const int percent = extraction.total ? static_cast<int>(extraction.done * 100 / extraction.total) : 0;
                    statusRow(x, sy, width, 2, omni::trf("Extraindo o jogo... {}%", {std::to_string(percent)}), extraction.current);
                }
                else if (snap.game)
                    statusRow(x, sy, width, 1, "Jogo encontrado", "Ben 10: Protector of Earth (Europa)");
                else
                    statusRow(x, sy, width, 0, "Jogo não encontrado", "Abra Arquivos do jogo e escolha a ISO.");
                if (snap.videos || snap.textures)
                    statusRow(x, sy, width, 1, "Pacote HD instalado",
                              omni::trf("{} vídeos e {} texturas", {std::to_string(snap.videos), std::to_string(snap.textures)}));
                else
                    statusRow(x, sy, width, 2, "Pacote HD não instalado", "Opcional: Pacote HD, aqui ao lado.");
                const std::string folder = snap.memcard.filename().string();
                statusRow(x, sy, width, snap.saveFound ? 1 : 2, "Memory card 1",
                          snap.saveFound ? (snap.saveTime ? omni::trf("último save {} • ", {friendlyTime(snap.saveTime)}) : std::string()) +
                                               omni::trf(snap.backups == 1 ? "{} cópia de segurança" : "{} cópias de segurança",
                                                         {std::to_string(snap.backups)})
                                         : omni::trf("pasta {} vazia: o jogo cria o save na primeira vez", {folder}));
                const std::vector<std::string> pending = settings::restartPendingLabels();
                if (!pending.empty())
                {
                    std::string names;
                    for (size_t i = 0; i < pending.size() && i < 3; ++i)
                        names += (i ? ", " : "") + omni::tr(pending[i]);
                    if (pending.size() > 3)
                        names += "...";
                    statusRow(x, sy, width, 2, "Reinício pendente",
                              omni::trf(pending.size() == 1 ? "{} mudou: vale ao apertar JOGAR" : "{} mudaram: vale ao apertar JOGAR", {names}));
                }
                sy += 4.0f;
                omni::text(OFont::Title, 22.0f, ImVec2(x, sy), green(), "VÍDEO");
                sy += 34.0f;
                const std::string line1 = omni::tr(labelOf("video", "renderer")) + " • " + omni::tr(labelOf("video", "internal_resolution")) + " • " +
                                          omni::tr(labelOf("video", "aspect"));
                const std::string line2 = omni::tr(labelOf("video", "window")) + " • VSync " +
                                          omni::tr(settings::getBool("video", "vsync") ? "ligado" : "desligado");
                for (const std::string &line : {line1, line2})
                {
                    for (const std::string &l : omni::wrap(OFont::Text500, 21.0f, line, width))
                    {
                        omni::text(OFont::Text500, 21.0f, ImVec2(x, sy), rgba(169, 214, 154), l.c_str());
                        sy += 31.0f;
                    }
                }
            }
            omni::endFrame();
        }
        else
        {
            // ------------------------------------------------ Arquivos do jogo: entrada
            const ps2x::hdpack::Status hd = ps2x::hdpack::status();
            const bool hdBusy = hd.state == ps2x::hdpack::State::Downloading || hd.state == ps2x::hdpack::State::Extracting;
            const ImVec2 findMin(1426, 277), findMax(1614, 323);
            const ImVec2 hdMin(1426, 452), hdMax(1614, 498);
            const ImVec2 savesMin(1464, 625), savesMax(1614, 671);
            const ImVec2 playMin(1282, 797), playMax(1614, 875);
            const ImVec2 *rects[kLFilesCount][2] = {{&findMin, &findMax}, {&hdMin, &hdMax}, {&savesMin, &savesMax}, {&playMin, &playMax}};
            int hovered = -1;
            for (int i = 0; i < kLFilesCount; ++i)
            {
                if (omni::inside(nav.mouse, *rects[i][0], *rects[i][1]))
                    hovered = i;
            }
            if (!dialogOpen)
            {
                if (nav.mouseMoved && hovered >= 0 && hovered != filesSel)
                {
                    filesSel = hovered;
                    omni::play(omni::Sound::Move);
                }
                if (nav.up || nav.down || nav.left || nav.right)
                {
                    filesSel = (filesSel + ((nav.up || nav.left) ? kLFilesCount - 1 : 1)) % kLFilesCount;
                    omni::play(omni::Sound::Move);
                }
                else if (nav.confirm || (nav.click && hovered >= 0 && (filesSel = hovered, true)))
                {
                    switch (filesSel)
                    {
                    case kLFindIso:
                        if (extracting)
                            omni::play(omni::Sound::Error);
                        else
                            startIsoPick();
                        break;
                    case kLDownloadHd:
                        if (hdBusy)
                            omni::play(omni::Sound::Error);
                        else
                        {
                            ps2x::hdpack::start(root);
                            omni::play(omni::Sound::Confirm);
                        }
                        break;
                    case kLChangeSaves:
                        if (ps2x::dialogs::start(ps2x::dialogs::Kind::Folder, GetWindowHandle(), omni::trw("Pasta do memory card 1").c_str(), snap.memcard))
                            omni::play(omni::Sound::Confirm);
                        break;
                    case kLFilesPlay:
                        play();
                        break;
                    }
                }
                else if (nav.back || nav.rightClick)
                {
                    screen = Home;
                    omni::play(omni::Sound::Back);
                }
            }

            // ------------------------------------------------ desenho
            const char *action = filesSel == kLFindIso ? "Procurar" : filesSel == kLDownloadHd ? "Baixar"
                                                                 : filesSel == kLChangeSaves  ? "Trocar"
                                                                                              : "Jogar";
            omni::beginFrame(960.0f);
            omni::chrome("ARQUIVOS DO JOGO", nullptr,
                         {{omni::Prompt::UpDown, "Escolher", ""}, {omni::Prompt::Cross, action, ""}, {omni::Prompt::Circle, "Voltar", ""}});
            const ImVec2 pos(260.0f, 170.0f);
            omni::panel(pos, ImVec2(1400.0f, 740.0f));
            const float left = 306.0f, content = 396.0f, right = 1614.0f;
            auto separator = [&](float y) { omni::rectFilled(ImVec2(left, y), ImVec2(right, y + 1.0f), rgba(124, 255, 58, 0.2f)); };
            auto stepTitle = [&](float y, const char *t, bool dim) {
                omni::text(OFont::Title, 30.0f, ImVec2(content, y), dim ? rgba(127, 174, 106) : IM_COL32_WHITE, t);
            };

            // Passo 1: ISO
            {
                int state = snap.game ? 1 : 0;
                if (extracting)
                    state = 2;
                else if (isoError || extraction.state == ps2x::iso::State::Failed)
                    state = 3;
                stepCircle(ImVec2(left + 32.0f, 258.0f), 1, state);
                stepTitle(226.0f, "Imagem do jogo (ISO)", false);
                std::string field = settings::get("launcher", "iso_path");
                if (field.empty())
                    field = snap.game ? omni::trf("{}\\  (arquivos do jogo já extraídos)", {elfDir.filename().string()}) : "Nenhuma ISO escolhida";
                pathField(ImVec2(content, 277.0f), ImVec2(1410.0f, 323.0f), field);
                smallButton(findMin, findMax, "PROCURAR", filesSel == kLFindIso, !extracting);
                std::string message;
                ImU32 color = green();
                if (extracting)
                {
                    const int percent = extraction.total ? static_cast<int>(extraction.done * 100 / extraction.total) : 0;
                    message = omni::trf("Extraindo {}... {}%", {extraction.current, std::to_string(percent)});
                    const float bw = omni::energy(ImVec2(content + 520.0f, 340.0f), percent * 16 / 100, 16, ImVec2(20.0f, 20.0f), 5.0f);
                    (void)bw;
                }
                else if (extraction.state == ps2x::iso::State::Failed)
                {
                    message = "✕ " + omni::tr(extraction.message);
                    color = rgba(255, 110, 90);
                }
                else if (isoError)
                {
                    message = "✕ " + omni::tr(isoMessage);
                    color = rgba(255, 110, 90);
                }
                else if (extractionSeen && extraction.state == ps2x::iso::State::Done)
                    message = "✓ " + omni::tr(isoMessage) + " " + omni::tr(extraction.message);
                else if (snap.game)
                    message = omni::trf("✓ Arquivos do jogo encontrados na pasta {}.", {elfDir.filename().string()});
                else
                    message = "Escolha a ISO do Ben 10: Protector of Earth (Europa, SLES-549.52). Ela só é lida, nunca alterada.";
                float my = 338.0f;
                for (const std::string &l : omni::wrap(OFont::Text700, 21.0f, message, extracting ? 500.0f : right - content))
                {
                    omni::text(OFont::Text700, 21.0f, ImVec2(content, my), color, l.c_str());
                    my += 26.0f;
                }
                separator(383.0f);
            }
            // Passo 2: pacote HD
            {
                const int state = hdBusy ? 2 : (snap.videos || snap.textures) ? 1 : hd.state == ps2x::hdpack::State::Failed ? 3 : 0;
                stepCircle(ImVec2(left + 32.0f, 438.0f), 2, state);
                stepTitle(406.0f, "Pacote HD (opcional)", state == 0);
                std::string desc;
                if (hd.state == ps2x::hdpack::State::Downloading)
                {
                    const int percent = hd.total ? static_cast<int>(hd.bytes * 100 / hd.total) : -1;
                    const int filled = percent >= 0 ? percent * 24 / 100 : static_cast<int>(std::fmod(now * 8.0, 25.0));
                    const float bw = omni::energy(ImVec2(content, 460.0f), filled, 24, ImVec2(30.0f, 30.0f), 6.0f);
                    const std::string p = percent >= 0 ? std::to_string(percent) + "%"
                                                       : std::to_string(hd.bytes / (1024 * 1024)) + " MB";
                    omni::text(OFont::Title, 30.0f, ImVec2(content + bw + 20.0f, 458.0f), IM_COL32_WHITE, p.c_str());
                    desc = "Baixando do GitHub do projeto... vídeos e texturas ampliados em 4x. Dá para jogar enquanto baixa.";
                }
                else if (hd.state == ps2x::hdpack::State::Extracting)
                    desc = "Extraindo o pacote na pasta mods...";
                else if (hd.state == ps2x::hdpack::State::Failed)
                    desc = hd.message;
                else if (snap.videos || snap.textures)
                    desc = omni::trf("{} vídeos e {} texturas instalados na pasta mods. BAIXAR busca a versão mais nova.",
                                     {std::to_string(snap.videos), std::to_string(snap.textures)});
                else
                    desc = "Vídeos e texturas ampliados em 4x, baixados do GitHub do projeto. Dá para jogar enquanto baixa.";
                const float descY = hd.state == ps2x::hdpack::State::Downloading ? 504.0f : 462.0f;
                float dy = descY;
                for (const std::string &l : omni::wrap(OFont::Text500, 21.0f, desc, (hd.state == ps2x::hdpack::State::Downloading ? right : 1400.0f) - content))
                {
                    omni::text(OFont::Text500, 21.0f, ImVec2(content, dy), hd.state == ps2x::hdpack::State::Failed ? rgba(255, 140, 120) : rgba(169, 214, 154),
                               l.c_str());
                    dy += 26.0f;
                }
                smallButton(hdMin, hdMax, (snap.videos || snap.textures) ? "ATUALIZAR" : "BAIXAR", filesSel == kLDownloadHd, !hdBusy);
                separator(551.0f);
            }
            // Passo 3: saves
            {
                stepCircle(ImVec2(left + 32.0f, 606.0f), 3, snap.saveFound ? 1 : 0);
                stepTitle(574.0f, "Saves", !snap.saveFound);
                const std::string card = snap.memcard.filename().string();
                const std::string sibling = (snap.memcard.parent_path() / "mc1").filename().string();
                std::string field = card + "  (memory card 1)  •  " + sibling + "  (memory card 2)";
                const std::string configured = settings::get("saves", "memcard_folder");
                if (std::filesystem::path(configured).is_absolute())
                    field = configured + "  (memory card 1)";
                pathField(ImVec2(content, 625.0f), ImVec2(1448.0f, 671.0f), field);
                smallButton(savesMin, savesMax, "TROCAR", filesSel == kLChangeSaves, true);
                const int keep = settings::getNumber("saves", "backups");
                const std::string desc = keep > 0 ? omni::trf("{} cópias de segurança automáticas (saves_backup, {} guardadas agora). "
                                                              "Mudar a pasta vale ao apertar JOGAR.",
                                                              {std::to_string(keep), std::to_string(snap.backups)})
                                                  : "Cópias de segurança automáticas desligadas (Configurações > Avançado).";
                omni::text(OFont::Text500, 21.0f, ImVec2(content, 686.0f), rgba(169, 214, 154), desc.c_str());
                separator(729.0f);
            }
            // JOGAR
            {
                const bool ready = snap.game && !extracting;
                const std::vector<ImVec2> shape = {ImVec2(playMin.x + 22, playMin.y), ImVec2(playMax.x, playMin.y),
                                                   ImVec2(playMax.x - 22, playMax.y), ImVec2(playMin.x, playMax.y)};
                if (filesSel == kLFilesPlay)
                    omni::glowPolyline(shape, rgba(234, 255, 208), 3.0f, true, 20.0f);
                if (ready)
                {
                    omni::glowPolyline(shape, green(0.6f), 2.0f, true, 22.0f);
                    omni::polyGradient(shape, playMin, ImVec2(playMax.x, playMin.y), rgba(184, 255, 122), rgba(47, 184, 10));
                }
                else
                    omni::poly(shape, rgba(40, 70, 30));
                const char *label = "JOGAR";
                const ImVec2 d = omni::measure(OFont::Title, 40.0f, label, 1.0f);
                const float cx = (playMin.x + playMax.x) * 0.5f - 20.0f;
                omni::text(OFont::Title, 40.0f, ImVec2(cx - d.x * 0.5f, (playMin.y + playMax.y) * 0.5f - d.y * 0.5f),
                           ready ? rgba(6, 35, 0) : rgba(95, 138, 80), label, 1.0f);
                omni::arrow(ImVec2(cx + d.x * 0.5f + 28.0f, (playMin.y + playMax.y) * 0.5f), 30.0f, true,
                            ready ? rgba(6, 35, 0) : rgba(95, 138, 80));
                omni::text(OFont::Text500, 21.0f, ImVec2(left, 840.0f), rgba(127, 174, 106), "Primeira vez? Só o passo 1 é obrigatório.");
            }
            omni::endFrame();
        }
        rlImGuiEnd();
        omni::afterDraw(true);
        EndDrawing();
    }

    settings::save();
    if (result == Result::Play)
    {
        // Renderizador, resolução interna, proporção etc. valem agora, sem reabrir o programa.
        settings::applyEnvironment();
        SetExitKey(KEY_ESCAPE);
        std::cerr << "[inicio] JOGAR" << std::endl;
    }
    else
        std::cerr << "[inicio] sair" << std::endl;
    return result;
}
