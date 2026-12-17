#include <map>
// Game overrides para Ben 10: Protector of Earth (PAL, SLES_549.52).
// Vale so para este build: chave pelo nome do ELF + entry point 0x100008.
// As funcoes da SDK Sony ja sao ligadas aos handlers do runtime na
// recompilacao (config\ben10.toml, general.stubs). Aqui entram apenas os
// ajustes que forem necessarios em tempo de execucao.
#include "runtime/ee_interrupt_wait.h"
#include "game_overrides.h"
#include "ps2_runtime.h"
#include "ps2_runtime_macros.h"
#include "runtime/ee_scheduler.h"
#include "ps2_syscalls.h"
#include "runtime/ps2_hd_video.h"
#include "runtime/ps2_profiler.h"
#include "runtime/ps2_settings.h"
#include "runtime/gs/gs_pgs.h"

#include <algorithm>
#include <array>
#include <utility>
#include <chrono>
#include <thread>
#include <cctype>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

void FUN_0019e2e8_0x19e2e8(uint8_t* rdram, R5900Context* ctx, PS2Runtime *runtime);
namespace
{
    uint32_t readGuestU32(uint8_t *rdram, uint32_t addr)
    {
        uint32_t v = 0;
        std::memcpy(&v, rdram + (addr & 0x01FFFFFFu), sizeof(v));
        return v;
    }

    // ---- Textos traduzidos (pasta mods\) ----
    // Cada texto do jogo e um registro de 6 pares {char* texto, int 0}: ID e os 5 idiomas
    // (En, Fr, De, Es, It), com as 6 strings UTF-8 coladas uma depois da outra na memoria
    // (ver FUN_0016fb90, que le registro[idioma*2]). A cada quadro o runtime varre 1 MB da
    // RAM (a RAM toda em ~0,6 s) procurando registros novos:
    //  - todo ID novo vai para mods\catalogo_textos.tsv (ID <TAB> ingles), para traduzir;
    //  - se o ID esta em mods\ptbr\textos.tsv (ID <TAB> texto), o texto traduzido e escrito
    //    no espaco dos 5 idiomas e os 5 ponteiros passam a apontar para ele (vale para
    //    qualquer idioma escolhido no jogo). PS2X_BEN10_TEXTOS=0 desliga; =<arquivo> usa outro .tsv.
    // Nada e escrito no disco do jogo; so a RAM emulada muda.
    struct TextPatcher
    {
        bool enabled = false;
        std::unordered_map<std::string, std::string> translations;
        std::unordered_set<std::string> cataloged;
        std::filesystem::path catalogPath;
        uint32_t cursor = 0x100000u;
        uint64_t patched = 0;
        uint64_t tooLong = 0;
        // Idioma escolhido no menu F1 ("pt" traduz, "en" deixa o jogo original). Ao voltar para
        // o ingles, os registros trocados recebem de volta os 5 ponteiros originais.
        bool portuguese = true;
        std::filesystem::path texturesEn; // mods/texturas/hd_en (texturas com texto em ingles)
        struct Original
        {
            uint32_t id = 0;
            uint32_t text = 0;
            std::array<uint32_t, 5> langs{};
        };
        std::unordered_map<uint32_t, Original> originals; // endereco do registro -> ponteiros originais
    };
    TextPatcher g_texts;

    std::string unescapeTsv(const std::string &in)
    {
        std::string out;
        for (size_t i = 0; i < in.size(); ++i)
        {
            if (in[i] == '\\' && i + 1 < in.size())
            {
                const char c = in[++i];
                if (c == 'x' && i + 2 < in.size() && std::isxdigit(static_cast<unsigned char>(in[i + 1])) &&
                    std::isxdigit(static_cast<unsigned char>(in[i + 2])))
                {
                    out.push_back(static_cast<char>(std::stoi(in.substr(i + 1, 2), nullptr, 16)));
                    i += 2;
                }
                else
                    out.push_back(c == 'n' ? '\n' : c == 't' ? '\t' : c);
            }
            else if (in[i] != '\r')
                out.push_back(in[i]);
        }
        return out;
    }

    std::string escapeTsv(const std::string &in)
    {
        std::string out;
        for (char c : in)
        {
            if (c == '\\') out += "\\\\";
            else if (c == '\n') out += "\\n";
            else if (c == '\t') out += "\\t";
            else if (c == '\r') continue;
            else if (static_cast<unsigned char>(c) < 0x20u)
            {
                // Bytes de controle (ex.: \x01 = icone do botao) ficam visiveis como \xNN.
                char hex[8];
                std::snprintf(hex, sizeof(hex), "\\x%02X", static_cast<unsigned char>(c));
                out += hex;
            }
            else out.push_back(c);
        }
        return out;
    }

    // A fonte do jogo (feita para En/Fr/De/Es/It) nao tem o til nas vogais nem Â/Ô
    // maiusculos (teste boot190). patchFonts acrescenta a cada fonte: U+2301 til para
    // minuscula, U+2302 til para maiuscula, U+2303 circunflexo para maiuscula (desenhados
    // mais acima na celula) e U+2304/U+2305, que voltam o x de uma minuscula/maiuscula sem
    // desenhar nada. "ã" vira "a" + volta + til: o sinal e desenhado por cima da letra.
    std::string fitToGameFont(std::string text)
    {
        static const std::pair<const char *, const char *> kMissing[] = {
            {"\xC3\xA3", "a\xE2\x8C\x84\xE2\x8C\x81"}, {"\xC3\xB5", "o\xE2\x8C\x84\xE2\x8C\x81"},
            {"\xC3\x83", "A\xE2\x8C\x85\xE2\x8C\x82"}, {"\xC3\x95", "O\xE2\x8C\x85\xE2\x8C\x82"},
            {"\xC3\x82", "A\xE2\x8C\x85\xE2\x8C\x83"}, {"\xC3\x94", "O\xE2\x8C\x85\xE2\x8C\x83"}};
        for (const auto &[from, to] : kMissing)
            for (size_t pos = text.find(from); pos != std::string::npos; pos = text.find(from, pos))
                text.replace(pos, 2, to);
        return text;
    }

    void loadTextFiles()
    {
        const char *env = std::getenv("PS2X_BEN10_TEXTOS");
        if (env && std::string(env) == "0")
            return;
        const std::filesystem::path mods = PS2Runtime::getIoPaths().elfDirectory.parent_path() / "mods";
        std::error_code ec;
        std::filesystem::create_directories(mods, ec);
        g_texts.catalogPath = mods / "catalogo_textos.tsv";
        std::string line;
        {
            std::ifstream in(g_texts.catalogPath, std::ios::binary);
            while (std::getline(in, line))
            {
                const size_t tab = line.find('\t');
                if (tab != std::string::npos && line[0] != '#')
                    g_texts.cataloged.insert(line.substr(0, tab));
            }
        }
        {
            // PS2X_BEN10_TEXTOS=<arquivo> troca o arquivo de traducao (testes).
            const std::filesystem::path file = (env && *env) ? std::filesystem::path(env) : mods / "ptbr" / "textos.tsv";
            std::ifstream in(file, std::ios::binary);
            while (std::getline(in, line))
            {
                if (line.size() >= 3 && static_cast<unsigned char>(line[0]) == 0xEF) // BOM
                    line.erase(0, 3);
                const size_t tab = line.find('\t');
                if (line.empty() || line[0] == '#' || tab == std::string::npos)
                    continue;
                std::string text = fitToGameFont(unescapeTsv(line.substr(tab + 1)));
                if (!text.empty())
                    {
                    std::string key = line.substr(0, tab);
                    if (key[0] == '=')
                        key = unescapeTsv(key);
                    g_texts.translations[key] = std::move(text);
                }
            }
        }
        g_texts.texturesEn = mods / "texturas" / "hd_en";
        g_texts.enabled = true;
        std::fprintf(stderr, "[textos] %zu traducoes, %zu IDs no catalogo (%s)%c", g_texts.translations.size(),
                     g_texts.cataloged.size(), mods.string().c_str(), 10);
    }

    // Comprimento da string em rdram[addr], ou -1 se nao terminar em 2 KB.
    int32_t guestStrLen(const uint8_t *rdram, uint32_t addr)
    {
        constexpr uint32_t kRam = 0x02000000u;
        for (uint32_t n = 0; n < 2048u && addr + n < kRam; ++n)
            if (rdram[addr + n] == 0u)
                return static_cast<int32_t>(n);
        return -1;
    }

    // Os textos traduzidos ficam numa area propria da RAM emulada, 0x20000-0x70000:
    // RAM abaixo do ELF que o jogo nao usa (zerada em todas as copias da RAM ja feitas;
    // o runtime usa 0x80000-0x100000). As strings do jogo sao compartilhadas entre
    // registros (o mesmo "Options" serve a varios IDs e idiomas), entao nunca se
    // escreve por cima delas: so os ponteiros do registro mudam.
    constexpr uint32_t kTextArenaStart = 0x20000u;
    constexpr uint32_t kTextArenaEnd = 0x70000u;

