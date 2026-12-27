#include "ps2_settings_menu.h"

#include "ps2_omni_ui.h"
#include "ps2_runtime.h"
#include "ps2_win_dialogs.h"
#include "runtime/ps2_hd_pack.h"
#include "runtime/ps2_update.h"
#include "runtime/ps2_report.h"
#include "runtime/ps2_window_mode.h"
#include "runtime/ps2_settings.h"
#include "runtime/ps2_button_icons.h"

#include "imgui.h"
#include "raylib.h"
#include "rlImGui.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <string>

namespace
{
    namespace settings = ps2x::settings;
    std::string g_shortcutMessage; // resultado do último "Criar atalho"
    using omni::green;
    using omni::rgba;

    enum Action
    {
        kDownloadHd = 1,
        kDownloadMusic,
        kOpenHdFolder,
        kCreateShortcut,
        kChangeMemcard,
        kRestoreAll,
        kRestartApp,
        kOpenSettingsFolder,
        kOpenGameFiles,
        kReportAsk,  // F1 no jogo: Informar problema também pede confirmação (abre o navegador)
        kRestartAsk, // F1 no jogo: Reiniciar pede confirmação (aperte de novo)
    };

    struct CategoryInfo
    {
        const char *title;
        const char *section; // nullptr: linhas próprias
        omni::Icon icon;
        const char *summary;
    };

    // Ordem da roda: Vídeo no topo. Idioma, Saves e Hacks ficam dentro de Avançado.
    const CategoryInfo kCategories[PS2SettingsMenu::CategoryCount] = {
        {"Vídeo", "video", omni::Icon::Video, "Resolução, janela, filtros, nitidez e o pacote HD na tela."},
        {"Arquivos do jogo", nullptr, omni::Icon::Saves, "ISO do jogo, pacotes e a pasta dos saves."},
        {"Desempenho", "performance", omni::Icon::Performance, "Threads do renderizador e do VU1, e o contador de FPS."},
        {"Áudio", "audio", omni::Icon::Audio, "Volume geral do jogo e sons do menu."},
        {"Controles", nullptr, omni::Icon::Controls, "Ícones dos botões e as teclas do teclado para cada botão do controle."},
        {"Avançado", nullptr, omni::Icon::Advanced, "Idioma, saves, hacks e o painel de depuração (F2)."},
    };

    // Os pacotes não ficam na roda: só abrem pelo botão Pacotes da tela inicial (17/12/2026).
    const CategoryInfo kHdPackInfo = {"Pacotes", nullptr, omni::Icon::HdPack,
                                      "Pacote HD e música dublada: baixar, atualizar e abrir a pasta."};

    const CategoryInfo &infoOf(int category)
    {
        return category == PS2SettingsMenu::HdPack ? kHdPackInfo : kCategories[category];
    }

    const settings::Definition *def(const void *p)
    {
        return static_cast<const settings::Definition *>(p);
    }

    std::filesystem::path elfDirectory()
    {
        return PS2Runtime::getIoPaths().elfDirectory;
    }

    std::filesystem::path rootDirectory()
    {
        return elfDirectory().parent_path();
    }

    // Caminhos das opções são relativos à pasta do ELF.
    std::filesystem::path resolvePath(const std::string &value)
    {
        std::filesystem::path path(value);
        if (path.is_relative())
            path = elfDirectory() / path;
        return path.lexically_normal();
    }

    int choiceIndex(const settings::Definition &d, const std::string &value)
    {
        for (size_t i = 0; i < d.choices.size(); ++i)
        {
            if (d.choices[i] == value)
                return static_cast<int>(i);
        }
        return 0;
    }

    std::string valueText(const settings::Definition &d, const std::string &value)
    {
        switch (d.kind)
        {
        case settings::Kind::Bool:
            return omni::tr(value == "true" ? "Ligado" : "Desligado");
        case settings::Kind::Choice:
        {
            const int index = choiceIndex(d, value);
            if (index >= static_cast<int>(d.choiceLabels.size()))
                return value;
            // "Tela cheia" é "Fullscreen" na janela e "Fill" nos vídeos.
            if (value == "fill" && omni::english())
                return "Fill";
            return omni::tr(d.choiceLabels[static_cast<size_t>(index)]);
        }
        case settings::Kind::Number:
            return (value == "0" && d.autoLabel) ? d.autoLabel : value;
        case settings::Kind::Path:
            return value.empty() ? "—" : value;
        case settings::Kind::Keys:
        {
            std::string out = value;
            std::replace(out.begin(), out.end(), ',', ' ');
            return out.empty() ? "—" : out;
        }
        }
        return value;
    }

    std::vector<std::string> splitKeys(const std::string &value)
    {
        std::vector<std::string> keys;
        size_t start = 0;
        while (start <= value.size())
        {
            const size_t comma = value.find(',', start);
            std::string key = value.substr(start, comma == std::string::npos ? std::string::npos : comma - start);
            key.erase(0, key.find_first_not_of(' '));
            key.erase(key.find_last_not_of(' ') + 1);
            if (!key.empty())
                keys.push_back(key);
            if (comma == std::string::npos)
                break;
            start = comma + 1;
        }
        return keys;
    }

    // Barra de energia em vez de texto para estas escolhas (como no esboço).
    bool energyChoice(const settings::Definition &d)
    {
        return std::strcmp(d.key, "internal_resolution") == 0 || std::strcmp(d.key, "sharpen") == 0;
    }

    float ease(float t)
    {
        t = std::clamp(t, 0.0f, 1.0f);
        return t * t * (3.0f - 2.0f * t);
    }

    float lerp(float a, float b, float t)
    {
        return a + (b - a) * t;
    }

    std::string shortPath(const std::string &path, size_t max)
    {
        if (path.size() <= max)
            return path;
        return "…" + path.substr(path.size() - max);
    }

    std::vector<omni::DialPod> pods()
    {
        std::vector<omni::DialPod> list;
        for (const CategoryInfo &c : kCategories)
            list.push_back({c.icon, c.title});
        return list;
    }

    // Botão REINICIAR O JOGO na roda do F1 (só no jogo; a tela inicial tem o seu).
    const ImVec2 kReportMin(60.0f, 796.0f), kReportMax(420.0f, 846.0f);
    const ImVec2 kRestartMin(60.0f, 858.0f), kRestartMax(420.0f, 908.0f);

    int wrapIndex(int value, int count)
    {
        return ((value % count) + count) % count;
    }
}

void PS2SettingsMenu::initialize()
{
    if (m_initialized)
        return;
    m_initialized = true;
    omni::setRoot(rootDirectory().empty() ? std::filesystem::current_path() : rootDirectory());
    omni::initialize();
}

void PS2SettingsMenu::open(bool standalone, int category)
{
    m_visible = true;
    m_standalone = standalone;
    if (!elfDirectory().empty())
        omni::setRoot(rootDirectory());
    m_capture = -1;
    m_row = 0;
    m_scroll = 0;
    m_hdOnly = category == HdPack;
    m_wantGameFiles = false;
    if (m_hdOnly)
    {
        m_panel = true;
        m_open = 1.0f;
    }
    else if (category >= 0)
    {
        selectCategory(category, false);
        m_rotation = static_cast<float>(m_target);
        m_panel = true;
        m_open = 1.0f;
    }
    else
    {
        m_panel = false;
        m_open = 0.0f;
    }
    m_pulse = 1.0f;
    m_lastTime = omni::now();
    settings::setInputBlocked(true);
    SetExitKey(KEY_NULL); // Esc volta no menu, não fecha o jogo
}

void PS2SettingsMenu::close()
{
    m_visible = false;
    m_capture = -1;
    settings::save();
    settings::setInputBlocked(false);
    if (!m_standalone)
        SetExitKey(KEY_ESCAPE);
}

void PS2SettingsMenu::draw(PS2Runtime &runtime)
{
    (void)runtime;
    if (rootDirectory() != m_root)
    {
        // O ELF carregou: capturas (F12) e sons passam a usar a pasta do jogo.
        m_root = rootDirectory();
        omni::setRoot(m_root);
    }
    omni::poll();
    if (!m_standalone && omni::testF11())
        ps2x::window_mode::toggle();
    const bool toggle = IsKeyPressed(KEY_F1) || omni::nav().guide || omni::testF1();
    if (toggle)
    {
        if (m_visible)
        {
            omni::play(omni::Sound::Back);
            close();
        }
        else
        {
            open(false, -1);
            omni::play(omni::Sound::Confirm);
            return; // a tecla que abriu não age no menu
        }
    }
    if (!m_visible)
    {
        omni::afterDraw(false);
        return;
    }
    rlImGuiBegin();
    drawFrame();
    rlImGuiEnd();
    omni::afterDraw(false);
}

