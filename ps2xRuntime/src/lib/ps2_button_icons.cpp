#include "runtime/ps2_button_icons.h"
#include "runtime/ps2_settings.h"

#include "raylib.h"

#include <cstring>
#include <iostream>
#include <map>

namespace
{
#include "button_icons.inc"
}

namespace ps2x::icons
{
    Style style()
    {
        const std::string value = settings::get("input", "button_icons");
        return value == "xbox" ? Style::Xbox : value == "nintendo" ? Style::Nintendo : Style::PlayStation;
    }

    std::string label(const std::string &key)
    {
        struct Names
        {
            const char *xbox, *nintendo;
        };
        static const std::map<std::string, Names> kNames = {
            {"cross", {"A", "B"}},     {"circle", {"B", "A"}}, {"square", {"X", "Y"}}, {"triangle", {"Y", "X"}},
            {"l1", {"LB", "L"}},       {"r1", {"RB", "R"}},    {"l2", {"LT", "ZL"}},   {"r2", {"RT", "ZR"}},
            {"start", {"Menu", "+"}},  {"select", {"View", "-"}},
            {"l3", {"LS", "L (stick)"}}, {"r3", {"RS", "R (stick)"}},
        };
        const Style chosen = style();
        if (chosen == Style::PlayStation)
            return {};
        const auto it = kNames.find(key);
        if (it == kNames.end())
            return {};
        return chosen == Style::Xbox ? it->second.xbox : it->second.nintendo;
    }

    const std::vector<uint64_t> &textures()
    {
        static const std::vector<uint64_t> s_keys = []() {
            std::vector<uint64_t> keys(std::begin(kIconFontKeys), std::end(kIconFontKeys));
            keys.push_back(kIconPadKey);
            return keys;
        }();
        return s_keys;
    }

    std::vector<Patch> patches(Style chosen)
    {
        std::vector<Patch> list;
        if (chosen == Style::PlayStation)
            return list;
        const unsigned char *png = chosen == Style::Xbox ? kIconsXbox : kIconsNintendo;
        const int size = static_cast<int>(chosen == Style::Xbox ? sizeof(kIconsXbox) : sizeof(kIconsNintendo));
        Image atlas = LoadImageFromMemory(".png", png, size);
        if (!atlas.data)
        {
            std::cerr << "[icones] nao consegui ler os desenhos" << std::endl;
            return list;
        }
        ImageFormat(&atlas, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        const uint8_t *pixels = static_cast<const uint8_t *>(atlas.data);
        for (const IconRect &r : kIconRects)
        {
            Patch patch{};
            patch.textureWidth = 256u;
            patch.textureHeight = 512u;
            patch.x = static_cast<uint32_t>(r.x);
            patch.y = static_cast<uint32_t>(r.y);
            patch.w = static_cast<uint32_t>(r.w);
            patch.h = static_cast<uint32_t>(r.h);
            patch.scale = static_cast<uint32_t>(kIconScale);
            patch.clear = r.clear != 0;
            const size_t width = static_cast<size_t>(r.w * kIconScale), height = static_cast<size_t>(r.h * kIconScale);
            patch.rgba.resize(width * height * 4);
            for (size_t y = 0; y < height; ++y)
                std::memcpy(patch.rgba.data() + y * width * 4,
                            pixels + ((static_cast<size_t>(r.atlasY) + y) * static_cast<size_t>(atlas.width) + static_cast<size_t>(r.atlasX)) * 4,
                            width * 4);
            for (const uint64_t key : kIconFontKeys)
            {
                patch.key = key;
                list.push_back(patch);
            }
        }
        UnloadImage(atlas);

        // O controle da tela Opções > Controle: a imagem inteira, menos as primeiras linhas.
        const unsigned char *padPng = chosen == Style::Xbox ? kPadXbox : kPadNintendo;
        const int padSize = static_cast<int>(chosen == Style::Xbox ? sizeof(kPadXbox) : sizeof(kPadNintendo));
        Image pad = LoadImageFromMemory(".png", padPng, padSize);
        const int padHeight = 256 - kIconPadTop;
        if (pad.data)
            ImageFormat(&pad, PIXELFORMAT_UNCOMPRESSED_R8G8B8A8);
        if (pad.data && pad.width == 512 * kIconScale && pad.height == padHeight * kIconScale)
        {
            Patch patch{};
            patch.key = kIconPadKey;
            patch.textureWidth = 512u;
            patch.textureHeight = 256u;
            patch.y = static_cast<uint32_t>(kIconPadTop);
            patch.w = 512u;
            patch.h = static_cast<uint32_t>(padHeight);
            patch.scale = static_cast<uint32_t>(kIconScale);
            patch.clear = true;
            const uint8_t *padPixels = static_cast<const uint8_t *>(pad.data);
            patch.rgba.assign(padPixels, padPixels + static_cast<size_t>(pad.width) * static_cast<size_t>(pad.height) * 4);
            list.push_back(std::move(patch));
        }
        else
            std::cerr << "[icones] nao consegui ler o desenho do controle" << std::endl;
        if (pad.data)
            UnloadImage(pad);
        return list;
    }
}