    bool isTextId(const uint8_t *s, int32_t len)
    {
        // Ex.: "Panel-LoadGame-12", "Front End UI-Load Tips-5", "11GrdC-InGame-36" (falas das fases comecam com digito): ..., "-<numero>".
        if (len < 3 || len > 96 || !std::isalnum(s[0]) || !std::isdigit(s[len - 1]))
            return false;
        int32_t i = len - 1;
        while (i > 0 && std::isdigit(s[i]))
            --i;
        if (s[i] != '-')
            return false;
        for (int32_t k = 0; k < i; ++k)
            if (!(std::isalnum(s[k]) || s[k] == ' ' || s[k] == '-' || s[k] == '_' || s[k] == '.'))
                return false;
        return true;
    }

    uint32_t g_arenaNext = kTextArenaStart;

    uint32_t arenaString(uint8_t *rdram, const std::string &text)
    {
        static std::unordered_map<std::string, uint32_t> placed;
        const auto it = placed.find(text);
        if (it != placed.end())
            return it->second;
        const uint32_t size = static_cast<uint32_t>(text.size()) + 1u;
        if (g_arenaNext + size > kTextArenaEnd)
            return 0u;
        const uint32_t addr = g_arenaNext;
        std::memcpy(rdram + addr, text.c_str(), size);
        g_arenaNext = (g_arenaNext + size + 3u) & ~3u;
        placed.emplace(text, addr);
        return addr;
    }

    // Bloco de bytes na area de textos (alinhado em 16).
    uint32_t arenaBytes(uint8_t *rdram, const std::string &bytes)
    {
        const uint32_t addr = (g_arenaNext + 15u) & ~15u;
        const uint32_t size = static_cast<uint32_t>(bytes.size());
        if (addr + size > kTextArenaEnd)
            return 0u;
        std::memcpy(rdram + addr, bytes.data(), size);
        g_arenaNext = addr + size;
        return addr;
    }

    // Fontes do jogo: lista em 0x255598 (proxima em +0x24). Cada fonte: +4 tabela de
    // glifos (ordenada pelo codigo, busca binaria), +8 quantidade, +0x10/+0x14 largura e
    // altura da textura em 1/16 de pixel. Glifo (0x1C bytes): +0 avanco, +8..+0x14
    // u0 v0 u1 v1 (0..1), +0x18 codigo (u16), +0x1A recuo (s16); a letra e desenhada em x
    // e o proximo x = x + (avanco - recuo + espacamento) * escala (ver 0x12DB58).
    // A copia da tabela (com os 3 sinais no fim, codigos acima de todos) fica na area de
    // textos e a fonte passa a apontar para ela.
    struct FontPatch
    {
        uint32_t table = 0;
        uint32_t count = 0;
    };
    std::unordered_map<uint32_t, FontPatch> g_fontPatched; // fonte -> tabela colocada
    std::unordered_map<std::string, uint32_t> g_fontTables; // conteudo -> endereco

    float glyphShift(const char *name, float fallback)
    {
        // PS2X_BEN10_ACENTO="<til minuscula>,<til maiuscula>,<circunflexo maiuscula>" em pixels.
        static float shifts[3] = {-1e9f, 0.0f, 0.0f};
        if (shifts[0] == -1e9f)
        {
            shifts[0] = 8.0f;  // ajustados na tela (boot216)
            shifts[1] = 11.0f;
            shifts[2] = 12.0f;
            if (const char *env = std::getenv("PS2X_BEN10_ACENTO"))
                std::sscanf(env, "%f,%f,%f", &shifts[0], &shifts[1], &shifts[2]);
        }
        const int i = name[0] == 'l' ? 0 : name[0] == 'u' ? 1 : 2;
        return fallback == 0.0f ? shifts[i] : shifts[i];
    }

    void patchFonts(uint8_t *rdram)
    {
        uint32_t font = readGuestU32(rdram, 0x255598u) & 0x01FFFFFFu;
        for (int guard = 0; font && font < 0x02000000u - 0x30u && guard < 16; ++guard)
        {
            const uint32_t table = readGuestU32(rdram, font + 4u) & 0x01FFFFFFu;
            const uint32_t count = readGuestU32(rdram, font + 8u);
            const uint32_t next = readGuestU32(rdram, font + 0x24u) & 0x01FFFFFFu;
            const auto known = g_fontPatched.find(font);
            if (table && count > 0u && count < 1024u &&
                !(known != g_fontPatched.end() && known->second.table == table && known->second.count == count) &&
                table + count * 0x1Cu < 0x02000000u)
            {
                std::string bytes(reinterpret_cast<const char *>(rdram + table), count * 0x1Cu);
                auto glyph = [&](uint16_t code) -> const char *
                {
                    for (uint32_t g = 0; g < count; ++g)
                    {
                        uint16_t c;
                        std::memcpy(&c, bytes.data() + g * 0x1Cu + 0x18u, 2);
                        if (c == code)
                            return bytes.data() + g * 0x1Cu;
                    }
                    return nullptr;
                };
                const char *tilde = glyph(0x7E);
                const char *caret = glyph(0x5E);
                const char *lowerA = glyph(0x61);
                const char *upperA = glyph(0x41);
                const char *space = glyph(0x20);
                uint16_t last = 0;
                std::memcpy(&last, bytes.data() + (count - 1u) * 0x1Cu + 0x18u, 2);
                const float texHeight = static_cast<float>(readGuestU32(rdram, font + 0x14u)) / 16.0f;
                if (tilde && caret && lowerA && upperA && last < 0x2301u && texHeight > 0.0f)
                {
                    std::string extended = bytes;
                    const struct { const char *from; uint16_t code; const char *kind; } marks[] = {
                        {tilde, 0x2301u, "lower"}, {tilde, 0x2302u, "upper"}, {caret, 0x2303u, "caret"}};
                    for (const auto &m : marks)
                    {
                        char e[0x1C];
                        std::memcpy(e, m.from, sizeof(e));
                        // Sobe o sinal: o quadro comeca no topo da linha e v0 e a linha de cima
                        // da celula; cortar as primeiras linhas (v0 maior, quadro mais baixo)
                        // sobe o desenho sem ler fora da celula.
                        const float dv = glyphShift(m.kind, 0.0f) / texHeight;
                        float v0, v1;
                        std::memcpy(&v0, e + 0xC, 4);
                        std::memcpy(&v1, e + 0x14, 4);
                        v0 = std::min(v0 + dv, v1);
                        std::memcpy(e + 0xC, &v0, 4);
                        std::memcpy(e + 0x18, &m.code, 2);
                        extended.append(e, sizeof(e));
                    }
                    // Voltas: avanco liquido = -(avanco da letra - recuo), quadro de largura zero.
                    const struct { const char *letter; uint16_t code; } backs[] = {{lowerA, 0x2304u}, {upperA, 0x2305u}};
                    for (const auto &b : backs)
                    {
                        char e[0x1C];
                        std::memcpy(e, b.letter, sizeof(e));
                        int32_t advance;
                        int16_t bearing;
                        std::memcpy(&advance, e, 4);
                        std::memcpy(&bearing, e + 0x1A, 2);
                        advance = 2 * bearing - advance;
                        std::memcpy(e, &advance, 4);
                        // O quadro desta volta e desenhado (avanco != 0): faz ele ler o meio da
                        // celula vazia do espaco, senao uma fonte ampliada (texturas HD) mostrava
                        // a borda da letra esticada como um risco.
                        if (space)
                        {
                            float su0, su1;
                            std::memcpy(&su0, space + 0x8, 4);
                            std::memcpy(&su1, space + 0x10, 4);
                            const float mid = 0.5f * (su0 + su1);
                            std::memcpy(e + 0x8, &mid, 4);
                            std::memcpy(e + 0x10, &mid, 4);
                            std::memcpy(e + 0xC, space + 0xC, 4);
                            std::memcpy(e + 0x14, space + 0x14, 4);
                        }
                        else
                            std::memcpy(e + 0x10, e + 0x8, 4); // u1 = u0
                        std::memcpy(e + 0x18, &b.code, 2);
                        extended.append(e, sizeof(e));
                    }
                    uint32_t placed = 0;
                    const auto it = g_fontTables.find(extended);
                    if (it != g_fontTables.end())
                        placed = it->second;
                    else if ((placed = arenaBytes(rdram, extended)) != 0u)
                        g_fontTables.emplace(extended, placed);
                    if (placed)
                    {
                        const uint32_t newCount = count + 5u;
                        std::memcpy(rdram + font + 4u, &placed, 4);
                        std::memcpy(rdram + font + 8u, &newCount, 4);
                        g_fontPatched[font] = FontPatch{placed, newCount};
                        std::fprintf(stderr, "[textos] fonte 0x%X: til e circunflexo acrescentados (%u glifos)%c", font,
                                     newCount, 10);
                    }
                }
                else
                {
                    g_fontPatched[font] = FontPatch{table, count};
                }
            }
            font = next;
        }
    }

