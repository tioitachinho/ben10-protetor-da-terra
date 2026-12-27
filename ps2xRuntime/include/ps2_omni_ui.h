#ifndef PS2_OMNI_UI_H
#define PS2_OMNI_UI_H

// Ben 10: visual "Omnitrix" do menu de configurações (F1), da tela inicial e da tela Arquivos do
// jogo. Tudo é desenhado com o ImDrawList em coordenadas de projeto 1920x1080 (as do esboço
// aprovado, ferramentas/esboco_menu_omnitrix), escaladas para a janela.

#include "imgui.h"

#include <filesystem>
#include <initializer_list>
#include <string>
#include <vector>

namespace omni
{
    constexpr float kWidth = 1920.0f;
    constexpr float kHeight = 1080.0f;

    // #7CFF3A e família, como no esboço.
    ImU32 rgba(int r, int g, int b, float a = 1.0f);
    ImU32 green(float a = 1.0f);
    ImU32 withAlpha(ImU32 color, float a);
    // Maiúsculas com os acentos do português (UTF-8).
    std::string upper(const char *text);

    // Idioma = English: o launcher e o menu aparecem em inglês (tabela em ps2_omni_en.cpp).
    // text/measure/wrap já traduzem o texto inteiro; tr/trf servem para textos montados.
    bool english();
    std::string tr(const std::string &pt);
    // Molde com "{}" no lugar de cada valor: trf("{} vídeos e {} texturas", {a, b}).
    std::string trf(const char *pattern, std::initializer_list<std::string> values);
    std::wstring trw(const char *pt); // para títulos de janelas do Windows

    enum class Font
    {
        Title,   // Audiowide
        Text500, // Exo 2
        Text700,
        Text800,
        Mono,
    };

    enum class Icon
    {
        Language,
        Video,
        HdPack,
        Performance,
        Audio,
        Controls,
        Saves,
        Hacks,
        Advanced,
    };

    enum class Sound
    {
        Move,
        Confirm,
        Back,
        Toggle,
        Error,
    };

    // Pasta que tem jogo/, logs/ e mods/ (capturas em logs/capturas, sons em mods/sons).
    void setRoot(const std::filesystem::path &root);
    // Uma vez, depois do rlImGuiSetup (fontes) e do InitAudioDevice (sons).
    void initialize();

    // ---------------------------------------------------------------- quadro

    // Começa o desenho de uma tela inteira: fundo preto, brilho verde centrado em glowX (x de
    // projeto) e grade hexagonal.
    void beginFrame(float glowX, float alpha = 1.0f);
    // Vinheta e linhas de varredura por cima de tudo.
    void endFrame();
    ImVec2 toScreen(ImVec2 design);
    float scale();
    double now();

    // ---------------------------------------------------------------- entrada

    struct Nav
    {
        bool up = false, down = false, left = false, right = false;
        bool confirm = false, back = false;
        bool l1 = false, r1 = false;
        bool clear = false;    // Delete / Triângulo
        bool restore = false;  // tecla R / Quadrado
        bool guide = false;    // botão central do controle
        // Mouse em coordenadas de projeto.
        ImVec2 mouse{-1.0f, -1.0f};
        bool mouseMoved = false;
        bool click = false;
        bool rightClick = false;
        float wheel = 0.0f;
        bool any() const { return up || down || left || right || confirm || back || l1 || r1 || clear || restore; }
    };
    // Lê teclado, controle, mouse e o roteiro de teste uma vez por quadro (chamadas seguintes
    // no mesmo quadro devolvem o mesmo resultado).
    const Nav &nav();
    // Uma vez por quadro, antes de desenhar: lê a entrada e avança o roteiro de teste.
    void poll();
    // O roteiro de teste (PS2X_UI_TESTE) ainda tem passos.
    bool testRunning();
    bool inside(ImVec2 point, ImVec2 min, ImVec2 max);

    // Roteiro de teste PS2X_UI_TESTE="passo,passo,...": up down left right ok back l1 r1 del
    // restore f1 tecla:<NOME> shot:<nome> espera:<quadros> sair. Um passo a cada 10 quadros.
    bool testF1();                       // o passo atual pede para abrir/fechar o F1
    bool testF11();                      // o passo atual é o F11 (janela/tela cheia)
    bool testKey(std::string &name);     // o passo atual é "tecla:<NOME>"
    // Depois de rlImGuiEnd: grava a captura pedida (shot:<nome> ou F12) e sai se pedido.
    void afterDraw(bool f12Captures);

    void play(Sound sound);

    // ---------------------------------------------------------------- texto