void PS2SettingsMenu::selectCategory(int category, bool animate)
{
    category = wrapIndex(category, CategoryCount);
    const int current = wrapIndex(m_target, CategoryCount);
    int delta = category - current;
    if (delta > CategoryCount / 2)
        delta -= CategoryCount;
    if (delta < -CategoryCount / 2)
        delta += CategoryCount;
    m_target += delta;
    if (!animate)
        m_rotation = static_cast<float>(m_target);
    m_pulse = 1.0f;
    m_row = 0;
    m_scroll = 0;
}

std::vector<PS2SettingsMenu::Row> PS2SettingsMenu::rows(int category) const
{
    std::vector<Row> list;
    auto addSection = [&](const char *section) {
        for (const settings::Definition &d : settings::definitions())
        {
            if (std::strcmp(d.section, section) != 0)
                continue;
            // Ferramenta de teste (comparar quadros com o PCSX2): fora do menu do jogador,
            // segue valendo por PS2X_FRAME_DUMP_DIR / settings.ini.
            if (std::strcmp(d.key, "frame_dump_dir") == 0)
                continue;
            Row row;
            row.type = Row::Setting;
            row.definition = &d;
            row.label = d.label;
            row.value = valueText(d, settings::get(d.section, d.key));
            row.help = d.help;
            list.push_back(row);
        }
    };
    auto addAction = [&](int id, const std::string &label, const std::string &value, const std::string &help) {
        Row row;
        row.type = Row::Action;
        row.id = id;
        row.label = label;
        row.value = value;
        row.help = help;
        list.push_back(row);
    };
    auto addInfo = [&](const std::string &label, const std::string &value, const std::string &help) {
        Row row;
        row.type = Row::Info;
        row.label = label;
        row.value = value;
        row.help = help;
        list.push_back(row);
    };
    auto addHeader = [&](const std::string &label) {
        Row row;
        row.type = Row::Header;
        row.label = label;
        list.push_back(row);
    };

    switch (category)
    {
    case HdPack:
    {
        size_t videos = 0, textures = 0;
        ps2x::hdpack::count(rootDirectory(), videos, textures);
        addHeader("Pacote HD");
        addInfo("Instalado",
                videos || textures ? omni::trf("{} vídeos • {} texturas", {std::to_string(videos), std::to_string(textures)})
                                   : "Nada instalado",
                "Vídeos e texturas ampliados (4x) a partir do jogo. Ficam fora do port e são baixados à parte, de um "
                "release no GitHub, para a pasta mods ao lado do jogo.");
        const ps2x::hdpack::Status status = ps2x::hdpack::status();
        std::string state = "Baixar";
        std::string help = "Baixa em segundo plano e extrai na pasta mods; dá para jogar enquanto baixa. As texturas "
                           "novas valem ao reiniciar o jogo.";
        switch (status.state)
        {
        case ps2x::hdpack::State::Downloading: state = "Baixando"; break;
        case ps2x::hdpack::State::Extracting: state = "Extraindo..."; help = status.message; break;
        case ps2x::hdpack::State::Done: state = "Instalado"; help = status.message; break;
        case ps2x::hdpack::State::Failed: state = "Falhou"; help = status.message; break;
        default: break;
        }
        addAction(kDownloadHd, videos || textures ? "Baixar de novo / atualizar" : "Baixar pacote HD", state, help);
        addHeader("Música dublada");
        {
            const bool installed = ps2x::update::musicInstalled(rootDirectory());
            addInfo("Instalado", installed ? "Abertura em português" : "Nada instalado",
                    "A abertura do jogo cantada em português. Fica fora do port e é baixada à parte, do GitHub, para a pasta mods. Para ligar ou desligar: Configurações, Áudio, Música dublada.");
            std::string musicMessage;
            const ps2x::update::Music music = ps2x::update::musicState(&musicMessage);
            std::string musicState = "Baixar";
            std::string musicHelp = "Baixa a abertura dublada (4 MB) em segundo plano. Ela toca quando o idioma é português.";
            switch (music)
            {
            case ps2x::update::Music::Downloading: musicState = "Baixando"; break;
            case ps2x::update::Music::Done: musicState = "Instalado"; musicHelp = musicMessage; break;
            case ps2x::update::Music::Failed: musicState = "Falhou"; musicHelp = musicMessage; break;
            default: break;
            }
            addAction(kDownloadMusic, installed ? "Baixar de novo / atualizar" : "Baixar música dublada", musicState, musicHelp);
        }
        addHeader("Geral");
        addAction(kOpenHdFolder, "Abrir pasta dos pacotes", "Abrir", "Abre a pasta mods no Explorador de Arquivos.");
        addAction(kCreateShortcut, "Atalho na Área de Trabalho", "Criar",
                  g_shortcutMessage.empty() ? "Cria um atalho para o jogo na Área de Trabalho, com o ícone do logo quando o pacote HD está instalado."
                                            : g_shortcutMessage);
        addInfo("Origem", "GitHub (release)", omni::trf("Origem: {}", {ps2x::hdpack::url()}));
        addInfo("Créditos", "Cartoon Network, HVS, D3",
                "Ben 10: Protector of Earth e seus personagens, imagens, vídeos e marcas pertencem aos seus detentores "
                "(Cartoon Network, High Voltage Software e D3Publisher). A música dublada pertence aos seus detentores. O pacote HD só amplia o conteúdo do próprio jogo, "
                "sem fins comerciais, e precisa de uma cópia original. Ampliação feita com Video2X e Real-ESRGAN.");
        addInfo("Aviso de remoção", "Abra uma issue",
                "Se você detém os direitos deste conteúdo e quer que ele saia do ar, abra uma issue no repositório do "
                "pacote: ele será removido.");
        break;
    }
    case GameFiles:
        if (m_standalone)
            addAction(kOpenGameFiles, "Abrir Arquivos do jogo", "Abrir",
                      "Escolher a ISO do jogo, baixar os pacotes e trocar a pasta dos saves.");
        else
            addInfo("Arquivos do jogo", "Na tela inicial",
                    "A ISO, os pacotes e a pasta dos saves ficam em Configurações > Arquivos do jogo, na tela inicial "
                    "(antes de apertar JOGAR).");
        break;
    case Controls:
    {
        addSection("input"); // primeira linha: ícones dos botões (largura inteira em drawControls)
        const auto &buttons = settings::padButtons();
        for (size_t i = 0; i < buttons.size(); ++i)
        {
            Row row;
            row.type = Row::Key;
            row.id = static_cast<int>(i);
            row.label = buttons[i].label;
            if (const std::string name = ps2x::icons::label(buttons[i].key); !name.empty())
                row.label = name;
            row.value = settings::get("controls", buttons[i].key);
            row.help = "Teclas do teclado para cada botão do controle. Cada botão aceita mais de uma tecla. Um "
                       "controle conectado funciona junto, com o mapa padrão. F1 abre este menu e F2 o painel de depuração.";
            list.push_back(row);
        }
        break;
    }
    case Advanced:
    {
        addHeader("Idioma");
        addSection("language");
        addHeader("Saves");
        addSection("saves");
        addAction(kChangeMemcard, "Trocar a pasta do memory card", "Procurar",
                  "Escolhe outra pasta para o memory card 1 (o 2 fica na pasta irmã mc1). Vale ao reiniciar o jogo.");
        addHeader("Hacks");
        addSection("game");
        const std::vector<settings::CheatGroup> groups = settings::cheatGroups();
        for (const settings::CheatGroup &group : groups)
        {
            Row row;
            row.type = Row::Cheat;
            row.label = group.name;
            row.value = group.enabled ? "Ligado" : "Desligado";
            row.help = (group.description.empty() ? std::string() : group.description + " ") +
                       omni::trf(group.writes.size() == 1 ? "({}, {} escrita a cada quadro.) Desbloqueios podem ficar gravados no memory card."
                                                          : "({}, {} escritas a cada quadro.) Desbloqueios podem ficar gravados no memory card.",
                                 {group.file, std::to_string(group.writes.size())});
            list.push_back(row);
        }
        if (groups.empty())
            addInfo("Códigos (.pnach)", "Nenhum encontrado",
                    "Coloque arquivos .pnach (formato do PCSX2) na pasta cheats ao lado do jogo; cada [seção] vira uma "
                    "opção aqui. Cada código escreve na memória do jogo a cada quadro, como um CodeBreaker.");
        addHeader("Depuração");
        addSection("advanced");
        addHeader("Sistema");
        addAction(kRestartApp, "Reiniciar o jogo", "Reiniciar",
                  "Fecha e abre o jogo de novo, voltando ao launcher; as mudanças marcadas passam a valer. O que não foi "
                  "salvo no memory card se perde.");
        break;
    }
    default:
        addSection(kCategories[category].section);
        break;
    }
    // Avançado: Idioma, Saves, Hacks e o painel de depuração (17/12/2026).
    // "Arquivo de configurações" e "Restaurar todos os padrões" saíram do menu (15/12/2026); as
    // ações seguem em runAction caso voltem.
    return list;
}