    // Textura com texto (o logo): em ingles a pasta hd_en vem antes da hd (paraLLEl-GS troca
    // as imagens no proximo VSync).
    void setTextureLanguage(bool portuguese)
    {
        ps2x::pgs::setTextureLanguageDir(portuguese ? std::string() : g_texts.texturesEn.string());
    }

    void restoreEnglish(uint8_t *rdram)
    {
        size_t restored = 0;
        for (const auto &[addr, orig] : g_texts.originals)
        {
            // So devolve se o registro ainda e o mesmo (a fase pode ter sido descarregada).
            if (readGuestU32(rdram, addr) != orig.id)
                continue;
            bool ours = true;
            for (int k = 1; k < 6 && ours; ++k)
                ours = readGuestU32(rdram, addr + 8u * k) == orig.text;
            if (!ours)
                continue;
            for (int k = 1; k < 6; ++k)
                std::memcpy(rdram + addr + 8u * k, &orig.langs[k - 1], 4u);
            ++restored;
        }
        g_texts.originals.clear();
        std::fprintf(stderr, "[textos] idioma: ingles (%zu textos devolvidos)%c", restored, 10);
    }

    void pollLanguage(uint8_t *rdram)
    {
        static int counter = 0;
        static bool first = true;
        // Teste: PS2X_BEN10_IDIOMA_TROCA=<segundo>,<segundo>,... troca o idioma (como o menu F1)
        // nesses segundos desde a abertura. Use um numero par de trocas para o settings.ini
        // voltar ao que era.
        static std::vector<double> flips = []()
        {
            std::vector<double> list;
            if (const char *env = std::getenv("PS2X_BEN10_IDIOMA_TROCA"))
                for (const char *p = env; *p;)
                {
                    list.push_back(std::atof(p));
                    while (*p && *p != ',')
                        ++p;
                    if (*p == ',')
                        ++p;
                }
            return list;
        }();
        static const auto start = std::chrono::steady_clock::now();
        static size_t nextFlip = 0;
        const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
        if (nextFlip < flips.size() && seconds >= flips[nextFlip])
        {
            ++nextFlip;
            {
                const bool en = ps2x::settings::get("language", "language") == "en";
                ps2x::settings::set("language", "language", en ? "pt" : "en");
                std::fprintf(stderr, "[textos] teste: idioma trocado aos %.0f s%c", seconds, 10);
            }
            counter = 24; // aplica ja
        }
        if (!first && (++counter % 25) != 0) // 2x por segundo basta
            return;
        const bool portuguese = ps2x::settings::get("language", "language") != "en";
        if (!first && portuguese == g_texts.portuguese)
            return;
        first = false;
        g_texts.portuguese = portuguese;
        setTextureLanguage(portuguese);
        if (!portuguese)
            restoreEnglish(rdram);
        else
        {
            g_texts.cursor = 0x100000u; // varre a RAM de novo desde o comeco
            std::fprintf(stderr, "[textos] idioma: portugues%c", 10);
        }
    }

    // Um registro de texto em a (6 pares {char*, extra}: ID e os 5 idiomas): cataloga o ID e,
    // em portugues, aponta os 5 idiomas para a traducao.
    // strict: varredura cega da RAM, exige os 5 extras iguais. Nas funcoes que leem o texto
    // (ganchos abaixo) o endereco ja e de um registro, e o extra (audio da fala) pode variar.
    void patchRecord(uint8_t *rdram, uint32_t a, bool strict = true)
    {
        constexpr uint32_t kRamStart = 0x100000u;
        constexpr uint32_t kRamEnd = 0x02000000u;
        if ((a & 3u) != 0u || a < kRamStart || a > kRamEnd - 48u)
            return;
        uint32_t w[12];
        std::memcpy(w, rdram + a, sizeof(w));
        // O ID tem o 2o campo zero; nos 5 idiomas o 2o campo e igual (0 nos menus, ou o
        // mesmo ponteiro de audio nas falas: dicas, provocacoes, legendas das cenas).
        if (w[1] != 0u || (strict && (w[3] != w[5] || w[3] != w[7] || w[3] != w[9] || w[3] != w[11])))
            return;
        const uint32_t p[6] = {w[0], w[2], w[4], w[6], w[8], w[10]};
        bool ok = true;
        for (int k = 0; k < 6 && ok; ++k)
            ok = p[k] >= kRamStart && p[k] < kRamEnd;
        if (!ok)
            return;
        int32_t len[6];
        for (int k = 0; k < 6 && ok; ++k)
        {
            len[k] = guestStrLen(rdram, p[k]);
            ok = len[k] > 0;
        }
        if (!ok || !isTextId(rdram + p[0], len[0]))
            return;
        const std::string id(reinterpret_cast<const char *>(rdram + p[0]), static_cast<size_t>(len[0]));

        if (g_texts.cataloged.insert(id).second)
        {
            const std::string english(reinterpret_cast<const char *>(rdram + p[1]), static_cast<size_t>(len[1]));
            std::ofstream out(g_texts.catalogPath, std::ios::binary | std::ios::app);
            out << id << '\t' << escapeTsv(english) << '\n';
        }

        if (!g_texts.portuguese)
            return;
        auto it = g_texts.translations.find(id);
        if (it == g_texts.translations.end())
        {
            // Chave alternativa "=<texto em ingles>", para textos cujo ID ainda nao foi visto.
            std::string key("=");
            key.append(reinterpret_cast<const char *>(rdram + p[1]), static_cast<size_t>(len[1]));
            it = g_texts.translations.find(key);
            if (it == g_texts.translations.end())
            {
                // Pacote publicado: "~<fnv1a64 do texto em ingles>" no lugar do texto do jogo.
                uint64_t hash = 0xcbf29ce484222325ull;
                for (size_t i = 1; i < key.size(); ++i)
                    hash = (hash ^ static_cast<unsigned char>(key[i])) * 0x100000001b3ull;
                char hashed[24];
                std::snprintf(hashed, sizeof(hashed), "~%016llx", static_cast<unsigned long long>(hash));
                it = g_texts.translations.find(hashed);
                if (it == g_texts.translations.end())
                    return;
            }
        }
        const uint32_t text = arenaString(rdram, it->second);
        if (text == 0u)
        {
            if (g_texts.tooLong++ < 5u)
                std::fprintf(stderr, "[textos] area de textos cheia (%s)%c", id.c_str(), 10);
            return;
        }
        if (p[1] != text)
        {
            TextPatcher::Original &orig = g_texts.originals[a];
            orig.id = p[0];
            orig.text = text;
            for (int k = 1; k < 6; ++k)
                orig.langs[k - 1] = p[k];
        }
        for (int k = 1; k < 6; ++k)
            std::memcpy(rdram + a + 8u * k, &text, 4u);
        if (++g_texts.patched <= 20u || std::getenv("PS2X_BEN10_TEXTOS_LOG"))
            std::fprintf(stderr, "[textos] traduzido %s em 0x%X%c", id.c_str(), a, 10);
    }

    void scanTextRecords(uint8_t *rdram)
    {
        pollLanguage(rdram);
        patchFonts(rdram);
        constexpr uint32_t kRamStart = 0x100000u;
        constexpr uint32_t kRamEnd = 0x02000000u;
        constexpr uint32_t kChunk = 0x100000u;
        const uint32_t begin = g_texts.cursor;
        const uint32_t end = std::min(begin + kChunk, kRamEnd - 48u);
        g_texts.cursor = (end >= kRamEnd - 48u) ? kRamStart : end;

        // Quase nada na RAM e um registro: descarta com uma leitura (ID dentro da RAM e 2o campo
        // zero) e so entao olha os 48 bytes.
        for (uint32_t a = begin; a < end; a += 8u)
        {
            uint64_t first;
            std::memcpy(&first, rdram + a, sizeof(first));
            if (first - kRamStart < kRamEnd - kRamStart)
                patchRecord(rdram, a);
        }
    }

    // Funcoes do jogo que leem registro[idioma] (todas as que usam o idioma em 0x266D70).
    // Varrer a RAM chega tarde para textos carregados e copiados no mesmo instante (dicas,
    // falas): aqui o registro e traduzido antes de a funcao ler o ponteiro.
    constexpr uint32_t kTextReaders[] = {0x16DEF0u, 0x16DF30u, 0x16E2B8u, 0x16E2F8u, 0x16E560u, 0x16E5A0u,
                                         0x16E958u, 0x16EA98u, 0x16EC30u, 0x16ECB0u, 0x16ED18u, 0x16FB90u,
                                         0x16FBF0u, 0x16FC80u, 0x16FD90u, 0x16FDE8u, 0x16FE28u, 0x170C08u,
                                         0x1938C0u, 0x1709F8u};
    PS2Runtime::RecompiledFunction g_textReaderOrig[sizeof(kTextReaders) / sizeof(kTextReaders[0])] = {};
    PS2Runtime::RecompiledFunction g_dialogueOrig = nullptr;

