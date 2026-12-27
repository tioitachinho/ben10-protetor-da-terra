#ifndef PS2_WINDOW_MODE_H
#define PS2_WINDOW_MODE_H

// Janela, tela cheia e tela cheia sem borda (video/window), na tela inicial e no jogo.
namespace ps2x::window_mode
{
    // Uma vez por quadro, na thread da janela: F11 alterna janela e tela cheia, e a opção é aplicada se mudou.
    void update();
    void toggle(); // o que o F11 faz
    // Em tela cheia o jogo fica por cima de tudo: minimiza para outro programa aparecer. false: já era janela.
    bool minimizeIfFullscreen();
}

#endif
