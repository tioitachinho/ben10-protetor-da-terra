#include "runtime/ps2_update.h"

#include "runtime/ps2_settings.h"

#include <algorithm>
#include <atomic>
#include <cctype>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <fstream>
#include <iostream>
#include <iterator>
#include <mutex>
#include <sstream>
#include <thread>
#include <vector>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib, "bcrypt.lib")
#endif

#ifndef PS2X_VERSAO
#define PS2X_VERSAO "0.1.0"
#endif

namespace ps2x::update
{
    namespace
    {
        // Releases do port (as do pacote HD ficam em outro repositório e não entram aqui).
        constexpr const char *kReleasesUrl = "https://api.github.com/repos/tioitachinho/ben10-protetor-da-terra/releases?per_page=10";
        constexpr const char *kRepoPage = "https://github.com/tioitachinho/ben10-protetor-da-terra";
        constexpr const char *kAssetPrefix = "ben10-port";
        constexpr const char *kScriptName = "Atualizar-Ben10.ps1";

        const char kScript[] =
#include "ps2_update_script.inc"
            ;

        std::mutex g_mutex;
        Info g_info;
        std::filesystem::path g_partial;

        std::filesystem::path exePath()
        {
#ifdef _WIN32
            std::wstring buffer(32768, L'\0');
            const DWORD length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
            buffer.resize(length);
            return std::filesystem::path(buffer);
#else
            return std::filesystem::current_path() / "Ben10";
#endif
        }

        std::filesystem::path workDir() { return installRoot() / ".atualizacao"; }
        std::filesystem::path backupDir() { return installRoot() / "atualizacao-backups"; }

        void log(const std::string &text)
        {
            std::cerr << "[atualizacao] " << text << std::endl;
        }

        bool readFile(const std::filesystem::path &path, std::string &out, size_t limit = 8u << 20)
        {
            std::ifstream in(path, std::ios::binary);
            if (!in)
                return false;
            out.assign(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
            if (out.size() > limit)
                out.resize(limit);
            return true;
        }

        bool writeFile(const std::filesystem::path &path, const std::string &data)
        {
            std::error_code error;
            std::filesystem::create_directories(path.parent_path(), error);
            std::ofstream out(path, std::ios::binary | std::ios::trunc);
            out.write(data.data(), static_cast<std::streamsize>(data.size()));
            return static_cast<bool>(out);
        }

#ifdef _WIN32
        std::wstring widen(const std::string &s)
        {
            if (s.empty())
                return {};
            const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
            std::wstring w(static_cast<size_t>(n), L'\0');
            MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), w.data(), n);
            return w;
        }