void PS2SettingsMenu::runAction(int action)
{
    switch (action)
    {
    case kDownloadHd:
        ps2x::hdpack::start(rootDirectory());
        omni::play(omni::Sound::Confirm);
        break;
    case kDownloadMusic:
        ps2x::update::startMusic(rootDirectory());
        omni::play(omni::Sound::Confirm);
        break;
    case kOpenHdFolder:
    {
        std::error_code error;
        const std::filesystem::path folder = rootDirectory() / "mods";
        std::filesystem::create_directories(folder, error);
        OpenURL(folder.string().c_str());
        omni::play(omni::Sound::Confirm);
        break;
    }
    case kReportAsk:
        if (omni::now() < m_reportUntil)
        {
            m_reportUntil = 0;
            const bool opened = ps2x::report::openIssue();
            m_toast = opened ? "O GitHub abriu no navegador: conte o problema e envie por lá." : "Não deu para abrir o navegador.";
            m_toastUntil = omni::now() + 4.0;
            omni::play(opened ? omni::Sound::Confirm : omni::Sound::Error);
        }
        else
        {
            m_reportUntil = omni::now() + 3.0;
            m_restartUntil = 0;
            m_toast = "Aperte de novo para abrir o GitHub no navegador e informar o problema.";
            m_toastUntil = m_reportUntil;
            omni::play(omni::Sound::Toggle);
        }
        break;
    case kRestartAsk:
        if (omni::now() < m_restartUntil)
        {
            m_restartUntil = 0;
            runAction(kRestartApp);
        }
        else
        {
            m_restartUntil = omni::now() + 3.0;
            m_reportUntil = 0;
            m_toast = "Aperte de novo para reiniciar. O que não foi salvo no memory card se perde.";
            m_toastUntil = m_restartUntil;
            omni::play(omni::Sound::Toggle);
        }
        break;
    case kOpenGameFiles:        omni::play(omni::Sound::Confirm);
        m_wantGameFiles = true;
        close();
        break;
    case kRestartApp:
        settings::save();
        if (ps2x::dialogs::relaunch())
            std::_Exit(0); // o novo processo já está abrindo
        omni::play(omni::Sound::Error);
        break;
    case kCreateShortcut:
        omni::play(ps2x::hdpack::createShortcut(rootDirectory(), g_shortcutMessage) ? omni::Sound::Confirm : omni::Sound::Error);
        break;
    case kOpenSettingsFolder:
    {
        const std::filesystem::path file = settings::filePath();
        if (!file.empty())
            OpenURL(file.parent_path().string().c_str());
        omni::play(omni::Sound::Confirm);
        break;
    }
    case kChangeMemcard:
        if (ps2x::dialogs::start(ps2x::dialogs::Kind::Folder, GetWindowHandle(), omni::trw("Pasta do memory card 1").c_str(),
                                 resolvePath(settings::get("saves", "memcard_folder"))))
            omni::play(omni::Sound::Confirm);
        break;
    case kRestoreAll:
        if (omni::now() < m_confirmUntil)
        {
            settings::resetToDefaults();
            m_confirmUntil = 0;
            m_toast = "Padrões restaurados.";
            m_toastUntil = omni::now() + 2.5;
            omni::play(omni::Sound::Confirm);
        }
        else
        {
            m_confirmUntil = omni::now() + 3.0;
            {
                const std::string cross = ps2x::icons::label("cross");
                m_toast = omni::trf("Aperte {} de novo para restaurar todos os padrões.", {cross.empty() ? "✕" : cross});
            }
            m_toastUntil = m_confirmUntil;
            omni::play(omni::Sound::Toggle);
        }
        break;
    default:
        break;
    }
}

void PS2SettingsMenu::changeRow(const Row &row, int direction)
{
    switch (row.type)
    {
    case Row::Setting:
    {
        const settings::Definition &d = *def(row.definition);
        if (settings::overriddenByEnvironment(d.section, d.key))
        {
            omni::play(omni::Sound::Error);
            return;
        }
        const std::string value = settings::get(d.section, d.key);
        switch (d.kind)
        {
        case settings::Kind::Bool:
            settings::set(d.section, d.key, value == "true" ? "false" : "true");
            omni::play(omni::Sound::Toggle);
            break;
        case settings::Kind::Choice:
        {
            const int count = static_cast<int>(d.choices.size());
            int index = choiceIndex(d, value);
            const int step = direction == 0 ? 1 : direction;
            for (int tries = 0; tries < count; ++tries)
            {
                index = direction == 0 ? (index + 1) % count : index + step;
                if (index < 0 || index >= count)
                {
                    omni::play(omni::Sound::Error);
                    return;
                }
                const bool available =
                    static_cast<size_t>(index) >= d.choiceAvailable.size() || d.choiceAvailable[static_cast<size_t>(index)];
                if (available)
                {
                    settings::set(d.section, d.key, d.choices[static_cast<size_t>(index)]);
                    omni::play(omni::Sound::Move);
                    return;
                }
            }
            break;
        }
        case settings::Kind::Number:
        {
            if (direction == 0)
                return;
            const int step = d.maximum >= 100 ? 5 : 1;
            const int number = std::clamp(std::atoi(value.c_str()) + direction * step, d.minimum, d.maximum);
            if (std::to_string(number) != value)
            {
                settings::set(d.section, d.key, std::to_string(number));
                omni::play(omni::Sound::Move);
            }
            else
                omni::play(omni::Sound::Error);
            break;
        }
        case settings::Kind::Path:
            if (direction == 0 && !value.empty())
            {
                std::error_code error;
                const std::filesystem::path folder = resolvePath(value);
                std::filesystem::create_directories(folder, error);
                OpenURL(folder.string().c_str());
                omni::play(omni::Sound::Confirm);
            }
            break;
        case settings::Kind::Keys:
            break;
        }
        break;
    }
    case Row::Cheat:
    {
        for (const settings::CheatGroup &group : settings::cheatGroups())
        {
            if (group.name == row.label)
            {
                settings::setCheatEnabled(group.name, !group.enabled);
                omni::play(omni::Sound::Toggle);
            }
        }
        break;
    }
    case Row::Key:
        if (direction == 0)
        {
            m_capture = row.id;
            while (GetKeyPressed() != 0)
            {
            }
            omni::play(omni::Sound::Confirm);
        }
        break;
    case Row::Action:
        if (direction == 0)
            runAction(row.id);
        break;
    case Row::Info:
    case Row::Header:
        break;
    }
}

void PS2SettingsMenu::handleCapture()
{
    const auto &buttons = settings::padButtons();
    if (m_capture < 0 || m_capture >= static_cast<int>(buttons.size()))
        return;
    const char *key = buttons[static_cast<size_t>(m_capture)].key;
    std::string name;
    std::string scripted;
    if (omni::testKey(scripted))
        name = scripted;
    for (int code = GetKeyPressed(); code != 0 && name.empty(); code = GetKeyPressed())
    {
        if (code == KEY_F1 || code == KEY_F2 || code == KEY_F11 || code == KEY_F12 || code == KEY_ESCAPE || code == KEY_BACKSPACE)
            continue;
        name = settings::keyName(code);
    }
    if (!name.empty())
    {
        std::vector<std::string> keys = splitKeys(settings::get("controls", key));
        if (std::find(keys.begin(), keys.end(), name) == keys.end())
        {
            if (keys.size() >= 4)
                keys.erase(keys.begin());
            keys.push_back(name);
        }
        std::string joined;
        for (const std::string &k : keys)
            joined += (joined.empty() ? "" : ",") + k;
        settings::set("controls", key, joined);
        m_capture = -1;
        omni::play(omni::Sound::Toggle);
    }
}