    uint32_t guestRead32(const uint8_t *rdram, uint32_t address)
    {
        address &= 0x1FFFFFFFu;
        if (address > 0x02000000u - 4u || (address & 3u) != 0u)
            return 0u;
        uint32_t v;
        std::memcpy(&v, rdram + address, 4u);
        return v;
    }

    // O registro vem de um argumento: direto, ou num campo +0..+0xC dele.
    void probeTextArgs(uint8_t *rdram, R5900Context *ctx)
    {
        if (!g_texts.enabled)
            return;
        for (int reg : {4, 5, 6, 7})
        {
            const uint32_t v = GPR_U32(ctx, reg) & 0x1FFFFFFFu;
            if (v < 0x100000u || v >= 0x02000000u - 64u || (v & 3u) != 0u)
                continue;
            patchRecord(rdram, v, false);
            for (uint32_t off = 0u; off <= 0xCu; off += 4u)
                patchRecord(rdram, guestRead32(rdram, v + off) & 0x1FFFFFFFu, false);
        }
    }

    template <size_t I>
    void ben10TextReader(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        probeTextArgs(rdram, ctx);
        g_textReaderOrig[I](rdram, ctx, runtime);
    }

    // 0x12D068 (falas com audio): registro = (*(a0+0x38))[t0].
    void ben10DialogueText(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (g_texts.enabled)
        {
            const uint32_t table = guestRead32(rdram, GPR_U32(ctx, 4) + 0x38u);
            const uint32_t index = GPR_U32(ctx, 8);
            if (table && index < 0x10000u)
                patchRecord(rdram, guestRead32(rdram, table + index * 4u) & 0x1FFFFFFFu, false);
        }
        g_dialogueOrig(rdram, ctx, runtime);
    }

    template <size_t... I>
    void hookTextReaders(PS2Runtime &runtime, std::index_sequence<I...>)
    {
        auto one = [&](size_t i, PS2Runtime::RecompiledFunction hook) {
            if ((g_textReaderOrig[i] = runtime.lookupFunction(kTextReaders[i])) != nullptr)
                runtime.replaceFunction(kTextReaders[i], hook);
        };
        (one(I, &ben10TextReader<I>), ...);
        if ((g_dialogueOrig = runtime.lookupFunction(0x12D068u)) != nullptr)
            runtime.replaceFunction(0x12D068u, &ben10DialogueText);
    }

    // 0x12E580: espera o fim do quadro grafico.
    // Original (laco ocupado):
    //   limite = cont(+0xC) + 10
    //   enquanto (flags(+0x8) & 0x10) && cont < limite: repete
    //   se cont >= limite: sceGsSyncPath(0)   (recuperacao por timeout)
    // O flag 0x10 e limpo pelo handler de DMAC (0x12E670) depois que o callback
    // de VSync (0x12E5F8) dispara o envio; o contador e incrementado pelo callback.
    // No runtime o laco ocupado consome ciclos emulados muito devagar (o IOP roda
    // junto), entao cada VSync levava ~1,3 s. Aqui a thread dorme ate o proximo
    // VSync em vez de girar; a logica e a mesma.
    constexpr uint32_t kGsSyncPath = 0x1BF528u;
    void reportHdVideo(uint8_t *rdram);
    PS2Runtime::RecompiledFunction g_origBinkPlay = nullptr;
    bool g_waitActive = false;
    uint32_t g_waitLimit = 0;
    std::chrono::steady_clock::time_point g_waitSince;

    // PS2X_PERF_LOG=1: quantos quadros o JOGO terminou (o shown_fps conta VSyncs que chegaram a
    // tela, entao continua em 50 quando o jogo repete um quadro) e quantos VSyncs cada um levou.
    double g_gameMs = 0.0, g_gameMsWorst = 0.0; // tempo do EE entre duas esperas de quadro
    double g_waitMs = 0.0; // espera pelo quadro anterior (DMA/VU1)
    std::chrono::steady_clock::time_point g_waitLeft;

    void logGameFrame(PS2Runtime *runtime)
    {
        static const bool s_on = std::getenv("PS2X_PERF_LOG") != nullptr;
        if (!s_on)
            return;
        static uint64_t s_last = 0u, s_start = 0u;
        static uint32_t s_took[4] = {}, s_worst = 0u;
        const uint64_t now = runtime->eeScheduler().currentVSyncTick();
        const uint64_t took = now - s_last;
        s_last = now;
        ++s_took[took >= 3u ? 3u : took];
        if (took > s_worst)
            s_worst = static_cast<uint32_t>(took);
        if (now - s_start < 250u)
            return;
        const uint32_t total = s_took[0] + s_took[1] + s_took[2] + s_took[3];
        std::fprintf(stderr, "[jogo] vsync=%llu quadros_fps=%.1f mesmo_vsync=%u em1=%u em2=%u em3mais=%u pior=%u ee_ms=%.1f ee_pior=%.1f espera_ms=%.1f%c",
                     static_cast<unsigned long long>(now), total * 50.0 / static_cast<double>(now - s_start),
                     s_took[0], s_took[1], s_took[2], s_took[3], s_worst, total ? g_gameMs / total : 0.0,
                     g_gameMsWorst, total ? g_waitMs / total : 0.0, 10);
        // O primeiro trecho de 5 s em que a logica do jogo passa de 30 ms com quadros atrasados grava o perfil por 8 s.
        static bool s_profiled = false;
        if (!s_profiled && s_took[3] >= 10u && total >= 75u && g_gameMs / total > 30.0 && now > 1500u &&
            !std::getenv("PS2X_PROFILE") && !std::getenv("PS2X_TURBO_UNTIL"))
        {
            s_profiled = true;
            const auto dir = PS2Runtime::getIoPaths().elfDirectory.parent_path() / "logs";
            const std::string name = "perfil_ee_" + std::to_string(std::time(nullptr));
            std::fprintf(stderr, "[perfil] logica pesada: 8 s em logs/%s.txt%c", name.c_str(), 10);
            ps2StartSamplingProfiler(8.0, (dir / (name + ".txt")).string(), (dir / (name + "_raw.txt")).string());
        }
        g_gameMs = g_gameMsWorst = g_waitMs = 0.0;
        s_start = now;
        s_took[0] = s_took[1] = s_took[2] = s_took[3] = s_worst = 0u;
    }

    // 0x151778: brilho da cena (a0 = estado do renderizador, parametros em +0x4D0..+0x520). Quando
    // os parametros ficam parados por 0,5 s, anota no log e pede a mesma captura do F12.
    PS2Runtime::RecompiledFunction g_origGlow = nullptr;
    void ben10Glow(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        static const bool s_on = std::getenv("PS2X_PERF_LOG") != nullptr;
        if (s_on && ctx->pc == 0x151778u)
        {
            static std::array<float, 21> s_last{};
            static uint64_t s_since = 0u, s_lastShot = 0u;
            static bool s_noted = true;
            static int s_shots = 0;
            const uint64_t tick = runtime->eeScheduler().currentVSyncTick();
            std::array<float, 21> now{};
            std::memcpy(now.data(), rdram + ((GPR_U32(ctx, 4) + 0x4D0u) & 0x1FFFFFFu), sizeof(now));
            if (now != s_last)
            {
                s_last = now;
                s_since = tick;
                s_noted = false;
            }
            else if (!s_noted && tick >= s_since + 25u && s_shots < 8 && (s_shots == 0 || tick >= s_lastShot + 500u) &&
                     (now[1] > 0.001f || now[3] > 0.001f))
            {
                s_noted = true;
                s_lastShot = tick;
                ++s_shots;
                std::fprintf(stderr, "[brilho] vsync=%llu", static_cast<unsigned long long>(tick));
                for (float v : now)
                    std::fprintf(stderr, " %g", v);
                std::fputc(10, stderr);
                ps2x::pgs::g_captureRequested.store(true);
            }
        }
        // The scripts of the strong attacks call ass_SetIBloomWhiteBase with base 0, so the glow lifts the
        // whole picture (+35 on the ground). "Clarao dos golpes = so o que brilha" raises the base: only
        // what is bright glows. The script's own values go back right after the packet is built.
        static std::string s_choice;
        static uint64_t s_read = ~0ull;
        const uint64_t second = runtime->eeScheduler().currentVSyncTick() / 50u;
        if (second != s_read)
        {
            s_read = second;
            s_choice = ps2x::settings::get("video", "bloom");
        }
        if (ctx->pc != 0x151778u || s_choice == "original")
        {
            g_origGlow(rdram, ctx, runtime);
            return;
        }
        constexpr float kBase = 0.2f;
        uint8_t *params = rdram + ((GPR_U32(ctx, 6)) & 0x1FFFFFFu); // base, scale (colour), base, scale (alpha)
        float saved[4], used[4];
        std::memcpy(saved, params, sizeof(saved));
        std::memcpy(used, saved, sizeof(used));
        for (int i = 0; i < 4; i += 2)
            if (used[i] < kBase)
            {
                used[i + 1] *= 1.0f + (kBase - used[i]) / kBase; // white glows as much as before
                used[i] = kBase;
            }
        std::memcpy(params, used, sizeof(used));
        g_origGlow(rdram, ctx, runtime);
        std::memcpy(params, saved, sizeof(saved));
    }

