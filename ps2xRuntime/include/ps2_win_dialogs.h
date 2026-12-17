#ifndef PS2_WIN_DIALOGS_H
#define PS2_WIN_DIALOGS_H

#include <filesystem>
#include <string>

// Diálogos do Windows (escolher a ISO, escolher uma pasta) numa thread própria, para a janela
// do jogo continuar desenhando enquanto o diálogo está aberto.
namespace ps2x::dialogs
{
    enum class Kind
    {
        IsoFile,
        Folder,
    };
    // owner: HWND da janela (raylib GetWindowHandle()). false se já há um diálogo aberto.
    bool start(Kind kind, void *owner, const std::wstring &title, const std::filesystem::path &initial);
    bool busy();
    // true uma vez, quando o diálogo fecha; o caminho fica vazio se a pessoa cancelou.
    bool result(Kind &kind, std::filesystem::path &path);
    // Abre de novo este mesmo exe (mesmos argumentos e pasta). Quem chama fecha o atual em seguida.
    bool relaunch();
}

#endif // PS2_WIN_DIALOGS_H
