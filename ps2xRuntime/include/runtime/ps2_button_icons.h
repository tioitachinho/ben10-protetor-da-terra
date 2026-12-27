#ifndef PS2_BUTTON_ICONS_H
#define PS2_BUTTON_ICONS_H

#include <cstdint>
#include <string>
#include <vector>

// Ícones dos botões mostrados pelo jogo e pelos menus do port: PlayStation, Xbox ou Nintendo
// (Configurações > Controles). Só muda o desenho; o mapa dos botões continua o mesmo, e cada
// ícone segue a posição do botão no controle (a cruz, embaixo, é A no Xbox e B no Nintendo).
namespace ps2x::icons
{
    enum class Style
    {
        PlayStation, // os ícones do próprio jogo (ou os do pacote HD)
        Xbox,
        Nintendo,
    };
    Style style();

    // O nome do botão no estilo escolhido: "cross" -> "A". Vazio no PlayStation e nos botões que
    // não mudam (direcional). key: as chaves de settings::padButtons().
    std::string label(const std::string &key);

    // Um desenho para colar sobre a textura <key> do jogo (paraLLEl-GS, TextureReplacement::Patch).
    struct Patch
    {
        uint64_t key;
        uint32_t textureWidth, textureHeight;
        uint32_t x, y, w, h; // em texels da textura original
        uint32_t scale;
        bool clear;          // apaga o que havia antes de colar
        std::vector<uint8_t> rgba;
    };
    // As texturas do jogo que têm ícones de botão.
    const std::vector<uint64_t> &textures();
    std::vector<Patch> patches(Style style);
}

#endif