    // PS2X_BEN10_UVDIAG=1: acompanha os quadros 2D (objeto de 0x114 bytes; cantos em +0x88..+0xA4,
    // textura em +0x110) e anota quando as coordenadas de textura saem com lixo.
    PS2Runtime::RecompiledFunction g_origQuadNew = nullptr, g_origQuadTex = nullptr, g_origQuadBuild = nullptr;
    void logQuad(const char *what, uint8_t *rdram, PS2Runtime *runtime, uint32_t quad, uint32_t extra, uint32_t ra)
    {
        std::fprintf(stderr, "[quadro] %s vsync=%llu obj=%x extra=%x ra=%x tex=%x rot=%x tam=%x,%x escala=%x,%x desl=%x,%x ang=%x cantos=", what,
                     static_cast<unsigned long long>(runtime->eeScheduler().currentVSyncTick()), quad, extra, ra,
                     readGuestU32(rdram, quad + 0x110u), readGuestU32(rdram, quad + 0x4Cu), readGuestU32(rdram, quad + 0x30u),
                     readGuestU32(rdram, quad + 0x34u), readGuestU32(rdram, quad + 0x5Cu), readGuestU32(rdram, quad + 0x60u),
                     readGuestU32(rdram, quad + 0x64u), readGuestU32(rdram, quad + 0x68u), readGuestU32(rdram, quad + 0x7Cu));
        for (uint32_t o = 0x88u; o <= 0xA4u; o += 4u)
            std::fprintf(stderr, "%x ", readGuestU32(rdram, quad + o));
        std::fprintf(stderr, "cor=%x%c", readGuestU32(rdram, quad + 0xC0u), 10);
    }
    void ben10QuadNew(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        // PS2X_BEN10_UVDIAG=lixo: suja o objeto antes do construtor, como a memoria reusada depois de
        // uma fase (inteiros de 16 bits negativos, que lidos como float sao NaN).
        static const bool s_dirty = []() { const char *v = std::getenv("PS2X_BEN10_UVDIAG"); return v && std::strcmp(v, "lixo") == 0; }();
        if (ctx->pc == 0x105380u && s_dirty)
            std::memset(rdram + ((GPR_U32(ctx, 4) + 0x5Cu) & 0x1FFFFFFu), 0xFF, 0x84u - 0x5Cu + 4u);
        g_origQuadNew(rdram, ctx, runtime);
    }
    void ben10QuadTex(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (ctx->pc == 0x105FD0u && readGuestU32(rdram, GPR_U32(ctx, 4) + 0x110u) != GPR_U32(ctx, 5))
            logQuad("textura", rdram, runtime, GPR_U32(ctx, 4), GPR_U32(ctx, 5), GPR_U32(ctx, 31));
        g_origQuadTex(rdram, ctx, runtime);
    }
    void ben10QuadBuild(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        if (ctx->pc == 0x106170u)
        {
            const uint32_t quad = GPR_U32(ctx, 4);
            bool bad = false;
            for (uint32_t o = 0x88u; o <= 0xA4u; o += 4u)
                bad = bad || (readGuestU32(rdram, quad + o) & 0x7FFFFFFFu) > 0x42000000u;
            for (uint32_t o : {0x5Cu, 0x60u, 0x64u, 0x68u})
                bad = bad || (readGuestU32(rdram, quad + o) & 0x7FFFFFFFu) > 0x47000000u;
            if (bad)
                logQuad("LIXO", rdram, runtime, quad, 0u, GPR_U32(ctx, 31));
            if (readGuestU32(rdram, quad + 0x110u) == 0u)
                logQuad("SEM_TEXTURA", rdram, runtime, quad, 0u, GPR_U32(ctx, 31));
            g_origQuadBuild(rdram, ctx, runtime);
            for (uint32_t o : {0xC8u, 0xD8u, 0xE8u, 0xF8u})
                if ((readGuestU32(rdram, quad + o) & 0x7FFFFFFFu) > 0x47000000u || (readGuestU32(rdram, quad + o + 4u) & 0x7FFFFFFFu) > 0x47000000u)
                {
                    logQuad("UV_LIXO", rdram, runtime, quad, ctx->pc, GPR_U32(ctx, 31));
                    break;
                }
            return;
        }
        g_origQuadBuild(rdram, ctx, runtime);
    }

    void ben10WaitFrame(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t base = GPR_U32(ctx, 4);
        const uint32_t ra = GPR_U32(ctx, 31);
        if (g_texts.enabled && !g_waitActive)
            scanTextRecords(rdram);
        if (g_origBinkPlay && !g_waitActive)
            reportHdVideo(rdram);
        const uint32_t count = readGuestU32(rdram, base + 0xCu);
        if (!g_waitActive)
        {
            g_waitActive = true;
            g_waitLimit = count + 10u;
            g_waitSince = std::chrono::steady_clock::now();
            if (g_waitLeft != std::chrono::steady_clock::time_point{})
            {
                const double ms = std::chrono::duration<double, std::milli>(g_waitSince - g_waitLeft).count();
                g_gameMs += ms;
                g_gameMsWorst = std::max(g_gameMsWorst, ms);
            }
        }

        // O limite de 10 VSyncs so vale depois de 5 s de tempo real. Com o PC atrasado (shader
        // compilando, turbo), o quadro anterior ainda esta sendo lido pela thread da VIF1 quando
        // os 10 VSyncs passam; seguir em frente reescrevia a lista que o VSync ia enviar e mandava lixo,
        // que chegou a derrubar o driver de video.
        const bool busy = (readGuestU32(rdram, base + 0x8u) & 0x10u) != 0u;
        const bool timedOut = busy && static_cast<int32_t>(count - g_waitLimit) >= 0 &&
                              std::chrono::steady_clock::now() - g_waitSince > std::chrono::seconds(5);
        if (busy && !timedOut)
        {
            // No turbo os VSyncs emulados disparariam aos milhares durante esta espera.
            static const uint64_t s_turboUntil = [] { const char *v = std::getenv("PS2X_TURBO_UNTIL"); return v ? std::strtoull(v, nullptr, 10) : 0ull; }();
            const bool late = static_cast<int32_t>(count - g_waitLimit) >= 0;
            if (late)
                std::this_thread::sleep_for(std::chrono::milliseconds(15));
            if (late || runtime->eeScheduler().currentVSyncTick() < s_turboUntil)
                runtime->eeWaitVSyncTicks(1u, 0x12E580u);
            // Dorme ate a proxima interrupcao e volta a executar esta mesma funcao (a0 e ra ficam
            // preservados no contexto da thread). O handler de DMAC limpa o flag no meio do VSync; dormir ate o
            // VSync seguinte tirava ate 20 ms dos 40 ms do quadro, e toda cena com mais de 20 ms
            // de EE perdia quadros (17-22 por segundo em vez de 25).
            runtime->eeScheduler().waitExternal(EeWaitReason::External, kEeInterruptWaitType, 0u,
                                                [](R5900Context &context) { context.pc = 0x12E580u; });
        }

        g_waitActive = false;
        g_waitLeft = std::chrono::steady_clock::now();
        g_waitMs += std::chrono::duration<double, std::milli>(g_waitLeft - g_waitSince).count();
        logGameFrame(runtime);
        // PS2X_BEN10_EE_EXTRA=ms: gasta esse tempo por quadro depois do VSync 27500, para imitar
        // uma cena pesada em teste.
        static const int s_extra = [] { const char *v = std::getenv("PS2X_BEN10_EE_EXTRA"); return v ? std::atoi(v) : 0; }();
        if (s_extra > 0 && runtime->eeScheduler().currentVSyncTick() > 27500u)
        {
            const auto until = std::chrono::steady_clock::now() + std::chrono::milliseconds(s_extra);
            while (std::chrono::steady_clock::now() < until) {}
        }
        if (timedOut)
        {
            std::fprintf(stderr, "[jogo] quadro preso por 5 s (vsync=%llu), recuperando%c",
                         static_cast<unsigned long long>(runtime->eeScheduler().currentVSyncTick()), 10);
            SET_GPR_U32(ctx, 4, 0u);
            if (PS2Runtime::RecompiledFunction syncPath = runtime->lookupFunction(kGsSyncPath))
            {
                syncPath(rdram, ctx, runtime);
            }
            SET_GPR_U32(ctx, 31, ra);
        }
        ctx->pc = ra; // jr $ra
    }