void PS2SettingsMenu::drawFrame()
{
    const double now = omni::now();
    const float dt = static_cast<float>(std::clamp(now - m_lastTime, 0.0, 0.1));
    m_lastTime = now;
    const omni::Nav &nav = omni::nav();

    // Resultado do diálogo de pasta (Saves > Trocar a pasta).
    {
        ps2x::dialogs::Kind kind;
        std::filesystem::path chosen;
        if (ps2x::dialogs::result(kind, chosen) && kind == ps2x::dialogs::Kind::Folder && !chosen.empty())
        {
            std::error_code error;
            std::filesystem::path relative = std::filesystem::relative(chosen, elfDirectory(), error);
            const std::string value = (!error && !relative.empty() && relative.string().rfind("..", 0) != 0)
                                          ? relative.string()
                                          : chosen.string();
            settings::set("saves", "memcard_folder", value);
            omni::play(omni::Sound::Toggle);
        }
    }

    const int category = m_hdOnly ? static_cast<int>(HdPack) : wrapIndex(m_target, CategoryCount);
    const std::vector<Row> list = m_panel ? rows(category) : std::vector<Row>();
    const bool dialogOpen = ps2x::dialogs::busy();

    // ---------------------------------------------------------------- entrada
    if (!dialogOpen)
    {
        if (m_capture >= 0)
        {
            if (nav.back || nav.rightClick)
            {
                m_capture = -1;
                omni::play(omni::Sound::Back);
            }
            else
                handleCapture();
        }
        else if (!m_panel)
        {
            const float dialX = 720.0f, dialY = 548.0f, dialS = 0.9f;
            if (nav.left || nav.wheel > 0.0f)
            {
                selectCategory(m_target - 1, true);
                omni::play(omni::Sound::Move);
            }
            else if (nav.right || nav.wheel < 0.0f)
            {
                selectCategory(m_target + 1, true);
                omni::play(omni::Sound::Move);
            }
            int hit = -1;
            if (nav.click)
                hit = omni::dialHit(ImVec2(dialX, dialY), dialS, CategoryCount, m_rotation, nav.mouse);
            const bool clickedOpen = nav.click && omni::inside(nav.mouse, ImVec2(1336, 820), ImVec2(1804, 900));
            if (hit >= 0 && hit != category)
            {
                selectCategory(hit, true);
                omni::play(omni::Sound::Move);
            }
            else if ((nav.confirm || clickedOpen || hit == category) && category == GameFiles && m_standalone)
            {
                // Arquivos do jogo é uma tela da tela inicial: o menu fecha e ela abre.
                runAction(kOpenGameFiles);
                return;
            }
            else if (nav.confirm || clickedOpen || hit == category)
            {
                m_panel = true;
                m_row = 0;
                m_scroll = 0;
                omni::play(omni::Sound::Confirm);
            }
            else if (!m_standalone && (nav.clear || (nav.click && omni::inside(nav.mouse, kRestartMin, kRestartMax))))
                runAction(kRestartAsk);
            else if (!m_standalone && (nav.restore || (nav.click && omni::inside(nav.mouse, kReportMin, kReportMax))))
                runAction(kReportAsk);
            else if (nav.back || nav.rightClick)
            {
                omni::play(omni::Sound::Back);
                close();
                return;
            }
        }
        else
        {
            const int count = static_cast<int>(list.size());
            if ((nav.l1 || nav.r1) && !m_hdOnly)
            {
                selectCategory(m_target + (nav.l1 ? -1 : 1), true);
                omni::play(omni::Sound::Move);
            }
            else if (nav.back || nav.rightClick)
            {
                omni::play(omni::Sound::Back);
                if (m_hdOnly)
                {
                    // Aberto pelo botão Pacotes: volta direto à tela inicial.
                    close();
                    return;
                }
                m_panel = false;
            }
            else if (count > 0)
            {
                const bool twoColumns = category == Controls;
                const int keys = count - 1, half = (keys + 1) / 2; // Controles: a linha 0 é a dos ícones
                int row = std::clamp(m_row, 0, count - 1);
                if (nav.up || nav.wheel > 0.0f)
                {
                    for (int guard = 0; guard < count; ++guard)
                    {
                        row = row > 0 ? row - 1 : count - 1;
                        if (list[static_cast<size_t>(row)].type != Row::Header)
                            break;
                    }
                }
                else if (nav.down || nav.wheel < 0.0f)
                {
                    for (int guard = 0; guard < count; ++guard)
                    {
                        row = row < count - 1 ? row + 1 : 0;
                        if (list[static_cast<size_t>(row)].type != Row::Header)
                            break;
                    }
                }
                else if (twoColumns && row > 0 && (nav.left || nav.right))
                    row = row <= half ? std::min(row + half, keys) : row - half;
                else if (nav.left)
                    changeRow(list[static_cast<size_t>(row)], -1);
                else if (nav.right)
                    changeRow(list[static_cast<size_t>(row)], 1);
                else if (nav.confirm)
                    changeRow(list[static_cast<size_t>(row)], 0);
                else if (nav.clear && list[static_cast<size_t>(row)].type == Row::Key)
                {
                    settings::set("controls", settings::padButtons()[static_cast<size_t>(list[static_cast<size_t>(row)].id)].key, "");
                    omni::play(omni::Sound::Back);
                }
                if (row != m_row && (nav.up || nav.down || nav.left || nav.right || nav.wheel != 0.0f))
                    omni::play(omni::Sound::Move);
                m_row = row;
            }
        }
    }

    // ---------------------------------------------------------------- animação
    m_rotation += (static_cast<float>(m_target) - m_rotation) * std::min(1.0f, dt * 10.0f);
    if (std::fabs(m_rotation - static_cast<float>(m_target)) < 0.001f)
        m_rotation = static_cast<float>(m_target);
    m_pulse = std::max(0.0f, m_pulse - dt * 2.5f);
    const float goal = m_panel ? 1.0f : 0.0f;
    m_open += (goal - m_open) * std::min(1.0f, dt * 9.0f);
    if (std::fabs(goal - m_open) < 0.002f)
        m_open = goal;
    const float t = ease(m_open);

    // ---------------------------------------------------------------- desenho
    omni::beginFrame(lerp(760.0f, 260.0f, t));
    std::vector<omni::Prompt> prompts;
    if (m_capture >= 0)
        prompts = {{omni::Prompt::Key, "Aperte a tecla nova", "TECLA"}, {omni::Prompt::Circle, "Cancelar", ""}};
    else if (!m_panel)
        prompts = {{omni::Prompt::LeftRight, "Girar", ""},
                   {omni::Prompt::Cross, "Abrir", ""},
                   {omni::Prompt::Circle, m_standalone ? "Voltar" : "Voltar ao jogo", ""}};
    else if (category == Controls && m_row > 0)
        prompts = {{omni::Prompt::UpDown, "Escolher", ""},
                   {omni::Prompt::Cross, "Trocar tecla", ""},
                   {omni::Prompt::Key, "Limpar", "DEL"},
                   {omni::Prompt::Circle, "Voltar", ""}};
    else
    {
        const Row *selected = list.empty() ? nullptr : &list[static_cast<size_t>(std::clamp(m_row, 0, static_cast<int>(list.size()) - 1))];
        const bool action = selected && (selected->type == Row::Action ||
                                         (selected->type == Row::Setting && def(selected->definition)->kind == settings::Kind::Path));
        if (action)
            prompts = {{omni::Prompt::UpDown, "Escolher", ""},
                       {omni::Prompt::Cross, selected->type == Row::Action ? "Confirmar" : "Abrir pasta", ""},
                       {omni::Prompt::Circle, "Voltar", ""}};
        else
            prompts = {{omni::Prompt::UpDown, "Escolher", ""},
                       {omni::Prompt::LeftRight, "Mudar", ""},
                       {omni::Prompt::Circle, "Voltar", ""}};
    }
    if (!m_panel && m_capture < 0 && !m_standalone)
        prompts.insert(prompts.end() - 1, {omni::Prompt::Triangle, "Reiniciar", ""});
    omni::chrome("CONFIGURAÇÕES", nullptr, prompts);
    drawDial(t);
    if (t < 0.999f)
        drawCard(1.0f - t);
    if (t > 0.001f)
        drawPanel(t);
    if (!m_standalone && t < 0.01f)
    {
        omni::slantButton(kReportMin, kReportMax, 14.0f, "INFORMAR PROBLEMA", 20.0f, now < m_reportUntil, omni::Prompt::Square);
        omni::slantButton(kRestartMin, kRestartMax, 14.0f, "REINICIAR O JOGO", 20.0f, now < m_restartUntil, omni::Prompt::Triangle);
    }
    if (!m_toast.empty() && now < m_toastUntil)
    {
        const ImVec2 dim = omni::measure(omni::Font::Text700, 24.0f, m_toast.c_str());
        omni::rectFilled(ImVec2(960 - dim.x * 0.5f - 24, 930), ImVec2(960 + dim.x * 0.5f + 24, 966), rgba(30, 26, 4, 0.9f), 8);
        omni::rect(ImVec2(960 - dim.x * 0.5f - 24, 930), ImVec2(960 + dim.x * 0.5f + 24, 966), rgba(255, 210, 58), 2, 8);
        omni::text(omni::Font::Text700, 24.0f, ImVec2(960 - dim.x * 0.5f, 948 - dim.y * 0.5f), rgba(255, 225, 120), m_toast.c_str());
    }
    omni::endFrame();
}

