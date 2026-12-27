#ifndef PS2_SETTINGS_MENU_H
#define PS2_SETTINGS_MENU_H

#include <filesystem>

#include <string>
#include <vector>

class PS2Runtime;

// Menu de configurações "Omnitrix" (F1 no jogo, ou pela tela inicial), editando ps2x::settings
// (settings.ini). Desenho em ps2_omni_ui.cpp.
class PS2SettingsMenu
{
public:
    // Depois do rlImGuiSetup: fontes e sons do visual Omnitrix.
    void initialize();
    // No jogo: F1 (ou o botão central do controle) abre e fecha; desenha por cima do jogo.
    void draw(PS2Runtime &runtime);
    // Tela inicial: abre o menu (category < 0: a roda de categorias; senão já aberta nela).
    void open(bool standalone, int category = -1);
    // Desenha dentro de um quadro do ImGui já começado (depois de omni::poll()).
    void drawFrame();

    bool isVisible() const { return m_visible; }
    // Tela inicial: o jogador escolheu Configurações > Arquivos do jogo (lido uma vez).
    bool takeGameFilesRequest()
    {
        const bool want = m_wantGameFiles;
        m_wantGameFiles = false;
        return want;
    }

    // Categorias, na ordem da roda.
    enum Category
    {
        Video,
        GameFiles, // só na tela inicial: abre a tela Arquivos do jogo
        Performance,
        Audio,
        Controls,
        Advanced, // também Idioma, Saves e Hacks (17/12/2026)
        CategoryCount,
        HdPack = CategoryCount, // fora da roda: só pelo botão Pacotes da tela inicial
    };

private:
    struct Row
    {
        enum Type
        {
            Setting,
            Cheat,
            Key,
            Action,
            Info,
            Header, // título de grupo (Avançado): não é escolhido
        } type = Info;
        const void *definition = nullptr; // ps2x::settings::Definition
        int id = 0;                       // Key: botão; Action: ação
        std::string label;
        std::string value; // resumo do valor (cartão da roda e linhas de informação)
        std::string help;
    };

    std::vector<Row> rows(int category) const;
    void close();
    void selectCategory(int category, bool animate);
    void changeRow(const Row &row, int direction); // direction 0: ✕
    void drawDial(float t);
    void drawCard(float alpha);
    void drawPanel(float t);
    void drawControls(const std::vector<Row> &list, float x, float y, float width, float alpha);
    void handleCapture();
    void runAction(int action);

    bool m_initialized = false;
    std::filesystem::path m_root;
    bool m_visible = false;
    bool m_standalone = false;
    bool m_panel = false;      // categoria aberta
    bool m_hdOnly = false;     // aberto pelo botão Pacotes: só a página dos pacotes
    bool m_wantGameFiles = false;
    double m_reportUntil = 0;  // F1: "aperte de novo para abrir o GitHub"
    double m_restartUntil = 0; // F1: "aperte de novo para reiniciar"
    float m_open = 0.0f;       // 0 roda .. 1 painel (animado)
    int m_target = 0;          // categoria no topo (sem módulo, para a roda girar pelo lado certo)
    float m_rotation = 0.0f;   // rotação mostrada
    float m_pulse = 0.0f;
    int m_row = 0;
    int m_scroll = 0;
    int m_capture = -1;        // botão do controle esperando uma tecla
    double m_confirmUntil = 0; // "aperte de novo" (restaurar padrões)
    double m_lastTime = 0;
    std::string m_toast;
    double m_toastUntil = 0;
};

#endif // PS2_SETTINGS_MENU_H
