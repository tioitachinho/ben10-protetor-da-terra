#include "ps2_iso_extract.h"
#include "ps2_omni_ui.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <cstring>
#include <fstream>
#include <iostream>
#include <mutex>
#include <thread>
#include <vector>

namespace ps2x::iso
{
    namespace
    {
        constexpr uint32_t kSector = 2048;

        struct Entry
        {
            std::string path; // relativo, com '/'
            uint32_t lba = 0;
            uint32_t size = 0;
            bool directory = false;
        };

        uint32_t le32(const unsigned char *p)
        {
            return static_cast<uint32_t>(p[0]) | (static_cast<uint32_t>(p[1]) << 8) | (static_cast<uint32_t>(p[2]) << 16) |
                   (static_cast<uint32_t>(p[3]) << 24);
        }

        bool readAt(std::ifstream &in, uint64_t offset, void *data, size_t size)
        {
            in.clear();
            in.seekg(static_cast<std::streamoff>(offset));
            in.read(static_cast<char *>(data), static_cast<std::streamsize>(size));
            return static_cast<size_t>(in.gcount()) == size;
        }

        // Lista os arquivos de um diretório (recursivo). depth protege de laços em ISOs quebradas.
        bool listDirectory(std::ifstream &in, uint32_t lba, uint32_t size, const std::string &prefix, std::vector<Entry> &out,
                           int depth)
        {
            if (depth > 16 || size > 64u * 1024u * 1024u)
                return false;
            std::vector<unsigned char> data(size);
            if (!readAt(in, static_cast<uint64_t>(lba) * kSector, data.data(), size))
                return false;
            uint32_t offset = 0;
            while (offset < size)
            {
                const unsigned char length = data[offset];
                if (length == 0)
                {
                    // Resto do setor vazio: vai para o próximo.
                    offset = (offset / kSector + 1) * kSector;
                    continue;
                }
                if (offset + length > size || length < 34)
                    break;
                const unsigned char *record = &data[offset];
                const uint32_t extent = le32(record + 2);
                const uint32_t bytes = le32(record + 10);
                const bool isDirectory = (record[25] & 0x02) != 0;
                const unsigned char nameLength = record[32];
                std::string name(reinterpret_cast<const char *>(record + 33), nameLength);
                offset += length;
                if (nameLength == 1 && (name[0] == '\0' || name[0] == '\1'))
                    continue; // . e ..
                if (const size_t semicolon = name.find(';'); semicolon != std::string::npos)
                    name.resize(semicolon);
                if (!name.empty() && name.back() == '.')
                    name.pop_back();
                if (name.empty() || name.find("..") != std::string::npos || name.find('/') != std::string::npos ||
                    name.find('\\') != std::string::npos || name.find(':') != std::string::npos)
                    continue; // nome que poderia sair da pasta de destino
                Entry entry{prefix + name, extent, bytes, isDirectory};
                out.push_back(entry);
                if (isDirectory && !listDirectory(in, extent, bytes, entry.path + "/", out, depth + 1))
                    return false;
            }
            return true;
        }

        bool listIso(const std::filesystem::path &iso, std::vector<Entry> &entries, std::string &volume)
        {
            std::ifstream in(iso, std::ios::binary);
            if (!in)
                return false;
            unsigned char pvd[kSector];
            if (!readAt(in, 16ull * kSector, pvd, kSector) || pvd[0] != 1 || std::memcmp(pvd + 1, "CD001", 5) != 0)
                return false;
            volume.assign(reinterpret_cast<const char *>(pvd + 40), 32);
            while (!volume.empty() && volume.back() == ' ')
                volume.pop_back();
            const unsigned char *root = pvd + 156;
            return listDirectory(in, le32(root + 2), le32(root + 10), "", entries, 0);
        }