void PS2SettingsMenu::drawDial(float t)
{
    const ImVec2 center(lerp(720.0f, 250.0f, t), lerp(548.0f, 540.0f, t));
    const float size = lerp(0.9f, 0.5f, t);
    omni::dial(center, size, pods(), m_rotation, t < 0.35f, m_pulse);
    if (t > 0.5f)
    {
        const float alpha = (t - 0.5f) * 2.0f;
        const std::string name = omni::upper(infoOf(m_hdOnly ? static_cast<int>(HdPack) : wrapIndex(m_target, CategoryCount)).title);
        const ImVec2 dim = omni::measure(omni::Font::Title, 34.0f, name.c_str());
        omni::TextFx fx;
        fx.glow = green(0.9f * alpha);
        fx.glowRadius = 10.0f;
        omni::textFx(omni::Font::Title, 34.0f, ImVec2(250.0f - dim.x * 0.5f, 852.0f - dim.y * 0.5f), rgba(255, 255, 255, alpha),
                     name.c_str(), fx);
    }
}

namespace
{
    // Cabeçalho do cartão e do painel: ícone aceso, nome e texto à direita.
    void header(const CategoryInfo &info, ImVec2 pos, float width, float alpha)
    {
        const ImVec2 c(pos.x + 37.0f, pos.y + 37.0f);
        omni::glowCircle(c, 37.0f, green(0.6f * alpha), 2.0f, 14.0f);
        omni::discGradient(c, 37.0f, ImVec2(c.x - 7.0f, c.y - 11.0f), 46.0f,
                           {{0.0f, rgba(184, 255, 122, alpha)}, {0.6f, rgba(63, 211, 16, alpha)}, {1.0f, rgba(29, 122, 6, alpha)}});
        omni::icon(info.icon, c, 0.9f, rgba(6, 35, 0, alpha));
        const std::string name = omni::upper(info.title);
        const ImVec2 dim = omni::measure(omni::Font::Title, 54.0f, name.c_str(), 2.0f);
        omni::TextFx fx;
        fx.glow = green(0.9f * alpha);
        fx.glowRadius = 12.0f;
        omni::textFx(omni::Font::Title, 54.0f, ImVec2(pos.x + 74.0f + 22.0f, c.y - dim.y * 0.5f), rgba(255, 255, 255, alpha),
                     name.c_str(), fx, 2.0f);
        omni::rectFilled(ImVec2(pos.x, pos.y + 74.0f + 16.0f), ImVec2(pos.x + width, pos.y + 74.0f + 19.0f),
                         rgba(124, 255, 58, 0.55f * alpha));
    }
}

void PS2SettingsMenu::drawCard(float alpha)
{
    const int category = wrapIndex(m_target, CategoryCount);
    const CategoryInfo &info = kCategories[category];
    std::vector<Row> list = rows(category);
    list.erase(std::remove_if(list.begin(), list.end(), [](const Row &r) { return r.type == Row::Header; }), list.end());
    const ImVec2 pos(1290.0f + (1.0f - alpha) * 40.0f, 170.0f);
    const float width = 560.0f, height = 760.0f;
    omni::panel(pos, ImVec2(width, height), alpha);
    const float inner = width - 92.0f;
    const ImVec2 at(pos.x + 46.0f, pos.y + 34.0f);
    header(info, at, inner, alpha);
    // "13 OPÇÕES"
    const std::string count = omni::trf(list.size() == 1 ? "{} OPÇÃO" : "{} OPÇÕES", {std::to_string(list.size())});
    const ImVec2 countDim = omni::measure(omni::Font::Text700, 24.0f, count.c_str(), 2.0f);
    // Só cabe ao lado de títulos curtos ("AVANÇADO" ocuparia o mesmo lugar).
    const float titleRight = 96.0f + omni::measure(omni::Font::Title, 54.0f, omni::upper(info.title).c_str(), 2.0f).x;
    if (titleRight + 24.0f < inner - countDim.x)
        omni::text(omni::Font::Text700, 24.0f, ImVec2(at.x + inner - countDim.x, at.y + 37.0f - countDim.y * 0.5f), green(alpha),
               count.c_str(), 2.0f);
    float y = at.y + 74.0f + 19.0f + 20.0f;
    for (const std::string &l : omni::wrap(omni::Font::Text500, 24.0f, info.summary, inner))
    {
        omni::text(omni::Font::Text500, 24.0f, ImVec2(at.x, y), rgba(191, 230, 174, alpha), l.c_str());
        y += 32.0f;
    }
    y += 16.0f;
    const size_t shown = std::min<size_t>(list.size(), 7);
    for (size_t i = 0; i < shown; ++i)
    {
        const Row &row = list[i];
        std::string value = row.value;
        if (row.type == Row::Key)
        {
            value = row.value;
            std::replace(value.begin(), value.end(), ',', ' ');
            if (value.empty())
                value = "—";
        }
        value = shortPath(value, 22);
        // O valor encolhe (…) para não passar por cima do nome.
        const float room = inner - 8.0f - omni::measure(omni::Font::Text700, 23.0f, row.label.c_str()).x - 24.0f;
        while (value.size() > 2 && omni::measure(omni::Font::Text700, 23.0f, value.c_str()).x > room)
        {
            size_t cut = 1;
            while (cut < value.size() && (static_cast<unsigned char>(value[cut]) & 0xC0) == 0x80)
                ++cut;
            value = value.rfind("…", 0) == 0 ? "…" + value.substr(std::string("…").size() + cut) : "…" + value.substr(cut);
        }
        omni::text(omni::Font::Text700, 23.0f, ImVec2(at.x + 4.0f, y + 7.0f), rgba(207, 238, 194, alpha), row.label.c_str());
        const ImVec2 dim = omni::measure(omni::Font::Text700, 23.0f, value.c_str());
        omni::text(omni::Font::Text700, 23.0f, ImVec2(at.x + inner - 4.0f - dim.x, y + 7.0f), rgba(255, 255, 255, alpha), value.c_str());
        y += 43.0f;
        omni::rectFilled(ImVec2(at.x, y - 1.0f), ImVec2(at.x + inner, y), rgba(124, 255, 58, 0.15f * alpha));
    }
    if (list.size() > shown)
    {
        const std::string more = omni::trf(list.size() - shown == 1 ? "+ {} opção" : "+ {} opções", {std::to_string(list.size() - shown)});
        omni::text(omni::Font::Text500, 22.0f, ImVec2(at.x, y + 10.0f), rgba(127, 174, 106, alpha), more.c_str());
    }
    const std::vector<std::string> pending = settings::restartPendingLabels();
    if (!pending.empty())
    {
        const std::string note = m_standalone ? "Mudanças marcadas valem ao apertar JOGAR." : "Algumas mudanças valem ao reiniciar o jogo.";
        const auto lines = omni::wrap(omni::Font::Text700, 21.0f, note, inner - 40.0f);
        float ny = pos.y + height - 34.0f - 64.0f - 18.0f - lines.size() * 27.0f;
        omni::circle(ImVec2(at.x + 14.0f, ny + 13.0f), 13.0f, rgba(255, 210, 58, alpha), 3.0f);
        omni::text(omni::Font::Text800, 20.0f, ImVec2(at.x + 11.0f, ny + 1.0f), rgba(255, 210, 58, alpha), "!");
        for (const std::string &l : lines)
        {
            omni::text(omni::Font::Text700, 21.0f, ImVec2(at.x + 40.0f, ny), rgba(255, 225, 120, alpha), l.c_str());
            ny += 27.0f;
        }
    }
    const float saved = alpha;
    (void)saved;
    // ABRIR
    const ImVec2 bmin(at.x, pos.y + height - 34.0f - 64.0f), bmax(at.x + inner, pos.y + height - 34.0f);
    if (alpha > 0.98f)
        omni::slantButton(bmin, bmax, 18.0f, "ABRIR", 30.0f, true, omni::Prompt::Cross);
    else
        omni::rectFilled(bmin, bmax, green(0.6f * alpha));
}

