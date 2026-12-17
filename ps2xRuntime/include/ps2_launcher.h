#ifndef PS2_LAUNCHER_H
#define PS2_LAUNCHER_H

#include <filesystem>

class PS2SettingsMenu;

// Ben 10: tela inicial antes do jogo (Jogar, Continuar, Configurações, Arquivos do jogo, Pacote HD,
// Sair) e a tela Arquivos do jogo (ISO, pacote HD, pastas dos saves). Roda na mesma janela que o
// jogo usa depois; as opções que só valem ao abrir o jogo passam a valer ao apertar JOGAR.
class PS2Launcher
{
public:
    enum class Result
    {
        Play,
        Quit,
    };

    // A tela aparece sempre; PS2X_LAUNCHER=0 e os testes com PS2X_PAD_SCRIPT a pulam.
    static bool wanted(const std::filesystem::path &elfPath);
    static bool gamePresent(const std::filesystem::path &elfPath);

    Result run(const std::filesystem::path &elfPath, const char *title, PS2SettingsMenu &menu);
};

#endif // PS2_LAUNCHER_H