        std::string upper(std::string text)
        {
            std::transform(text.begin(), text.end(), text.begin(), [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
            return text;
        }

        // Nunca sobrescreve os saves nem as configurações, mesmo que uma ISO traga esses nomes.
        bool protectedPath(const std::string &path)
        {
            const std::string first = upper(path.substr(0, path.find('/')));
            return first == "MC0" || first == "MC1" || first == "SAVES_BACKUP" || first == "SETTINGS.INI" || first == "CHEATS";
        }

        std::mutex g_mutex;
        Progress g_progress;
        std::atomic<uint64_t> g_done{0};

        void fail(const std::string &message)
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_progress.state = State::Failed;
            g_progress.message = message;
            std::cerr << "[iso] " << message << std::endl;
        }

        void worker(std::filesystem::path iso, std::filesystem::path destination)
        {
            std::vector<Entry> entries;
            std::string volume;
            if (!listIso(iso, entries, volume))
            {
                fail("Não deu para ler a ISO (ela é uma imagem ISO 9660 do PS2?).");
                return;
            }
            uint64_t total = 0;
            for (const Entry &e : entries)
                total += e.directory ? 0 : e.size;
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                g_progress.total = total;
            }
            std::ifstream in(iso, std::ios::binary);
            std::vector<char> buffer(4u * 1024u * 1024u);
            std::error_code error;
            std::filesystem::create_directories(destination, error);
            uint32_t copied = 0, skipped = 0;
            for (const Entry &e : entries)
            {
                if (protectedPath(e.path))
                    continue;
                const std::filesystem::path target = destination / std::filesystem::u8path(e.path);
                if (e.directory)
                {
                    std::filesystem::create_directories(target, error);
                    continue;
                }
                {
                    std::lock_guard<std::mutex> lock(g_mutex);
                    g_progress.current = e.path;
                }
                std::filesystem::create_directories(target.parent_path(), error);
                if (std::filesystem::is_regular_file(target, error) && std::filesystem::file_size(target, error) == e.size)
                {
                    g_done += e.size;
                    ++skipped;
                    continue;
                }
                const std::filesystem::path partial = target.string() + ".part";
                {
                    std::ofstream out(partial, std::ios::binary | std::ios::trunc);
                    if (!out)
                    {
                        fail(omni::trf("Não deu para gravar {}.", {target.string()}));
                        return;
                    }
                    in.clear();
                    in.seekg(static_cast<std::streamoff>(static_cast<uint64_t>(e.lba) * kSector));
                    uint64_t left = e.size;
                    while (left > 0)
                    {
                        const size_t chunk = static_cast<size_t>(std::min<uint64_t>(left, buffer.size()));
                        in.read(buffer.data(), static_cast<std::streamsize>(chunk));
                        if (static_cast<size_t>(in.gcount()) != chunk)
                        {
                            out.close();
                            std::filesystem::remove(partial, error);
                            fail(omni::trf("A ISO terminou antes do fim de {} (arquivo incompleto?).", {e.path}));
                            return;
                        }
                        out.write(buffer.data(), static_cast<std::streamsize>(chunk));
                        if (!out)
                        {
                            out.close();
                            std::filesystem::remove(partial, error);
                            fail(omni::trf("Faltou espaço ou permissão para gravar {}.", {e.path}));
                            return;
                        }
                        left -= chunk;
                        g_done += chunk;
                    }
                }
                // Um arquivo antigo de tamanho diferente (pode ser só leitura) dá lugar ao novo.
                if (std::filesystem::exists(target, error))
                {
                    std::filesystem::permissions(target, std::filesystem::perms::owner_write, std::filesystem::perm_options::add, error);
                    std::filesystem::remove(target, error);
                }
                std::filesystem::rename(partial, target, error);
                if (error)
                {
                    fail("Não deu para trocar " + target.string() + ": " + error.message());
                    return;
                }
                ++copied;
            }
            // Sem a ISO, o runtime acha os LSNs reais do DVD por este mapa (ver findCdImageLsn em
            // Kernel/Stubs/Helpers/Support.h): o jogo e o CDARB.IRX leem por LSN.
            {
                std::ofstream map(destination / "disco_lsn.txt", std::ios::trunc);
                map << "# LSN e tamanho de cada arquivo no DVD (gerado ao extrair a ISO; nao editar)\n";
                for (const Entry &e : entries)
                {
                    if (!e.directory)
                        map << e.lba << '\t' << e.size << '\t' << e.path << '\n';
                }
                if (!map)
                {
                    fail("Não deu para gravar disco_lsn.txt na pasta do jogo.");
                    return;
                }
            }
            std::lock_guard<std::mutex> lock(g_mutex);
            g_progress.state = State::Done;
            g_progress.copied = copied;
            g_progress.skipped = skipped;
            g_progress.current.clear();
            g_progress.message = omni::trf("Arquivos extraídos para a pasta {} ({} gravados, {} já estavam iguais).",
                                           {destination.filename().string(), std::to_string(copied), std::to_string(skipped)});
            std::cerr << "[iso] " << g_progress.message << std::endl;
        }
    }

    Check inspect(const std::filesystem::path &iso, const std::string &expectedElf)
    {
        Check check;
        std::vector<Entry> entries;
        if (!listIso(iso, entries, check.volume))
        {
            check.message = "Este arquivo não é uma imagem ISO de PS2 que dê para ler.";
            return check;
        }
        check.readable = true;
        const Entry *config = nullptr;
        for (const Entry &e : entries)
        {
            if (!e.directory)
            {
                check.bytes += e.size;
                ++check.files;
            }
            if (upper(e.path) == "SYSTEM.CNF")
                config = &e;
        }
        if (!config || config->size > 4096)
        {
            check.message = "A ISO não tem SYSTEM.CNF: não parece um disco de PS2.";
            return check;
        }
        std::ifstream in(iso, std::ios::binary);
        std::string text(config->size, '\0');
        readAt(in, static_cast<uint64_t>(config->lba) * kSector, text.data(), text.size());
        // BOOT2 = cdrom0:\SLES_549.52;1
        const size_t boot = upper(text).find("BOOT2");
        if (boot != std::string::npos)
        {
            const size_t start = text.find_first_of("\\:", boot + 5);
            size_t from = text.find_last_of("\\", text.find(';', boot));
            if (from == std::string::npos || from < boot)
                from = start;
            const size_t end = text.find_first_of(";\r\n", from + 1);
            if (from != std::string::npos)
                check.bootElf = text.substr(from + 1, end == std::string::npos ? std::string::npos : end - from - 1);
        }
        if (upper(check.bootElf) != upper(expectedElf))
        {
            check.message = check.bootElf.empty() ? "A ISO não diz qual é o executável do jogo (SYSTEM.CNF sem BOOT2)."
                                                  : omni::trf("Esta ISO é de outro jogo ou versão ({}); este port é do {}, "
                                                              "Ben 10: Protector of Earth (Europa).",
                                                              {check.bootElf, expectedElf});
            return check;
        }
        check.ok = true;
        std::string id = check.bootElf;
        if (id.size() > 4 && id[4] == '_')
            id[4] = '-';
        check.message = omni::trf("Verificado: {}, Europa.", {id});
        return check;
    }

    void startExtract(const std::filesystem::path &iso, const std::filesystem::path &destination)
    {
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (g_progress.state == State::Running)
                return;
            g_progress = Progress{};
            g_progress.state = State::Running;
            g_progress.message = "Extraindo...";
        }
        g_done = 0;
        std::thread(worker, iso, destination).detach();
    }

    Progress progress()
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        Progress copy = g_progress;
        copy.done = g_done.load();
        return copy;
    }
}
