#include "ps2_cd_overlay.h"

#include "ps2_runtime.h"
#include "runtime/ps2_update.h"

#include <algorithm>
#include <cstdlib>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <sstream>
#include <string>
#include <vector>

namespace ps2x::cdoverlay
{
    namespace
    {
        constexpr uint64_t kSector = 2048u;

        struct Entry
        {
            uint64_t start = 0; // byte offset on the disc
            std::vector<uint8_t> bytes;
            // Opcional (3a coluna "fluxo:<A>-<B>"): so vale fora da carga do arquivo.
            // Uma leitura que toca o setor A comeca a carga; uma que chega ao setor B a termina.
            // Serve para setores que o jogo le duas vezes: como dados compactados ao carregar
            // e depois como audio em streaming.
            bool streamOnly = false;
            uint64_t loadStart = 0;
            uint64_t loadEnd = 0;
            bool loading = false;
        };

        std::vector<Entry> g_entries;

        void load()
        {
            g_entries.clear();
            if (const char *env = std::getenv("PS2X_CD_OVERLAY"); env && env[0] == '0')
                return;
            const std::filesystem::path dir =
                PS2Runtime::getIoPaths().elfDirectory.parent_path() / "mods" / "disco";
            std::ifstream list(dir / "substituicoes.tsv");
            if (!list)
                return;
            std::string line;
            while (std::getline(list, line))
            {
                if (!line.empty() && line.back() == '\r')
                    line.pop_back();
                if (line.empty() || line[0] == '#')
                    continue;
                const size_t tab = line.find('\t');
                if (tab == std::string::npos)
                    continue;
                const uint64_t lsn = std::strtoull(line.substr(0, tab).c_str(), nullptr, 10);
                std::string name = line.substr(tab + 1);
                std::string extra;
                if (const size_t tab2 = name.find('\t'); tab2 != std::string::npos)
                {
                    extra = name.substr(tab2 + 1);
                    name.resize(tab2);
                }
                const std::filesystem::path file = dir / std::filesystem::u8path(name);
                std::ifstream in(file, std::ios::binary);
                if (!in)
                {
                    std::cerr << "[cd-overlay] nao abriu " << file.string() << std::endl;
                    continue;
                }
                Entry entry;
                entry.start = lsn * kSector;
                if (extra.rfind("fluxo:", 0) == 0)
                {
                    const size_t dash = extra.find('-');
                    if (dash != std::string::npos)
                    {
                        entry.streamOnly = true;
                        entry.loadStart = std::strtoull(extra.substr(6, dash - 6).c_str(), nullptr, 10);
                        entry.loadEnd = std::strtoull(extra.substr(dash + 1).c_str(), nullptr, 10);
                    }
                }
                entry.bytes.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
                std::cerr << "[cd-overlay] LSN " << lsn << " <- " << file.filename().string()
                          << " (" << entry.bytes.size() << " bytes)" << std::endl;
                g_entries.push_back(std::move(entry));
            }
        }
    }

    void apply(uint32_t lsn, uint8_t *data, size_t size)
    {
        static const bool trace = std::getenv("PS2X_CD_OVERLAY_TRACE") != nullptr;
        if (trace)
            std::cerr << "[cd-overlay:read] lsn=" << lsn << " bytes=" << size << std::endl;
        if (!data || size == 0)
            return;
        // mods/disco e a abertura dublada: so em portugues (a troca de idioma vale na proxima leitura).
        if (!ps2x::update::musicWanted())
            return;
        const uint64_t begin = static_cast<uint64_t>(lsn) * kSector;
        const uint64_t end = begin + size;
        static std::mutex stateMutex;
        std::lock_guard<std::mutex> lock(stateMutex);
        // Le a lista na primeira vez e de novo quando o download da musica termina.
        static bool loaded = false;
        static unsigned generation = 0;
        if (const unsigned current = ps2x::update::musicGeneration(); !loaded || current != generation)
        {
            loaded = true;
            generation = current;
            load();
        }
        const uint64_t firstSector = lsn;
        const uint64_t lastSector = lsn + (size + kSector - 1) / kSector - 1;
        for (Entry &entry : g_entries)
        {
            if (entry.streamOnly)
            {
                if (firstSector <= entry.loadStart && entry.loadStart <= lastSector)
                    entry.loading = true;
                if (entry.loading && lastSector >= entry.loadEnd)
                {
                    entry.loading = false;
                    continue; // esta leitura ainda e parte da carga
                }
                if (entry.loading)
                    continue;
            }
            const uint64_t eBegin = entry.start;
            const uint64_t eEnd = entry.start + entry.bytes.size();
            const uint64_t lo = std::max(begin, eBegin);
            const uint64_t hi = std::min(end, eEnd);
            if (lo >= hi)
                continue;
            std::memcpy(data + (lo - begin), entry.bytes.data() + (lo - eBegin), static_cast<size_t>(hi - lo));
        }
    }
}