void PS2SettingsMenu::drawControls(const std::vector<Row> &list, float x, float y, float width, float alpha)
{
    const int count = static_cast<int>(list.size());
    const int half = count / 2;
    const float columnWidth = (width - 40.0f) * 0.5f;
    const omni::Nav &nav = omni::nav();
    // Linha 0: os ícones dos botões, na largura inteira, com os quatro botões desenhados.
    if (count > 0)
    {
        const Row &row = list[0];
        const ImVec2 rmin(x, y), rmax(x + width, y + 41.0f);
        const float center = x + width - 253.0f, cy = y + 20.5f;
        const bool inside = m_capture < 0 && omni::inside(nav.mouse, rmin, rmax);
        if (nav.mouseMoved && inside)
            m_row = 0;
        const bool selected = m_row == 0;
        if (selected)
        {
            omni::rectGradientH(rmin, ImVec2(x + width * 0.7f, rmax.y), rgba(124, 255, 58, 0.38f * alpha), rgba(124, 255, 58, 0.10f * alpha));
            omni::rectGradientH(ImVec2(x + width * 0.7f, y), rmax, rgba(124, 255, 58, 0.10f * alpha), rgba(124, 255, 58, 0));
            omni::rectFilled(rmin, ImVec2(x + 6.0f, rmax.y), green(alpha));
            omni::rectGradientH(ImVec2(x, y + 39.0f), rmax, green(alpha), rgba(124, 255, 58, 0));
        }
        const ImVec2 ld = omni::measure(omni::Font::Text700, 27.0f, row.label.c_str());
        omni::text(omni::Font::Text700, 27.0f, ImVec2(x + 18.0f, cy - ld.y * 0.5f),
                   selected ? rgba(255, 255, 255, alpha) : rgba(207, 238, 194, alpha), row.label.c_str());
        if (alpha > 0.6f) // os botões não têm transparência
        {
            float bx = x + ld.x + 70.0f;
            for (const omni::Prompt::Kind kind : {omni::Prompt::Cross, omni::Prompt::Circle, omni::Prompt::Square, omni::Prompt::Triangle})
            {
                omni::buttonGlyph(kind, ImVec2(bx, cy), 32.0f);
                bx += 42.0f;
            }
        }
        const ImVec2 vd = omni::measure(omni::Font::Text700, 27.0f, row.value.c_str());
        omni::text(omni::Font::Text700, 27.0f, ImVec2(center - vd.x * 0.5f, cy - vd.y * 0.5f), rgba(255, 255, 255, alpha), row.value.c_str());
        const float side = 130.0f;
        omni::arrow(ImVec2(center - side, cy), 18.0f, false, green((selected ? 1.0f : 0.55f) * alpha));
        omni::arrow(ImVec2(center + side, cy), 18.0f, true, green((selected ? 1.0f : 0.55f) * alpha));
        if (nav.click && inside)
        {
            m_row = 0;
            changeRow(row, nav.mouse.x < center - side + 40.0f && nav.mouse.x > center - side - 40.0f ? -1 : 0);
        }
        y += 41.0f;
    }
    for (int i = 1; i < count; ++i)
    {
        const Row &row = list[static_cast<size_t>(i)];
        const int column = i <= half ? 0 : 1;
        const int line = i <= half ? i - 1 : i - 1 - half;
        const float rx = x + column * (columnWidth + 40.0f), ry = y + line * 41.0f;
        const ImVec2 rmin(rx, ry), rmax(rx + columnWidth, ry + 41.0f);
        if (nav.mouseMoved && m_capture < 0 && omni::inside(nav.mouse, rmin, rmax))
            m_row = i;
        if (nav.click && m_capture < 0 && omni::inside(nav.mouse, rmin, rmax))
        {
            m_row = i;
            changeRow(row, 0);
        }
        const bool selected = i == m_row;
        if (selected)
        {
            omni::rectGradientH(rmin, ImVec2(rx + columnWidth * 0.7f, ry + 41.0f), rgba(124, 255, 58, 0.38f * alpha),
                                rgba(124, 255, 58, 0.10f * alpha));
            omni::rectGradientH(ImVec2(rx + columnWidth * 0.7f, ry), rmax, rgba(124, 255, 58, 0.10f * alpha), rgba(124, 255, 58, 0));
            omni::rectFilled(rmin, ImVec2(rx + 6.0f, ry + 41.0f), green(alpha));
            omni::rectGradientH(ImVec2(rx, ry + 39.0f), ImVec2(rx + columnWidth, ry + 41.0f), green(alpha), rgba(124, 255, 58, 0));
        }
        else if (line > 0 && i - 1 != m_row)
            omni::rectFilled(rmin, ImVec2(rx + columnWidth, ry + 1.0f), rgba(124, 255, 58, 0.10f * alpha));
        const ImVec2 dim = omni::measure(omni::Font::Text700, 27.0f, row.label.c_str());
        omni::text(omni::Font::Text700, 27.0f, ImVec2(rx + 18.0f, ry + 20.5f - dim.y * 0.5f),
                   selected ? rgba(255, 255, 255, alpha) : rgba(207, 238, 194, alpha), row.label.c_str());
        // Teclas como chips, da direita para a esquerda.
        std::vector<std::string> keys = splitKeys(row.value);
        const bool waiting = m_capture == row.id;
        float cx = rx + columnWidth - 8.0f;
        auto chip = [&](const std::string &label, bool dashed) {
            const ImVec2 d = omni::measure(omni::Font::Text700, 21.0f, label.c_str());
            const float w = std::max(44.0f, d.x + 24.0f);
            const ImVec2 cmin(cx - w, ry + 6.0f), cmax(cx, ry + 35.0f);
            if (dashed)
            {
                for (float dx = cmin.x; dx < cmax.x; dx += 10.0f)
                {
                    omni::line(ImVec2(dx, cmin.y), ImVec2(std::min(dx + 5.0f, cmax.x), cmin.y), green(alpha), 2.0f);
                    omni::line(ImVec2(dx, cmax.y), ImVec2(std::min(dx + 5.0f, cmax.x), cmax.y), green(alpha), 2.0f);
                }
                omni::line(ImVec2(cmin.x, cmin.y), ImVec2(cmin.x, cmax.y), green(alpha), 2.0f);
                omni::line(ImVec2(cmax.x, cmin.y), ImVec2(cmax.x, cmax.y), green(alpha), 2.0f);
                omni::text(omni::Font::Text700, 21.0f, ImVec2(cmin.x + 12.0f, ry + 20.5f - d.y * 0.5f), green(alpha), label.c_str());
            }
            else
            {
                omni::rectFilled(cmin, cmax, rgba(10, 34, 5, alpha), 6.0f);
                omni::rect(cmin, cmax, green(alpha), 2.0f, 6.0f);
                omni::text(omni::Font::Text700, 21.0f, ImVec2(cmin.x + (w - d.x) * 0.5f, ry + 20.5f - d.y * 0.5f), rgba(255, 255, 255, alpha),
                           label.c_str());
            }
            cx -= w + 8.0f;
        };
        if (waiting)
        {
            const float blink = 0.6f + 0.4f * std::sin(static_cast<float>(omni::now()) * 6.0f);
            (void)blink;
            chip("aperte uma tecla…", true);
        }
        for (auto it = keys.rbegin(); it != keys.rend(); ++it)
            chip(*it, false);
        if (keys.empty() && !waiting)
            omni::text(omni::Font::Text700, 21.0f, ImVec2(cx - 20.0f, ry + 8.0f), rgba(127, 174, 106, alpha), "—");
    }
}