        int run(const std::wstring &program, const std::wstring &arguments)
        {
            std::wstring line = L"\"" + program + L"\" " + arguments;
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            PROCESS_INFORMATION process{};
            if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr, nullptr,
                                &startup, &process))
                return -1;
            WaitForSingleObject(process.hProcess, INFINITE);
            DWORD code = 1;
            GetExitCodeProcess(process.hProcess, &code);
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            return static_cast<int>(code);
        }

        std::wstring systemTool(const wchar_t *name)
        {
            wchar_t folder[MAX_PATH] = {};
            const UINT length = GetSystemDirectoryW(folder, MAX_PATH);
            return std::wstring(folder, length) + L"\\" + name;
        }

        // curl do Windows (System32): https e, nos testes, file:///.
        bool curl(const std::string &url, const std::filesystem::path &to, bool api)
        {
            std::wstring args = L"-L --fail --silent --show-error --retry 2 --connect-timeout 15 ";
            if (api)
                args += L"-H \"Accept: application/vnd.github+json\" --max-time 30 ";
            args += L"-o \"" + to.wstring() + L"\" \"" + widen(url) + L"\"";
            const int code = run(systemTool(L"curl.exe"), args);
            if (code != 0)
                log("curl " + url + " -> codigo " + std::to_string(code));
            return code == 0;
        }

        std::string sha256File(const std::filesystem::path &path)
        {
            BCRYPT_ALG_HANDLE alg = nullptr;
            BCRYPT_HASH_HANDLE hash = nullptr;
            std::string hex;
            if (BCryptOpenAlgorithmProvider(&alg, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0)
                return hex;
            if (BCryptCreateHash(alg, &hash, nullptr, 0, nullptr, 0, 0) == 0)
            {
                std::ifstream in(path, std::ios::binary);
                std::vector<char> buffer(1 << 20);
                bool ok = static_cast<bool>(in);
                while (ok && in)
                {
                    in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
                    const std::streamsize got = in.gcount();
                    if (got > 0)
                        BCryptHashData(hash, reinterpret_cast<PUCHAR>(buffer.data()), static_cast<ULONG>(got), 0);
                }
                unsigned char digest[32];
                if (ok && BCryptFinishHash(hash, digest, 32, 0) == 0)
                {
                    for (unsigned char c : digest)
                    {
                        hex += "0123456789abcdef"[c >> 4];
                        hex += "0123456789abcdef"[c & 15];
                    }
                }
                BCryptDestroyHash(hash);
            }
            BCryptCloseAlgorithmProvider(alg, 0);
            return hex;
        }
#else
        bool curl(const std::string &url, const std::filesystem::path &to, bool)
        {
            const std::string line = "curl -L --fail --silent -o '" + to.string() + "' '" + url + "'";
            return std::system(line.c_str()) == 0;
        }
        std::string sha256File(const std::filesystem::path &) { return {}; }
#endif

        // ---------------------------------------------------------------- JSON (só o que a lista de releases usa)
        void appendUtf8(std::string &out, unsigned cp)
        {
            if (cp < 0x80)
                out += static_cast<char>(cp);
            else if (cp < 0x800)
            {
                out += static_cast<char>(0xC0 | (cp >> 6));
                out += static_cast<char>(0x80 | (cp & 0x3F));
            }
            else if (cp < 0x10000)
            {
                out += static_cast<char>(0xE0 | (cp >> 12));
                out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                out += static_cast<char>(0x80 | (cp & 0x3F));
            }
            else
            {
                out += static_cast<char>(0xF0 | (cp >> 18));
                out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
                out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
                out += static_cast<char>(0x80 | (cp & 0x3F));
            }
        }

        // O valor de "field": "..." a partir de from (já sem as barras de escape). end recebe onde ele acaba.
        std::string jsonString(const std::string &json, const char *field, size_t from = 0, size_t *end = nullptr)
        {
            const std::string key = std::string("\"") + field + "\"";
            size_t at = json.find(key, from);
            if (at == std::string::npos)
                return {};
            at = json.find(':', at + key.size());
            if (at == std::string::npos)
                return {};
            ++at;
            while (at < json.size() && std::isspace(static_cast<unsigned char>(json[at])))
                ++at;
            if (at >= json.size() || json[at] != '"')
                return {};
            std::string out;
            for (size_t i = at + 1; i < json.size(); ++i)
            {
                const char c = json[i];
                if (c == '"')
                {
                    if (end)
                        *end = i + 1;
                    return out;
                }
                if (c != '\\' || i + 1 >= json.size())
                {
                    out += c;
                    continue;
                }
                const char e = json[++i];
                switch (e)
                {
                case 'n': out += '\n'; break;
                case 'r': break;
                case 't': out += ' '; break;
                case 'b': case 'f': break;
                case 'u':
                {
                    if (i + 4 >= json.size())
                        break;
                    unsigned cp = static_cast<unsigned>(std::strtoul(json.substr(i + 1, 4).c_str(), nullptr, 16));
                    i += 4;
                    if (cp >= 0xD800 && cp < 0xDC00 && i + 6 < json.size() && json[i + 1] == '\\' && json[i + 2] == 'u')
                    {
                        const unsigned low = static_cast<unsigned>(std::strtoul(json.substr(i + 3, 4).c_str(), nullptr, 16));
                        if (low >= 0xDC00 && low < 0xE000)
                        {
                            cp = 0x10000 + ((cp - 0xD800) << 10) + (low - 0xDC00);
                            i += 6;
                        }
                    }
                    appendUtf8(out, cp);
                    break;
                }
                default: out += e; break;
                }
            }
            return {};
        }

        bool jsonTrue(const std::string &json, const char *field)
        {
            const std::string key = std::string("\"") + field + "\"";
            const size_t at = json.find(key);
            if (at == std::string::npos)
                return false;
            size_t v = json.find(':', at + key.size());
            if (v == std::string::npos)
                return false;
            ++v;
            while (v < json.size() && std::isspace(static_cast<unsigned char>(json[v])))
                ++v;
            return json.compare(v, 4, "true") == 0;
        }

        uint64_t jsonNumber(const std::string &json, const char *field, size_t from)
        {
            const std::string key = std::string("\"") + field + "\"";
            const size_t at = json.find(key, from);
            if (at == std::string::npos)
                return 0;
            const size_t v = json.find(':', at + key.size());
            return v == std::string::npos ? 0 : std::strtoull(json.c_str() + v + 1, nullptr, 10);
        }

        // Texto das notas: a seção "## Novidades" (ou o começo, até a primeira seção em outra língua), sem
        // marcação de Markdown nem emojis (a fonte não os tem).
        std::string releaseChanges(const std::string &body, bool english = false)
        {
            std::string text = body;
            size_t start = 0, end = std::string::npos;
            const size_t novidades = text.find(english ? "## English" : "## Novidades");
            if (english && novidades == std::string::npos)
                return {};
            if (novidades != std::string::npos)
            {
                start = text.find('\n', novidades);
                start = start == std::string::npos ? text.size() : start + 1;
                end = text.find("\n## ", start);
            }
            else
            {
                end = text.find("\n## English");
            }
            text = text.substr(start, end == std::string::npos ? std::string::npos : end - start);
            std::string out;
            for (size_t i = 0; i < text.size(); ++i)
            {
                const unsigned char c = static_cast<unsigned char>(text[i]);
                if (c >= 0xF0)
                {
                    i += 3;
                    if (i + 1 < text.size() && text[i + 1] == ' ')
                        ++i;
                    continue;
                }
                if (c == '*' || c == '`' || c == '#')
                    continue;
                out += text[i];
            }
            while (!out.empty() && (out.back() == '\n' || out.back() == ' '))
                out.pop_back();
            while (!out.empty() && (out.front() == '\n' || out.front() == ' '))
                out.erase(out.begin());
            return out;
        }

        std::string releasesUrl()
        {
            const char *custom = std::getenv("PS2X_ATUALIZACAO_URL");
            return custom && *custom ? custom : kReleasesUrl;
        }

        void checkWorker(bool force)
        {
            const bool custom = std::getenv("PS2X_ATUALIZACAO_URL") && *std::getenv("PS2X_ATUALIZACAO_URL");
            // (a lista de teste fica em outro arquivo: não pode virar a resposta guardada do GitHub de verdade)
            const std::filesystem::path cache = workDir() / (custom ? "release-teste.json" : "release.json");
            std::error_code error;
            std::string body;
            bool ok = false, fromCache = false;
            const bool haveCache = std::filesystem::is_regular_file(cache, error);
            if (!force && !custom && haveCache)
            {
                const auto age = std::filesystem::file_time_type::clock::now() - std::filesystem::last_write_time(cache, error);
                if (!error && age < std::chrono::hours(6) && age.count() >= 0)
                    ok = fromCache = readFile(cache, body);
            }
            if (!ok)
            {
                const std::filesystem::path fresh = workDir() / "release.json.part";
                std::filesystem::create_directories(workDir(), error);
                if (curl(releasesUrl(), fresh, true) && readFile(fresh, body) && !body.empty() && body[0] == '[')
                {
                    ok = true;
                    std::filesystem::rename(fresh, cache, error);
                }
                else
                {
                    std::filesystem::remove(fresh, error);
                    body.clear();
                    if (haveCache && !custom)
                        ok = fromCache = readFile(cache, body);
                }
            }

            Info found;
            for (size_t at = ok ? body.find("\"tag_name\"") : std::string::npos; at != std::string::npos;)
            {
                // Cada release vai de um "tag_name" até o seguinte (o GitHub põe draft, prerelease, assets e body depois).
                const size_t next = body.find("\"tag_name\"", at + 1);
                const std::string rel = body.substr(at, next == std::string::npos ? std::string::npos : next - at);
                at = next;
                const std::string tag = jsonString(rel, "tag_name");
                if (tag.size() < 2 || (tag[0] != 'v' && tag[0] != 'V') || !std::isdigit(static_cast<unsigned char>(tag[1])))
                    continue;
                if (jsonTrue(rel, "draft") || jsonTrue(rel, "prerelease"))
                    continue;
                const std::string version = tag.substr(1);
                if (!found.latest.empty() && !versionNewer(version, found.latest))
                    continue;
                std::string zip, sha;
                uint64_t size = 0;
                for (size_t n = rel.find("\"assets\""); n != std::string::npos;)
                {
                    n = rel.find("\"name\"", n + 1);
                    if (n == std::string::npos)
                        break;
                    const std::string name = jsonString(rel, "name", n);
                    if (name.rfind(kAssetPrefix, 0) == 0 && name.size() > 4 && name.compare(name.size() - 4, 4, ".zip") == 0)
                    {
                        sha = jsonString(rel, "digest", n);
                        zip = jsonString(rel, "browser_download_url", n);
                        size = jsonNumber(rel, "size", n);
                        break;
                    }
                }
                if (sha.rfind("sha256:", 0) == 0)
                    sha = sha.substr(7);
                else
                    sha.clear();
                const bool goodUrl = zip.rfind("https://github.com/", 0) == 0 || (custom && zip.rfind("file:///", 0) == 0);
                if (!goodUrl || sha.size() != 64)
                    continue;
                found.latest = version;
                found.tag = tag;
                found.zipUrl = zip;
                found.sha256 = sha;
                found.size = size;
                found.notes = releaseChanges(jsonString(rel, "body"));
                found.notesEnglish = releaseChanges(jsonString(rel, "body"), true);
                // (o html_url da release vem antes do tag_name, fora deste pedaço: a página sai da tag)
                found.page = std::string(kRepoPage) + "/releases/tag/" + tag;
                const std::string when = jsonString(rel, "published_at"); // 2026-12-17T12:50:42Z
                found.published = when.size() >= 10 && when[4] == '-' && when[7] == '-'
                                      ? when.substr(8, 2) + "/" + when.substr(5, 2) + "/" + when.substr(0, 4)
                                      : std::string();
            }

            std::lock_guard<std::mutex> lock(g_mutex);
            g_info.latest = found.latest;
            g_info.tag = found.tag;
            g_info.zipUrl = found.zipUrl;
            g_info.sha256 = found.sha256;
            g_info.size = found.size;
            g_info.notes = found.notes;
            g_info.notesEnglish = found.notesEnglish;
            g_info.page = found.page;
            g_info.published = found.published;
            g_info.fromCache = fromCache;
            g_info.checkError = ok ? std::string() : "Não deu para consultar o GitHub agora. Confira a internet.";
            g_info.check = ok ? Check::Done : Check::Failed;
            log(std::string("consulta: ") + (ok ? "ok" : "falhou") + (fromCache ? " (guardada)" : "") +
                ", mais nova " + (found.latest.empty() ? "-" : found.latest) + ", instalada " + installedVersion());
        }

        void downloadWorker(std::string url, std::string sha, std::string version)
        {
            std::error_code error;
            const std::filesystem::path dir = workDir() / "downloads";
            std::filesystem::create_directories(dir, error);
            const std::filesystem::path zip = dir / ("ben10-port-" + version + ".zip");
            const std::filesystem::path partial = dir / ("ben10-port-" + version + ".zip.part");
            std::filesystem::remove(partial, error);
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                g_partial = partial;
            }
            std::string failure;
            if (!curl(url, partial, false))
                failure = "O download falhou. Confira a internet e tente de novo.";
            else
            {
                {
                    std::lock_guard<std::mutex> lock(g_mutex);
                    g_info.install = Install::Verifying;
                }
                const std::string got = sha256File(partial);
                log("baixado: sha256 " + got + " (esperado " + sha + ")");
                if (got.empty() || got != sha)
                    failure = "O arquivo baixado não confere (SHA-256). Nada foi trocado; tente de novo.";
                else
                {
                    std::filesystem::remove(zip, error);
                    std::filesystem::rename(partial, zip, error);
                    if (error)
                        failure = "Não deu para gravar o arquivo baixado na pasta do jogo.";
                }
            }
            if (!failure.empty())
                std::filesystem::remove(partial, error);
            std::lock_guard<std::mutex> lock(g_mutex);
            g_partial.clear();
            g_info.installError = failure;
            g_info.downloaded = failure.empty() ? zip : std::filesystem::path();
            g_info.install = failure.empty() ? Install::Ready : Install::Failed;
        }

        // Grava o script (UTF-8 com BOM: o PowerShell 5.1 lê sem BOM como ANSI) e o abre escondido.
        bool launchScript(const std::wstring &extra, std::string &message)
        {
#ifdef _WIN32
            const std::filesystem::path script = workDir() / kScriptName;
            if (!writeFile(script, std::string("\xEF\xBB\xBF") + kScript))
            {
                message = "Não deu para gravar o atualizador na pasta do jogo (está só para leitura?).";
                return false;
            }
            // Os argumentos com que este exe foi aberto voltam no exe novo (em base64: sem problema de aspas).
            std::wstring argsB64;
            {
                int argc = 0;
                const wchar_t *line = GetCommandLineW();
                // Pula o nome do programa (entre aspas ou até o primeiro espaço).
                const wchar_t *p = line;
                if (*p == L'"')
                {
                    ++p;
                    while (*p && *p != L'"')
                        ++p;
                    if (*p)
                        ++p;
                }
                else
                    while (*p && *p != L' ' && *p != L'\t')
                        ++p;
                while (*p == L' ' || *p == L'\t')
                    ++p;
                (void)argc;
                const std::wstring rest(p);
                if (!rest.empty())
                {
                    const unsigned char *bytes = reinterpret_cast<const unsigned char *>(rest.data());
                    const size_t n = rest.size() * sizeof(wchar_t);
                    static const char *const kB64 = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
                    for (size_t i = 0; i < n; i += 3)
                    {
                        const unsigned v = (bytes[i] << 16) | ((i + 1 < n ? bytes[i + 1] : 0) << 8) | (i + 2 < n ? bytes[i + 2] : 0);
                        argsB64 += static_cast<wchar_t>(kB64[(v >> 18) & 63]);
                        argsB64 += static_cast<wchar_t>(kB64[(v >> 12) & 63]);
                        argsB64 += i + 1 < n ? static_cast<wchar_t>(kB64[(v >> 6) & 63]) : L'=';
                        argsB64 += i + 2 < n ? static_cast<wchar_t>(kB64[v & 63]) : L'=';
                    }
                }
            }
            const std::wstring ps = systemTool(L"WindowsPowerShell\\v1.0\\powershell.exe");
            std::wstring command = L"\"" + ps + L"\" -NoProfile -NonInteractive -ExecutionPolicy Bypass -WindowStyle Hidden -File \"" +
                                   script.wstring() + L"\" -Root \"" + installRoot().wstring() + L"\" -Exe \"" +
                                   exePath().filename().wstring() + L"\" -WaitPid " + std::to_wstring(GetCurrentProcessId()) + L" " + extra;
            if (!argsB64.empty())
                command += L" -ExeArgsB64 " + argsB64;
            // A versão de teste vale só para esta abertura: a que o script reabre mostra a versão de verdade do exe.
            SetEnvironmentVariableW(L"PS2X_VERSAO_TESTE", nullptr);
            // Roteiro de teste da tela (PS2X_UI_TESTE) também não passa adiante; PS2X_UI_TESTE_REABRIR="B||C" dá
            // o roteiro B à abertura seguinte e deixa C para a outra.
            {
                std::string next;
                if (const char *chain = std::getenv("PS2X_UI_TESTE_REABRIR"); chain && *chain)
                    next = chain;
                const size_t bar = next.find("||");
                const std::string now = bar == std::string::npos ? next : next.substr(0, bar);
                const std::string rest = bar == std::string::npos ? std::string() : next.substr(bar + 2);
                SetEnvironmentVariableW(L"PS2X_UI_TESTE", now.empty() ? nullptr : widen(now).c_str());
                SetEnvironmentVariableW(L"PS2X_UI_TESTE_REABRIR", rest.empty() ? nullptr : widen(rest).c_str());
            }
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            PROCESS_INFORMATION process{};
            if (!CreateProcessW(ps.c_str(), command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                                installRoot().wstring().c_str(), &startup, &process))
            {
                message = "Não deu para abrir o atualizador (PowerShell).";
                return false;
            }
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            log("script aberto: " + std::string(command.begin(), command.end()));
            message.clear();
            return true;
#else
            (void)extra;
            message = "Só no Windows.";
            return false;
#endif
        }

        struct BackupEntry
        {
            std::filesystem::path folder;
            std::string from, to, date;
        };

        bool latestBackup(BackupEntry &out)
        {
            std::error_code error;
            std::vector<std::filesystem::path> folders;
            for (const auto &entry : std::filesystem::directory_iterator(backupDir(), error))
            {
                if (entry.is_directory() && std::filesystem::is_regular_file(entry.path() / "backup.csv", error) &&
                    !std::filesystem::exists(entry.path() / "restaurado.txt", error))
                    folders.push_back(entry.path());
            }
            if (folders.empty())
                return false;
            std::sort(folders.begin(), folders.end());
            out.folder = folders.back();
            std::string text;
            if (readFile(out.folder / "info.txt", text))
            {
                std::istringstream lines(text);
                std::string line;
                while (std::getline(lines, line))
                {
                    if (!line.empty() && line.back() == '\r')
                        line.pop_back();
                    if (line.rfind("\xEF\xBB\xBF", 0) == 0)
                        line = line.substr(3);
                    if (line.rfind("De=", 0) == 0)
                        out.from = line.substr(3);
                    else if (line.rfind("Para=", 0) == 0)
                        out.to = line.substr(5);
                    else if (line.rfind("Data=", 0) == 0)
                        out.date = line.substr(5);
                }
            }
            return true;
        }
    }

    std::string installedVersion()
    {
        if (const char *test = std::getenv("PS2X_VERSAO_TESTE"); test && *test)
            return test;
        return PS2X_VERSAO;
    }

    bool versionNewer(const std::string &a, const std::string &b)
    {
        auto parts = [](std::string v, int out[4]) {
            if (!v.empty() && (v[0] == 'v' || v[0] == 'V'))
                v = v.substr(1);
            for (int i = 0; i < 4; ++i)
                out[i] = 0;
            int index = 0;
            size_t i = 0;
            if (v.empty() || !std::isdigit(static_cast<unsigned char>(v[0])))
                return false;
            while (i < v.size() && index < 4)
            {
                if (!std::isdigit(static_cast<unsigned char>(v[i])))
                    break;
                out[index++] = std::atoi(v.c_str() + i);
                while (i < v.size() && std::isdigit(static_cast<unsigned char>(v[i])))
                    ++i;
                if (i < v.size() && v[i] == '.')
                    ++i;
                else
                    break;
            }
            return true;
        };
        int pa[4], pb[4];
        if (!parts(a, pa) || !parts(b, pb))
            return false;
        for (int i = 0; i < 4; ++i)
        {
            if (pa[i] != pb[i])
                return pa[i] > pb[i];
        }
        return false;
    }

    std::filesystem::path installRoot()
    {
        return exePath().parent_path();
    }

    void startCheck(bool force)
    {
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (g_info.check == Check::Running)
                return;
            g_info.check = Check::Running;
        }
        std::thread(checkWorker, force).detach();
    }

    Info info()
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        Info copy = g_info;
        if (copy.install == Install::Downloading && !g_partial.empty())
        {
            std::error_code error;
            const auto size = std::filesystem::file_size(g_partial, error);
            if (!error)
                copy.bytes = size;
        }
        return copy;
    }

    bool newerAvailable()
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        return g_info.check == Check::Done && !g_info.latest.empty() && versionNewer(g_info.latest, installedVersion());
    }

    void startDownload()
    {
        std::string url, sha, version;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (g_info.install == Install::Downloading || g_info.install == Install::Verifying)
                return;
            if (g_info.zipUrl.empty() || g_info.sha256.size() != 64)
            {
                g_info.install = Install::Failed;
                g_info.installError = "A versão nova não traz o zip do port ou o código de conferência.";
                return;
            }
            url = g_info.zipUrl;
            sha = g_info.sha256;
            version = g_info.latest;
            g_info.install = Install::Downloading;
            g_info.installError.clear();
            g_info.bytes = 0;
        }
        log("baixando " + version + " de " + url);
        std::thread(downloadWorker, url, sha, version).detach();
    }

    bool applyDownloaded(std::string &message)
    {
        std::filesystem::path zip;
        std::string sha, version;
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (g_info.install != Install::Ready)
            {
                message = "A versão nova ainda não foi baixada.";
                return false;
            }
            zip = g_info.downloaded;
            sha = g_info.sha256;
            version = g_info.latest;
        }