    // O jogo acha o GAME.WAD com sceCdSearchFile (no EE) e manda o modulo
    // CDARB.IRX (no IOP) ler setores (LSN) a partir dali. Sem imagem de disco
    // o EE inventava LSNs (0x100000+) que o IOP nao conhecia: sceCdRead
    // falhava e o CDARB repetia sem parar. Com a ISO original configurada, os
    // dois lados usam os LSNs reais do DVD (ver findCdImageLsn em
    // Stubs/Helpers/Support.h). A ISO e aberta so para leitura ("rb").
    // Ordem: variavel PS2X_CD_IMAGE, senao a ISO dois niveis acima da pasta do ELF.
    void configureCdImage()
    {
        PS2Runtime::IoPaths paths = PS2Runtime::getIoPaths();
        std::filesystem::path iso;
        if (const char *env = std::getenv("PS2X_CD_IMAGE"))
            iso = env;
        else
            iso = paths.elfDirectory.parent_path().parent_path() /
                  "Ben 10 - Protector of Earth (Europe) (En,Fr,De,Es,It).iso";
        std::error_code ec;
        if (std::filesystem::is_regular_file(iso, ec))
        {
            paths.cdImage = iso;
            PS2Runtime::setIoPaths(paths);
        }
    }

    // Heap do jogo. O crt0 chama SetupThread(stack=-1, 0x10000) e
    // SetupHeap(fim do BSS, -1); no kernel do PS2, com tamanho -1 o heap vai
    // ate a base da pilha da thread (0x2000000 - 0x10000 = 0x1FF0000), e e
    // isso que EndOfHeap devolve. O malloc do jogo (sbrk em 0x1C5570) compara
    // com EndOfHeap. O runtime devolvia 0x1F00000 fixo: o jogo ficava sem
    // memoria logo no inicio, o malloc devolvia NULL e um objeto NULL entrava
    // na lista de objetos (no 0xAC), travando o EE num laco em 0x1D5FA0 com
    // a tela preta. As areas internas do runtime que ficavam em 0x1F00000+
    // (pools de RPC/TLS e pilhas de callback) foram movidas para baixo do ELF.
    constexpr uint32_t kMainStackSize = 0x10000u;
    constexpr uint32_t kHeapEnd = PS2_RAM_SIZE - kMainStackSize; // 0x1FF0000
    constexpr uint32_t kEndOfHeapStub = 0x1C4E80u;

    // Heap proprio do runtime (guestMalloc, usado por exemplo pelo HLE de
    // sceGsExecStoreImage): o SetupHeap do runtime o punha no mesmo inicio do
    // heap do jogo. Na primeira chamada de EndOfHeap (o SetupHeap ja rodou)
    // ele vai para 0xF1000-0x100000, fora da memoria do jogo.
    constexpr uint32_t kRuntimeHeapBase = 0x000F1000u;
    constexpr uint32_t kRuntimeHeapEnd = 0x00100000u;

    void ben10EndOfHeap(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        static bool runtimeHeapMoved = false;
        if (!runtimeHeapMoved && runtime)
        {
            runtimeHeapMoved = true;
            runtime->configureGuestHeap(kRuntimeHeapBase, kRuntimeHeapEnd);
        }
        SET_GPR_U32(ctx, 2, kHeapEnd);
        ctx->pc = GPR_U32(ctx, 31); // jr $ra
    }

    // _sceSifSendCmd (0x1C7978) recebe (cid, modo, pacote, tamanho, origem,
    // destino, tamanhoExtra): um argumento a mais que sceSifSendCmd. Ele e
    // chamado direto por isceSifSendCmd (0x1C7AF0, recompilado). Aqui os
    // argumentos sao deslocados e entregues ao stub de sceSifSendCmd (0x1C7AB0).
    constexpr uint32_t kSifSendCmdInternal = 0x1C7978u;
    constexpr uint32_t kSifSendCmd = 0x1C7AB0u;

    void ben10SifSendCmdInternal(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t ra = GPR_U32(ctx, 31);
        SET_GPR_U32(ctx, 5, GPR_U32(ctx, 6));  // pacote
        SET_GPR_U32(ctx, 6, GPR_U32(ctx, 7));  // tamanho
        SET_GPR_U32(ctx, 7, GPR_U32(ctx, 8));  // origem dos dados extras
        SET_GPR_U32(ctx, 8, GPR_U32(ctx, 9));  // destino (IOP)
        SET_GPR_U32(ctx, 9, GPR_U32(ctx, 10)); // tamanho dos dados extras
        if (PS2Runtime::RecompiledFunction send = runtime->lookupFunction(kSifSendCmd))
            send(rdram, ctx, runtime);
        else
            SET_GPR_U32(ctx, 2, 0u);
        SET_GPR_U32(ctx, 31, ra);
        ctx->pc = ra;
    }

    // sceSifStopModule (0x1CA048) e sceSifUnloadModule (0x1CA250) originais
    // falam com o servidor LOADFILE do IOP (sid 0x80000006), que o runtime
    // nao tem: _lf_bind ficava tentando para sempre (tela preta depois do
    // carregamento, quando o jogo descarrega o driver de streaming).
    // Aqui o pedido vai direto ao IOP emulado (SifStopModule do runtime, que
    // ja libera a imagem do modulo); o unload so confirma.
    constexpr uint32_t kSifStopModule = 0x1CA048u;
    constexpr uint32_t kSifUnloadModule = 0x1CA250u;

    // 0x19E2E8 decide se um objeto visivel esta "todo dentro" (2) ou "cruza a borda" (1)
    // da tela. Com 2 o jogo usa o microprograma VU1 sem recorte; aqui o teste erra para
    // objetos perto da camera (chao), que entao geram triangulos com Z invalido e o
    // Z-buffer bloqueia todo o cenario 3D (tela preta com HUD). Sempre responder 1 faz o
    // jogo usar o programa com recorte, que desenha certo em todos os casos.
    void ben10VisibilityAlwaysClip(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t ra = GPR_U32(ctx, 31);
        FUN_0019e2e8_0x19e2e8(rdram, ctx, runtime);
        if (GPR_U32(ctx, 2) == 2u)
            SET_GPR_U32(ctx, 2, 1u);
        ctx->pc = ra;
    }

    void ben10SifStopModule(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t ra = GPR_U32(ctx, 31);
        ps2_syscalls::SifStopModule(rdram, ctx, runtime);
        ctx->pc = ra;
    }