void PS2SettingsMenu::drawPanel(float t)
{
    const int category = m_hdOnly ? static_cast<int>(HdPack) : wrapIndex(m_target, CategoryCount);
    const CategoryInfo &info = infoOf(category);
    const std::vector<Row> list = rows(category);
    const int count = static_cast<int>(list.size());
    m_row = std::clamp(m_row, 0, std::max(0, count - 1));
    for (int guard = 0; guard < count && list[static_cast<size_t>(m_row)].type == Row::Header; ++guard)
        m_row = (m_row + 1) % count;
    const omni::Nav &nav = omni::nav();
    const float alpha = t;
    const float width = 1300.0f, inner = width - 92.0f;
    const bool controls = category == Controls;
    const bool audio = category == Audio;

    // INFO: ajuda da linha escolhida.
    std::string help;
    if (count > 0)
    {
        const Row &row = list[static_cast<size_t>(m_row)];
        help = row.help;
        if (row.type == Row::Setting)
        {
            const settings::Definition &d = *def(row.definition);
            if (settings::overriddenByEnvironment(d.section, d.key))
                help = omni::trf("Definido por {} no ambiente (não muda aqui).", {d.environment});
            else if (!d.live)
                help = omni::tr(help) + " " + omni::tr(m_standalone ? "Vale ao apertar JOGAR." : "Vale ao reiniciar o jogo.");
        }
    }
    const float infoLabel = omni::measure(omni::Font::Title, 22.0f, "INFO").x + 16.0f;
    const std::vector<std::string> infoLines = omni::wrap(omni::Font::Text500, 24.0f, help, inner - infoLabel);

    const int maxRows = 13;
    const int visible = controls ? count / 2 + 1 : std::min(count, maxRows);
    float rowsHeight = visible * 41.0f;
    if (audio)
        rowsHeight = 150.0f + std::max(0, count - 1) * 41.0f;
    const float height = std::max(420.0f, 141.0f + rowsHeight + 32.0f + std::max<size_t>(1, infoLines.size()) * 32.4f + 34.0f + 10.0f);
    const float top = std::clamp(540.0f - height * 0.5f, 140.0f, 960.0f - height);
    const ImVec2 pos(560.0f + (1.0f - t) * 80.0f, top);
    omni::panel(pos, ImVec2(width, height), alpha);
    const ImVec2 at(pos.x + 46.0f, pos.y + 34.0f);
    header(info, at, inner, alpha);
    // Categorias vizinhas (L1/R1); o pacote HD aberto pela tela inicial fica sozinho.
    if (!m_hdOnly)
    {
        const std::string prev = omni::upper(kCategories[wrapIndex(category - 1, CategoryCount)].title);
        const std::string next = omni::upper(kCategories[wrapIndex(category + 1, CategoryCount)].title);
        const ImVec2 nd = omni::measure(omni::Font::Text700, 24.0f, next.c_str(), 2.0f);
        const ImVec2 pd = omni::measure(omni::Font::Text700, 24.0f, prev.c_str(), 2.0f);
        const float right = at.x + inner;
        const float y = at.y + 8.0f;
        float x = right;
        omni::arrow(ImVec2(x - 8.0f, y + nd.y * 0.5f), 18.0f, true, green(alpha));
        x -= 24.0f + nd.x;
        omni::text(omni::Font::Text700, 24.0f, ImVec2(x, y), green(alpha), next.c_str(), 2.0f);
        x -= 24.0f;
        omni::rectFilled(ImVec2(x, y + 2.0f), ImVec2(x + 2.0f, y + nd.y - 2.0f), green(0.6f * alpha));
        x -= 22.0f + pd.x;
        omni::text(omni::Font::Text700, 24.0f, ImVec2(x, y), green(alpha), prev.c_str(), 2.0f);
        omni::arrow(ImVec2(x - 16.0f, y + pd.y * 0.5f), 18.0f, false, green(alpha));
        const std::string l1 = ps2x::icons::label("l1"), r1 = ps2x::icons::label("r1");
        const std::string hintText = l1.empty() ? omni::tr("L1 / R1 trocam de categoria") : omni::trf("{} / {} trocam de categoria", {l1, r1});
        const char *hint = hintText.c_str();
        const ImVec2 hd = omni::measure(omni::Font::Text700, 19.0f, hint, 2.0f);
        omni::text(omni::Font::Text700, 19.0f, ImVec2(right - hd.x, y + 34.0f), rgba(127, 174, 106, alpha), hint, 2.0f);
        // Mouse: clicar nos nomes troca de categoria.
        if (nav.click && omni::inside(nav.mouse, ImVec2(x - 30.0f, y), ImVec2(x + pd.x, y + 30.0f)))
        {
            selectCategory(m_target - 1, true);
            omni::play(omni::Sound::Move);
        }
        else if (nav.click && omni::inside(nav.mouse, ImVec2(right - nd.x - 24.0f, y), ImVec2(right, y + 30.0f)))
        {
            selectCategory(m_target + 1, true);
            omni::play(omni::Sound::Move);
        }
    }

    const float rowsTop = pos.y + 141.0f;
    if (controls)
        drawControls(list, at.x, rowsTop, inner, alpha);
    else
    {
        if (m_row < m_scroll)
            m_scroll = m_row;
        if (m_row >= m_scroll + maxRows)
            m_scroll = m_row - maxRows + 1;
        m_scroll = std::clamp(m_scroll, 0, std::max(0, count - maxRows));
        float y = rowsTop;
        for (int i = m_scroll; i < count && i < m_scroll + maxRows; ++i)
        {
            const Row &row = list[static_cast<size_t>(i)];
            const settings::Definition *d = row.type == Row::Setting ? def(row.definition) : nullptr;
            const bool big = audio && d && d->kind == settings::Kind::Number && std::strcmp(d->key, "volume") == 0;
            const float rh = big ? 150.0f : 41.0f;
            const ImVec2 rmin(at.x, y), rmax(at.x + inner, y + rh);
            const bool selected = i == m_row;
            const bool locked = d && settings::overriddenByEnvironment(d->section, d->key);
            const float va = locked ? 0.45f * alpha : alpha;
            // Mouse
            const float valRight = rmax.x - 18.0f, valLeft = valRight - 470.0f, valCenter = (valLeft + valRight) * 0.5f;
            if (row.type == Row::Header)
            {
                // Título do grupo: letras verdes e um traço até a borda.
                const std::string title = omni::upper(row.label.c_str());
                const ImVec2 hd = omni::measure(omni::Font::Title, 22.0f, title.c_str(), 2.0f);
                const float hy = y + rh - 10.0f - hd.y;
                omni::text(omni::Font::Title, 22.0f, ImVec2(at.x + 4.0f, hy), green(alpha), title.c_str(), 2.0f);
                omni::rectGradientH(ImVec2(at.x + hd.x + 22.0f, hy + hd.y * 0.5f), ImVec2(rmax.x, hy + hd.y * 0.5f + 2.0f),
                                    green(0.6f * alpha), rgba(124, 255, 58, 0));
                y += rh;
                continue;
            }
            if (nav.mouseMoved && omni::inside(nav.mouse, rmin, rmax))
                m_row = i;
            if (nav.click && omni::inside(nav.mouse, rmin, rmax))
            {
                m_row = i;
                int direction = 0;
                if (nav.mouse.x >= valLeft && nav.mouse.x < valLeft + 70.0f)
                    direction = -1;
                else if (nav.mouse.x > valRight - 70.0f)
                    direction = 1;
                if (d && d->kind == settings::Kind::Number && direction == 0)
                    direction = nav.mouse.x < valCenter ? -1 : 1;
                changeRow(row, direction);
            }
            if (selected)
            {
                omni::rectGradientH(rmin, ImVec2(at.x + inner * 0.7f, y + rh), rgba(124, 255, 58, 0.38f * alpha),
                                    rgba(124, 255, 58, 0.10f * alpha));
                omni::rectGradientH(ImVec2(at.x + inner * 0.7f, y), rmax, rgba(124, 255, 58, 0.10f * alpha), rgba(124, 255, 58, 0));
                omni::rectFilled(rmin, ImVec2(at.x + 6.0f, y + rh), green(alpha));
                omni::rectGradientH(ImVec2(at.x, y + rh - 2.0f), rmax, green(alpha), rgba(124, 255, 58, 0));
            }
            else if (i > m_scroll && i - 1 != m_row)
                omni::rectFilled(rmin, ImVec2(rmax.x, y + 1.0f), rgba(124, 255, 58, 0.10f * alpha));

            const ImU32 arrowColor = green((selected ? 1.0f : 0.55f) * va);
            auto arrows = [&](float contentWidth, float center, float rowCenterY, float size) {
                const float half = contentWidth * 0.5f + 18.0f + size * 0.5f;
                omni::arrow(ImVec2(center - half, rowCenterY), size, false, arrowColor);
                omni::arrow(ImVec2(center + half, rowCenterY), size, true, arrowColor);
            };
            if (big)
            {
                // Volume: número grande e barra de 20 gomos.
                const int volume = settings::getNumber(d->section, d->key);
                omni::text(omni::Font::Text700, 32.0f, ImVec2(at.x + 30.0f, y + 26.0f), rgba(255, 255, 255, alpha), row.label.c_str());
                const std::string number = std::to_string(volume);
                const ImVec2 nd = omni::measure(omni::Font::Title, 58.0f, number.c_str());
                const ImVec2 pd = omni::measure(omni::Font::Title, 28.0f, "%");
                omni::TextFx fx;
                fx.glow = green(0.9f * alpha);
                fx.glowRadius = 12.0f;
                omni::textFx(omni::Font::Title, 58.0f, ImVec2(rmax.x - 30.0f - pd.x - nd.x, y + 10.0f), rgba(255, 255, 255, alpha),
                             number.c_str(), fx);
                omni::text(omni::Font::Title, 28.0f, ImVec2(rmax.x - 30.0f - pd.x, y + 10.0f + nd.y - pd.y - 6.0f), green(alpha), "%");
                const float barY = y + 86.0f;
                omni::arrow(ImVec2(at.x + 44.0f, barY + 20.0f), 24.0f, false, arrowColor);
                const float bw = omni::energy(ImVec2(at.x + 74.0f, barY), (volume + 2) / 5, 20, ImVec2(46.0f, 40.0f), 8.0f, alpha);
                omni::arrow(ImVec2(at.x + 74.0f + bw + 30.0f, barY + 20.0f), 24.0f, true, arrowColor);
                // Clique na barra define o volume.
                if (nav.click && omni::inside(nav.mouse, ImVec2(at.x + 74.0f, barY), ImVec2(at.x + 74.0f + bw, barY + 40.0f)))
                {
                    const int segment = static_cast<int>((nav.mouse.x - at.x - 74.0f) / 54.0f) + 1;
                    settings::set(d->section, d->key, std::to_string(std::clamp(segment * 5, 0, 100)));
                    omni::play(omni::Sound::Move);
                }
                y += rh;
                continue;
            }

            const ImVec2 ld = omni::measure(omni::Font::Text700, 27.0f, row.label.c_str());
            omni::text(omni::Font::Text700, 27.0f, ImVec2(at.x + 18.0f, y + rh * 0.5f - ld.y * 0.5f),
                       selected ? rgba(255, 255, 255, alpha) : rgba(207, 238, 194, alpha), row.label.c_str());
            const float cy = y + rh * 0.5f;
            if (d && d->kind == settings::Kind::Bool)
                omni::pill(ImVec2(valCenter, cy), settings::getBool(d->section, d->key), va);
            else if (row.type == Row::Cheat)
                omni::pill(ImVec2(valCenter, cy), row.value == "Ligado", va);
            else if (d && d->kind == settings::Kind::Choice && energyChoice(*d))
            {
                const int index = choiceIndex(*d, settings::get(d->section, d->key));
                const int total = static_cast<int>(d->choices.size());
                const int filled = std::strcmp(d->key, "sharpen") == 0 ? (index == 0 ? 0 : index + 1) : index + 1;
                const std::string label = row.value;
                const ImVec2 dim = omni::measure(omni::Font::Text700, 27.0f, label.c_str());
                const float labelWidth = std::max(dim.x, std::strcmp(d->key, "sharpen") == 0 ? 90.0f : dim.x);
                const float barWidth = total * 26.0f + (total - 1) * 5.0f;
                const float content = barWidth + 18.0f + labelWidth;
                const float left = valCenter - content * 0.5f;
                omni::energy(ImVec2(left, cy - 12.0f), filled, total, ImVec2(26.0f, 24.0f), 5.0f, va);
                omni::text(omni::Font::Text700, 27.0f, ImVec2(left + barWidth + 18.0f + (labelWidth - dim.x) * 0.5f, cy - dim.y * 0.5f),
                           rgba(255, 255, 255, va), label.c_str());
                arrows(content, valCenter, cy, 18.0f);
            }
            else if (d && d->kind == settings::Kind::Path)
            {
                const std::string value = shortPath(row.value, 34);
                const ImVec2 dim = omni::measure(omni::Font::Mono, 22.0f, value.c_str());
                omni::text(omni::Font::Mono, 22.0f, ImVec2(valRight - dim.x, cy - dim.y * 0.5f), rgba(223, 255, 208, va), value.c_str());
            }
            else if (row.type == Row::Action)
            {
                const ps2x::hdpack::Status status = ps2x::hdpack::status();
                if (row.id == kDownloadHd && status.state == ps2x::hdpack::State::Downloading)
                {
                    const int percent = status.total ? static_cast<int>(status.bytes * 100 / status.total) : -1;
                    const std::string text = percent >= 0 ? std::to_string(percent) + "%"
                                                          : std::to_string(status.bytes / (1024 * 1024)) + " MB";
                    const int filled = percent >= 0 ? percent * 12 / 100
                                                    : static_cast<int>(std::fmod(omni::now() * 6.0, 13.0));
                    const float bw = omni::energy(ImVec2(valLeft, cy - 11.0f), filled, 12, ImVec2(24.0f, 22.0f), 5.0f, alpha);
                    omni::text(omni::Font::Title, 24.0f, ImVec2(valLeft + bw + 16.0f, cy - 14.0f), rgba(255, 255, 255, alpha), text.c_str());
                }
                else
                {
                    const ImVec2 dim = omni::measure(omni::Font::Title, 21.0f, omni::upper(row.value.c_str()).c_str(), 1.0f);
                    const float w = dim.x + (selected ? 70.0f : 34.0f);
                    const ImVec2 bmin(valRight - w, cy - 17.0f), bmax(valRight, cy + 17.0f);
                    if (selected)
                        omni::slantButton(bmin, bmax, 12.0f, omni::upper(row.value.c_str()).c_str(), 21.0f, true, omni::Prompt::Cross);
                    else
                    {
                        omni::rect(bmin, bmax, green(0.5f * alpha), 2.0f, 4.0f);
                        omni::text(omni::Font::Title, 21.0f, ImVec2(bmin.x + 17.0f, cy - dim.y * 0.5f), rgba(207, 238, 194, alpha),
                                   omni::upper(row.value.c_str()).c_str(), 1.0f);
                    }
                }
            }
            else if (row.type == Row::Info)
            {
                const ImVec2 dim = omni::measure(omni::Font::Text700, 25.0f, row.value.c_str());
                omni::text(omni::Font::Text700, 25.0f, ImVec2(valRight - dim.x, cy - dim.y * 0.5f), rgba(255, 255, 255, alpha), row.value.c_str());
            }
            else
            {
                const ImVec2 dim = omni::measure(omni::Font::Text700, 27.0f, row.value.c_str());
                omni::text(omni::Font::Text700, 27.0f, ImVec2(valCenter - dim.x * 0.5f, cy - dim.y * 0.5f), rgba(255, 255, 255, va),
                           row.value.c_str());
                arrows(dim.x, valCenter, cy, 18.0f);
            }
            y += rh;
        }
        if (count > maxRows)
        {
            // Barra de rolagem fina à direita.
            const float trackTop = rowsTop, trackHeight = maxRows * 41.0f;
            const float thumb = trackHeight * maxRows / count;
            const float thumbTop = trackTop + (trackHeight - thumb) * m_scroll / std::max(1, count - maxRows);
            omni::rectFilled(ImVec2(at.x + inner + 14.0f, trackTop), ImVec2(at.x + inner + 18.0f, trackTop + trackHeight),
                             rgba(124, 255, 58, 0.12f * alpha));
            omni::rectFilled(ImVec2(at.x + inner + 14.0f, thumbTop), ImVec2(at.x + inner + 18.0f, thumbTop + thumb), green(alpha));
        }
    }

    // INFO
    const float infoTop = rowsTop + rowsHeight + 16.0f;
    for (float dx = at.x; dx < at.x + inner; dx += 12.0f)
        omni::line(ImVec2(dx, infoTop), ImVec2(std::min(dx + 6.0f, at.x + inner), infoTop), rgba(124, 255, 58, 0.35f * alpha), 2.0f);
    omni::text(omni::Font::Title, 22.0f, ImVec2(at.x, infoTop + 16.0f), green(alpha), "INFO");
    float ly = infoTop + 14.0f;
    for (const std::string &l : infoLines)
    {
        omni::text(omni::Font::Text500, 24.0f, ImVec2(at.x + infoLabel, ly), rgba(191, 230, 174, alpha), l.c_str());
        ly += 32.4f;
    }
}