#ifdef _WIN32
        const std::wstring extra = L"-Package \"" + zip.wstring() + L"\" -Sha256 " + widen(sha) + L" -From \"" + widen(installedVersion()) +
                                   L"\" -To \"" + widen(version) + L"\"";
#else
        const std::wstring extra;
#endif
        if (!launchScript(extra, message))
            return false;
        std::lock_guard<std::mutex> lock(g_mutex);
        g_info.install = Install::Idle;
        return true;
    }

    bool applyRollback(std::string &message)
    {
        BackupEntry backup;
        if (!latestBackup(backup))
        {
            message = "Não há versão anterior guardada.";
            return false;
        }
        return launchScript(L"-Rollback", message);
    }

    std::string rollbackDescription()
    {
        BackupEntry backup;
        if (!latestBackup(backup))
            return {};
        std::string text = backup.from.empty() ? std::string("versão anterior") : backup.from;
        if (!backup.date.empty())
            text += " (guardada em " + backup.date + ")";
        return text;
    }

    std::string takeLastResult(bool &ok)
    {
        const std::filesystem::path file = backupDir() / "ultimo-resultado.txt";
        std::string text;
        ok = false;
        if (!readFile(file, text, 4096))
            return {};
        std::error_code error;
        std::filesystem::remove(file, error);
        if (text.rfind("\xEF\xBB\xBF", 0) == 0)
            text = text.substr(3);
        const size_t bar = text.find('|');
        ok = text.rfind("ok", 0) == 0;
        text = bar == std::string::npos ? text : text.substr(bar + 1);
        while (!text.empty() && (text.back() == '\n' || text.back() == '\r'))
            text.pop_back();
        return text;
    }

    // A primeira seção do NOVIDADES.txt; a parte em inglês vem depois de "### English".
    std::string installedNotes(bool english)
    {
        std::string text;
        if (!readFile(installRoot() / "NOVIDADES.txt", text, 1u << 20))
            return {};
        if (text.rfind("\xEF\xBB\xBF", 0) == 0)
            text = text.substr(3);
        std::string clean;
        for (char c : text)
            if (c != '\r')
                clean += c;
        const size_t a0 = clean.find("## ");
        if (a0 == std::string::npos)
            return clean;
        const size_t a1 = clean.find("\n## ", a0 + 3);
        std::string section = clean.substr(a0 + 3, a1 == std::string::npos ? std::string::npos : a1 - a0 - 3);
        const size_t nl = section.find('\n'); // a linha do título (o número da versão) sai
        section = nl == std::string::npos ? std::string() : section.substr(nl + 1);
        const std::string mark = "### English\n";
        if (const size_t at = section.find(mark); at != std::string::npos)
            section = english ? section.substr(at + mark.size()) : section.substr(0, at);
        while (!section.empty() && (section.back() == '\n' || section.back() == ' '))
            section.pop_back();
        return section;
    }

    // ---------------------------------------------------------------- abertura dublada
    namespace
    {
        // Versão fixa, conferida pelo SHA-256: música nova = trocar os dois aqui.
        constexpr const char *kMusicUrl = "https://github.com/tioitachinho/ben10-protetor-da-terra-musica-pt-br/"
                                          "releases/download/v0.1.0/ben10-musica-dublada.zip";
        constexpr const char *kMusicSha256 = "cd4a4a3386785bbec9f527c70b6fa21d294896be58856bf8e6bcc96ceb4442b2";

        std::mutex g_musicMutex;
        Music g_music = Music::Idle;
        std::string g_musicMessage;
        std::atomic<unsigned> g_musicGeneration{0};

        void setMusic(Music state, const std::string &message)
        {
            log("musica: " + message);
            std::lock_guard<std::mutex> lock(g_musicMutex);
            g_music = state;
            g_musicMessage = message;
        }

        void musicWorker(std::filesystem::path root)
        {
#ifdef _WIN32
            namespace fs = std::filesystem;
            std::error_code error;
            // Tudo numa pasta de trabalho; mods/disco só aparece com os arquivos completos.
            const fs::path work = root / "mods" / (".musica-" + std::to_string(GetCurrentProcessId()));
            fs::create_directories(work, error);
            const fs::path zip = work / "musica.zip";
            const char *custom = std::getenv("PS2X_MUSIC_PACK_URL");
            if (!curl(custom && *custom ? custom : kMusicUrl, zip, false))
                setMusic(Music::Failed, "O download da música falhou. Confira a internet e tente de novo.");
            else if (sha256File(zip) != kMusicSha256)
                setMusic(Music::Failed, "O arquivo da música não confere. Tente baixar de novo.");
            else if (run(systemTool(L"tar.exe"), L"-xf \"" + zip.wstring() + L"\" -C \"" + work.wstring() + L"\" mods") != 0)
                setMusic(Music::Failed, "A extração da música falhou.");
            else
            {
                // Os arquivos primeiro e a lista por último: sem a lista, o jogo toca a original.
                const fs::path from = work / "mods" / "disco", target = root / "mods" / "disco";
                fs::create_directories(target, error);
                bool ok = !error;
                for (const auto &entry : fs::directory_iterator(from, error))
                {
                    if (entry.path().filename() == "substituicoes.tsv")
                        continue;
                    std::error_code copyError;
                    fs::copy_file(entry.path(), target / entry.path().filename(), fs::copy_options::overwrite_existing, copyError);
                    ok = ok && !copyError;
                }
                ok = ok && !error;
                if (ok)
                {
                    fs::rename(from / "substituicoes.tsv", target / "substituicoes.tsv", error);
                    ok = !error;
                }
                if (ok)
                {
                    ++g_musicGeneration;
                    setMusic(Music::Done, "Música dublada instalada.");
                }
                else
                    setMusic(Music::Failed, "Não deu para gravar a música na pasta mods.");
            }
            fs::remove_all(work, error);
#else
            (void)root;
#endif
        }
    }

    bool musicWanted()
    {
        return ps2x::settings::get("language", "language") != "en" && ps2x::settings::getBool("audio", "dubbed_music");
    }

    bool musicInstalled(const std::filesystem::path &root)
    {
        std::error_code error;
        return std::filesystem::is_regular_file(root / "mods" / "disco" / "substituicoes.tsv", error);
    }

    Music musicState(std::string *message)
    {
        std::lock_guard<std::mutex> lock(g_musicMutex);
        if (message)
            *message = g_musicMessage;
        return g_music;
    }

    void startMusic(const std::filesystem::path &root)
    {
        {
            std::lock_guard<std::mutex> lock(g_musicMutex);
            if (g_music == Music::Downloading)
                return;
            g_music = Music::Downloading;
            g_musicMessage = "Baixando...";
        }
        std::thread(musicWorker, root).detach();
    }

    unsigned musicGeneration() { return g_musicGeneration; }
}