    void ben10SifUnloadModule(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)rdram;
        (void)runtime;
        SET_GPR_U32(ctx, 2, GPR_U32(ctx, 4)); // devolve o id do modulo (sucesso)
        ctx->pc = GPR_U32(ctx, 31);
    }

    // Diagnostico opcional (variavel de ambiente PS2X_BEN10_DIAG=1): a cada
    // ~5 s (300 chamadas do callback de VSync 0x12E5F8) mostra as threads do
    // EE, com PC/RA e enderecos de codigo encontrados na pilha.
    constexpr uint32_t kVSyncCallback = 0x12E5F8u;
    PS2Runtime::RecompiledFunction g_origVSyncCallback = nullptr;

    void ben10DiagVSyncCallback(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        static uint64_t calls = 0;
        if ((++calls % 300u) == 0u)
        {
            const EeKernelSnapshot snap = runtime->eeScheduler().snapshot();
            std::fprintf(stderr, "[ben10-diag] vsyncCb=%llu running=%d\n", (unsigned long long)calls, snap.runningThreadId);
            for (const EeThreadSnapshot &t : snap.threads)
            {
                std::fprintf(stderr, "  t%d prio=%d status=%d wait=%d waitId=%d pc=0x%x ra=0x%x sp=0x%x stack:", t.id,
                             t.currentPriority, (int)t.status, (int)t.waitReason, t.waitId, t.pc, t.ra, t.sp);
                for (uint32_t o = 0, shown = 0; o < 0x600u && shown < 16u && t.sp != 0u; o += 4u)
                {
                    const uint32_t v = readGuestU32(rdram, t.sp + o);
                    if (v >= 0x100008u && v < 0x255528u && (v & 3u) == 0u)
                    {
                        std::fprintf(stderr, " %x", v);
                        ++shown;
                    }
                }
                std::fprintf(stderr, "\n");
            }
            for (const std::string &line : runtime->iopDebugSnapshot().diagnostics)
                if (line.rfind("iop t", 0) == 0)
                    std::fprintf(stderr, "  %s%c", line.c_str(), 10);
            for (const EeSemaphoreSnapshot &s : snap.semaphores)
                if (s.waiters)
                    std::fprintf(stderr, "  sema%d count=%d waiters=%u\n", s.id, s.count, s.waiters);
        }
        g_origVSyncCallback(rdram, ctx, runtime);
    }

    // 0x2056C0: printf de depuracao do jogo (vazio no build final). Com PS2X_BEN10_PRINTF
    // as mensagens (ex.: "CBinkPlayer::Play(%s)") saem no stderr como [game].
    std::string readGuestString(uint8_t *rdram, uint32_t addr)
    {
        std::string out;
        for (uint32_t i = 0; i < 512u && addr != 0u; ++i)
        {
            const char c = static_cast<char>(rdram[(addr + i) & 0x01FFFFFFu]);
            if (c == 0)
                break;
            out.push_back(c);
        }
        return out;
    }

    void ben10DebugPrintf(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        (void)runtime;
        const std::string fmt = readGuestString(rdram, GPR_U32(ctx, 4));
        static const int kArgRegs[7] = {5, 6, 7, 8, 9, 10, 11};
        int argIndex = 0;
        std::string out;
        for (size_t i = 0; i < fmt.size(); ++i)
        {
            if (fmt[i] != '%' || i + 1 >= fmt.size())
            {
                out.push_back(fmt[i]);
                continue;
            }
            size_t j = i + 1;
            while (j < fmt.size() && std::strchr("-+ #0123456789.lh", fmt[j]))
                ++j;
            if (j >= fmt.size())
                break;
            const char conv = fmt[j];
            const uint32_t arg = argIndex < 7 ? GPR_U32(ctx, kArgRegs[argIndex]) : 0u;
            char buf[64];
            switch (conv)
            {
            case '%': out.push_back('%'); break;
            case 's': out += readGuestString(rdram, arg); ++argIndex; break;
            case 'd': case 'i': std::snprintf(buf, sizeof(buf), "%d", static_cast<int32_t>(arg)); out += buf; ++argIndex; break;
            case 'u': std::snprintf(buf, sizeof(buf), "%u", arg); out += buf; ++argIndex; break;
            case 'x': case 'X': case 'p': std::snprintf(buf, sizeof(buf), "%x", arg); out += buf; ++argIndex; break;
            case 'c': out.push_back(static_cast<char>(arg)); ++argIndex; break;
            case 'f': case 'g': out += "<f>"; break;
            default: out.append(fmt, i, j - i + 1); break;
            }
            i = j;
        }
        while (!out.empty() && (out.back() == 10 || out.back() == 13))
            out.pop_back();
        std::fprintf(stderr, "[game] %s%c", out.c_str(), 10);
        ctx->pc = GPR_U32(ctx, 31);
    }

    // Videos em HD: CBinkPlayer::Play (0x118508) recebe o nome sem ".BIK" em a0 e guarda o
    // BINK* aberto em 0x21E148 (zero quando nao ha video). Do BINK* vem a largura [0], a
    // altura [1], o total de quadros [2] e o quadro atual [3]. O runtime desenha o quadro
    // correspondente do arquivo de mods/videos/hd por cima; o jogo continua tocando o
    // original (som, tempo, pular).
    char g_binkName[64] = {};
    uint32_t g_binkReported = 0xFFFFFFFFu;
    uint32_t g_binkFrameReported = 0;
    void ben10BinkPlay(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t name = GPR_U32(ctx, 4) & 0x01FFFFFFu;
        size_t n = 0;
        while (n + 1 < sizeof(g_binkName) && name + n < 0x02000000u && rdram[name + n] != 0)
        {
            g_binkName[n] = static_cast<char>(rdram[name + n]);
            ++n;
        }
        g_binkName[n] = 0;
        g_origBinkPlay(rdram, ctx, runtime);
    }

    void reportHdVideo(uint8_t *rdram)
    {
        const uint32_t bink = readGuestU32(rdram, 0x21E148u) & 0x01FFFFFFu;
        const uint32_t frame = bink ? readGuestU32(rdram, bink + 0xCu) : 0u;
        if (bink == g_binkReported && frame == g_binkFrameReported)
            return;
        g_binkReported = bink;
        g_binkFrameReported = frame;
        ps2x::hdvideo::report(bink && g_binkName[0] ? g_binkName : nullptr, frame,
                              bink ? readGuestU32(rdram, bink + 0x8u) : 0u);
    }

    // 0x1B3840: relogio do Bink em ms (RAD). O original le o registrador Count do COP0,
    // que o runtime nao avanca: o tempo do Bink ficava parado, BinkWait nunca liberava
    // o quadro e todo quadro era "Dropped Frame" (video preto). Aqui o Count vem do
    // relogio do EE (preso ao tempo real), com a mesma conta e a mesma volta de 32 bits.
    void ben10BinkTimeMs(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint32_t count = static_cast<uint32_t>(runtime->eeScheduler().eeCycleCount());
        ctx->cop0_count = count;
        const uint32_t lastCount = readGuestU32(rdram, 0x271A40u);
        uint32_t wrapMs = readGuestU32(rdram, 0x271A44u);
        if (count < lastCount)
        {
            wrapMs += 0x38E4u;
            std::memcpy(rdram + 0x271A44u, &wrapMs, sizeof(wrapMs));
        }
        std::memcpy(rdram + 0x271A40u, &count, sizeof(count));
        SET_GPR_U32(ctx, 2, count / 0x48000u + wrapMs);
        if (g_origBinkPlay)
            reportHdVideo(rdram);
        ctx->pc = GPR_U32(ctx, 31);
    }

    // Diagnostico: PS2X_BEN10_SKINDIAG=<vsync> imprime, nas chamadas da pele animada (0x15F1A0)
    // daquele VSync, a lista de ossos do 1o bloco, as matrizes desses ossos e os 1os vertices.
    PS2Runtime::RecompiledFunction g_origSkin = nullptr;
    uint64_t g_skinDiagVsync = 0;
    void ben10SkinDiag(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        const uint64_t t = runtime->memory().gs().vsyncTick.load(std::memory_order_relaxed);
        static int s_skinCalls = 0;
        if (t >= g_skinDiagVsync && t < g_skinDiagVsync + 3u && s_skinCalls++ < 12)
        {
            const uint32_t a0 = GPR_U32(ctx, 4), a1 = GPR_U32(ctx, 5), a2 = GPR_U32(ctx, 6);
            auto rd = [&](uint32_t a) { return readGuestU32(rdram, a & 0x01FFFFFFu); };
            auto rf = [&](uint32_t a) { uint32_t u = rd(a); float f; std::memcpy(&f, &u, 4); return f; };
            const uint32_t chunks = rd(a0 + 4u), list = rd(a0 + 8u);
            std::fprintf(stderr, "[skin] t=%llu a0=%08x a1=%08x a2=%08x chunks=%u list=%08x%c",
                         static_cast<unsigned long long>(t), a0, a1, a2, chunks, list, 10);
            for (uint32_t c = 0; c < chunks && c < 2u; ++c)
            {
                const uint32_t e = list + c * 16u;
                const uint32_t nb = rd(e), bl = rd(e + 4u), va = rd(e + 8u), vc = rd(e + 12u);
                std::fprintf(stderr, "[skin]  chunk%u bones=%u idxptr=%08x verts=%08x n=%u%c", c, nb, bl, va, vc, 10);
                for (uint32_t b = 0; b < nb && b < 8u; ++b)
                {
                    const int16_t idx = static_cast<int16_t>(rd((bl + b * 2u) & ~3u) >> (((bl + b * 2u) & 2u) * 8u));
                    const uint32_t m = a2 + static_cast<uint32_t>(idx) * 0x40u;
                    std::fprintf(stderr, "[skin]   bone[%u]=%d m=", b, idx);
                    for (uint32_t k = 0; k < 16u; ++k)
                        std::fprintf(stderr, "%g%c", rf(m + k * 4u), k == 15u ? 10 : ',');
                }
                for (uint32_t v = 0; v < vc && v < 4u; ++v)
                {
                    const uint32_t q = va + v * 32u;
                    std::fprintf(stderr, "[skin]   v%u pos=%g,%g,%g w=%08x half=", v, rf(q), rf(q + 4u), rf(q + 8u), rd(q + 12u));
                    for (uint32_t k = 0; k < 4u; ++k)
                        std::fprintf(stderr, "%08x%c", rd(q + 16u + k * 4u), k == 3u ? 10 : ' ');
                }
                const uint32_t last = va + vc * 32u;
                std::fprintf(stderr, "[skin]   init vi1=%08x vi2=%04x vi3=%04x%c", rd(last - 0x14u),
                             rd((last - 10u) & ~3u) >> (((last - 10u) & 2u) * 8u) & 0xFFFFu,
                             rd((last - 2u) & ~3u) >> (((last - 2u) & 2u) * 8u) & 0xFFFFu, 10);
            }
        }
        const uint32_t sa1 = GPR_U32(ctx, 5) & 0x01FFFFFFu;
        const bool dumpAfter = t >= g_skinDiagVsync && t < g_skinDiagVsync + 3u && s_skinCalls <= 12;
        g_origSkin(rdram, ctx, runtime);
        if (dumpAfter)
        {
            auto rf = [&](uint32_t a) { uint32_t u = readGuestU32(rdram, a); float f; std::memcpy(&f, &u, 4); return f; };
            std::fprintf(stderr, "[skin]  depois a1+418: %g,%g,%g | %g,%g,%g%c", rf(sa1 + 0x418u), rf(sa1 + 0x41Cu),
                         rf(sa1 + 0x420u), rf(sa1 + 0x424u), rf(sa1 + 0x428u), rf(sa1 + 0x42Cu), 10);
        }
    }

    // Diagnostico: PS2X_BEN10_STUB=0x159B80,... troca funcoes por um retorno vazio
    // (v0 = 0), para isolar quem desenha o que.
    void ben10StubReturn(uint8_t *, R5900Context *ctx, PS2Runtime *)
    {
        SET_GPR_U32(ctx, 2, 0u);
        ctx->pc = GPR_U32(ctx, 31);
    }

    void applyStubList(PS2Runtime &runtime)
    {
        const char *env = std::getenv("PS2X_BEN10_STUB");
        if (env == nullptr)
            return;
        std::string list(env);
        size_t pos = 0;
        while (pos < list.size())
        {
            size_t end = list.find(',', pos);
            if (end == std::string::npos)
                end = list.size();
            const std::string item = list.substr(pos, end - pos);
            pos = end + 1;
            if (item.empty())
                continue;
            const uint32_t addr = static_cast<uint32_t>(std::strtoul(item.c_str(), nullptr, 0));
            runtime.replaceFunction(addr, &ben10StubReturn);
            std::fprintf(stderr, "[ben10] stub 0x%X%c", addr, 10);
        }
    }

    // ass_Print*: mensagens dos roteiros das fases (ex.: "Tier is: 2", "Waiting for drapes"), mudas no
    // build final. A1 aponta para o argumento. Com PS2X_PERF_LOG saem como [roteiro]; a mesma linha so
    // repete depois de 10 s.
    std::string g_scriptLine;

    void ben10ScriptPrint(uint8_t *rdram, R5900Context *ctx, PS2Runtime *runtime)
    {
        uint32_t arg[3] = {};
        for (int i = 0; i < 3; ++i)
            std::memcpy(&arg[i], rdram + ((GPR_U32(ctx, 5) + 4u * i) & 0x1FFFFFFu), 4);
        char text[160] = {};
        switch (ctx->pc)
        {
        case 0x183360u: g_scriptLine.clear(); break;
        case 0x183480u: g_scriptLine += readGuestString(rdram, arg[0]); break;
        case 0x1833D8u: std::snprintf(text, sizeof(text), "%g", std::bit_cast<float>(arg[0])); break;
        case 0x183438u: std::snprintf(text, sizeof(text), "%d", static_cast<int>(arg[0])); break;
        case 0x1834C8u: std::snprintf(text, sizeof(text), "%s", arg[0] ? "true" : "false"); break;
        case 0x1839A0u:
            std::snprintf(text, sizeof(text), "(%g %g %g)", std::bit_cast<float>(arg[0]), std::bit_cast<float>(arg[1]), std::bit_cast<float>(arg[2]));
            break;
        case 0x1836B8u:
        {
            // Referencia de entidade: tabela em *0x222694, entrada {id, ponteiro}; nome em (+0x1E8)->(+4).
            const auto rd = [&](uint32_t at) { uint32_t v; std::memcpy(&v, rdram + (at & 0x1FFFFFFu), 4); return v; };
            const uint32_t slot = rd(0x222694u) + (arg[0] & 0x1FFu) * 8u;
            const uint32_t obj = rd(slot) == arg[0] ? rd(slot + 4u) : 0u;
            if (obj)
                std::snprintf(text, sizeof(text), "<%s %.1f %.1f %.1f>", readGuestString(rdram, rd(rd(obj + 0x1E8u) + 4u)).c_str(),
                              std::bit_cast<float>(rd(obj + 0x1A0u)), std::bit_cast<float>(rd(obj + 0x1A4u)), std::bit_cast<float>(rd(obj + 0x1A8u)));
            else
                std::snprintf(text, sizeof(text), "<nada>");
            break;
        }
        case 0x183370u:
        {
            static std::map<std::string, uint64_t> s_seen;
            const uint64_t now = runtime->eeScheduler().currentVSyncTick();
            if (s_seen.size() > 2000u)
                s_seen.clear();
            uint64_t &last = s_seen[g_scriptLine];
            if (!g_scriptLine.empty() && (last == 0u || now - last > 500u))
            {
                last = now;
                std::fprintf(stderr, "[roteiro] vsync=%llu %s%c", static_cast<unsigned long long>(now), g_scriptLine.c_str(), 10);
            }
            g_scriptLine.clear();
            break;
        }
        }
        if (g_scriptLine.size() < 400u)
            g_scriptLine += text;
        ctx->pc = GPR_U32(ctx, 31);
    }

    // Widescreen nativo: o jogo tem modo 16:9 anamorfico (HUD, menus e videos Bink
    // incluidos) e o liga quando a configuracao do console diz 16:9. 0x1CC3B8 le essa
    // configuracao (0 = 4:3, 1 = tela cheia, 2 = 16:9; ver 0x142E90/ass_GetConsoleWidescreen).
    // Com PS2X_WIDESCREEN=16:9 (menu F1 > Video > Proporcao) ela passa a responder 16:9 e
    // o runtime mostra a imagem esticada para 16:9.
    void ben10ScreenAspect169(uint8_t *, R5900Context *ctx, PS2Runtime *)
    {
        SET_GPR_U32(ctx, 2, 2u);
        ctx->pc = GPR_U32(ctx, 31);
    }

    void applyBen10ProtectorOfEarthPal(PS2Runtime &runtime)
    {
        runtime.replaceFunction(0x1B3840u, &ben10BinkTimeMs);
        if ((g_origBinkPlay = runtime.lookupFunction(0x118508u)) != nullptr)
            runtime.replaceFunction(0x118508u, &ben10BinkPlay);
        if (std::getenv("PS2X_BEN10_PRINTF") != nullptr)
            runtime.replaceFunction(0x2056C0u, &ben10DebugPrintf);
        if (std::getenv("PS2X_PERF_LOG") != nullptr)
            for (uint32_t at : {0x183360u, 0x183370u, 0x183480u, 0x1833D8u, 0x183438u, 0x1834C8u, 0x1836B8u, 0x1839A0u})
                runtime.replaceFunction(at, &ben10ScriptPrint);
        if (std::getenv("PS2X_BEN10_DIAG") != nullptr &&
            (g_origVSyncCallback = runtime.lookupFunction(kVSyncCallback)) != nullptr)
            runtime.replaceFunction(kVSyncCallback, &ben10DiagVSyncCallback);
        configureCdImage();
        loadTextFiles();
        if (g_texts.enabled)
            hookTextReaders(runtime, std::make_index_sequence<sizeof(kTextReaders) / sizeof(kTextReaders[0])>{});
        // Pilhas dos callbacks (VSync, interrupcoes, RPC) em 0x80000-0xC0000:
        // RAM de usuario abaixo do ELF (0x100000) que o jogo nao usa.
        runtime.setAsyncCallbackStackRegion(0x00080000u, 0x000C0000u);
        runtime.replaceFunction(kEndOfHeapStub, &ben10EndOfHeap);
        runtime.replaceFunction(0x12E580u, &ben10WaitFrame);
        if ((g_origGlow = runtime.lookupFunction(0x151778u)) != nullptr)
            runtime.replaceFunction(0x151778u, &ben10Glow);
        if (std::getenv("PS2X_BEN10_UVDIAG") != nullptr)
        {
            g_origQuadNew = runtime.lookupFunction(0x105380u);
            g_origQuadTex = runtime.lookupFunction(0x105FD0u);
            g_origQuadBuild = runtime.lookupFunction(0x106170u);
            runtime.replaceFunction(0x105380u, &ben10QuadNew);
            runtime.replaceFunction(0x105FD0u, &ben10QuadTex);
            runtime.replaceFunction(0x106170u, &ben10QuadBuild);
        }
        runtime.replaceFunction(kSifSendCmdInternal, &ben10SifSendCmdInternal);
        runtime.replaceFunction(kSifStopModule, &ben10SifStopModule);
        runtime.replaceFunction(kSifUnloadModule, &ben10SifUnloadModule);
        runtime.replaceFunction(0x19E2E8u, &ben10VisibilityAlwaysClip);
        applyStubList(runtime);
        if (const char *ws = std::getenv("PS2X_WIDESCREEN"))
        {
            if (std::strncmp(ws, "16:9", 4) == 0 || std::strncmp(ws, "21:9", 4) == 0)
            {
                runtime.replaceFunction(0x1CC3B8u, &ben10ScreenAspect169);
                std::fprintf(stderr, "[ben10] widescreen 16:9 nativo do jogo ligado%c", 10);
            }
        }
        if (const char *v = std::getenv("PS2X_BEN10_SKINDIAG"))
        {
            g_skinDiagVsync = std::strtoull(v, nullptr, 10);
            if ((g_origSkin = runtime.lookupFunction(0x15F1A0u)) != nullptr)
            {
                runtime.replaceFunction(0x15F1A0u, &ben10SkinDiag);
                std::fprintf(stderr, "[skin] diag ligado%c", 10);
            }
        }
    }
}

PS2_REGISTER_GAME_OVERRIDE("Ben 10 Protector of Earth (PAL)", "SLES_549.52", 0x00100008u, 0u,
                           &applyBen10ProtectorOfEarthPal)