    ImFont *font(Font which);
    ImVec2 measure(Font which, float size, const char *text, float spacing = 0.0f);
    // pos = canto superior esquerdo, em coordenadas de projeto.
    void text(Font which, float size, ImVec2 pos, ImU32 color, const char *text, float spacing = 0.0f);
    struct TextFx
    {
        ImU32 stroke = 0;
        float strokeWidth = 0.0f;
        ImU32 shadow = 0;
        ImVec2 shadowOffset{0.0f, 0.0f};
        ImU32 glow = 0;
        float glowRadius = 0.0f;
    };
    void textFx(Font which, float size, ImVec2 pos, ImU32 color, const char *text, const TextFx &fx,
                float spacing = 0.0f);
    // Quebra em linhas que cabem em maxWidth.
    std::vector<std::string> wrap(Font which, float size, const std::string &text, float maxWidth);

    // ---------------------------------------------------------------- formas

    struct Stop
    {
        float at;
        ImU32 color;
    };
    void radial(ImVec2 center, ImVec2 radius, const std::vector<Stop> &stops, int segments = 64);
    // Disco de raio r com gradiente radial centrado em focus (pode ficar fora do centro).
    void discGradient(ImVec2 center, float r, ImVec2 focus, float gradientRadius, const std::vector<Stop> &stops);
    void circle(ImVec2 center, float radius, ImU32 color, float thickness);
    void circleFilled(ImVec2 center, float radius, ImU32 color);
    void glowCircle(ImVec2 center, float radius, ImU32 color, float thickness, float spread);
    void line(ImVec2 a, ImVec2 b, ImU32 color, float thickness);
    void glowLine(ImVec2 a, ImVec2 b, ImU32 color, float thickness, float spread);
    void rectFilled(ImVec2 min, ImVec2 max, ImU32 color, float rounding = 0.0f);
    void rect(ImVec2 min, ImVec2 max, ImU32 color, float thickness, float rounding = 0.0f);
    void rectGradientH(ImVec2 min, ImVec2 max, ImU32 left, ImU32 right);
    void rectGradientV(ImVec2 min, ImVec2 max, ImU32 top, ImU32 bottom);
    void poly(const std::vector<ImVec2> &points, ImU32 color);
    void polyGradient(const std::vector<ImVec2> &points, ImVec2 from, ImVec2 to, ImU32 colorFrom, ImU32 colorTo);
    void polyline(const std::vector<ImVec2> &points, ImU32 color, float thickness, bool closed);
    void glowPolyline(const std::vector<ImVec2> &points, ImU32 color, float thickness, bool closed, float spread);

    // ---------------------------------------------------------------- peças do esboço

    struct Prompt
    {
        enum Kind
        {
            LeftRight,
            UpDown,
            Cross,
            Circle,
            Triangle,
            Square,
            Key,
        } kind;
        std::string label;
        std::string key; // Key: texto da tecla
    };
    // Faixas duplas verdes no topo e embaixo, título e dicas de botões.
    void chrome(const char *title, const char *subtitle, const std::vector<Prompt> &prompts);
    // Botão desenhado (círculo de controle ou tecla) com centro em c; devolve a largura.
    float buttonGlyph(Prompt::Kind kind, ImVec2 center, float height, const char *key = nullptr);

    // Painel verde de cantos cortados.
    void panel(ImVec2 pos, ImVec2 size, float alpha = 1.0f);
    void icon(Icon which, ImVec2 center, float size, ImU32 color);
    // Disco do Omnitrix com os pods: rotation = índice (fracionário) do pod no topo.
    struct DialPod
    {
        Icon icon;
        const char *label;
    };
    void dial(ImVec2 center, float size, const std::vector<DialPod> &pods, float rotation, bool labels, float pulse);
    // Pod sob o mouse (ou -1).
    int dialHit(ImVec2 center, float size, int count, float rotation, ImVec2 mouse);
    // Só o rosto, grande (tela inicial).
    void bigOmnitrix(ImVec2 center, float size, float pulse);
    // Barra de energia: gomos inclinados; devolve a largura.
    float energy(ImVec2 pos, int filled, int total, ImVec2 cell, float gap, float alpha = 1.0f);
    // Pílula LIGADO/DESLIGADO centrada em c.
    void pill(ImVec2 center, bool on, float alpha = 1.0f);
    // Botão verde em paralelogramo (ABRIR, JOGAR, PROCURAR).
    void slantButton(ImVec2 min, ImVec2 max, float slant, const char *label, float textSize, bool bright,
                     Prompt::Kind glyph = Prompt::Key);
    // Setas ◀ ▶ (triângulos).
    void arrow(ImVec2 center, float size, bool right, ImU32 color);
    void checkMark(ImVec2 center, float size, ImU32 color, float thickness);
}

#endif // PS2_OMNI_UI_H
