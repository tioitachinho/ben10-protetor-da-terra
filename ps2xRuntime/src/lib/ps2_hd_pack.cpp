#include "runtime/ps2_hd_pack.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>
#include <fstream>
#include <string>
#include <mutex>
#include <thread>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <objbase.h>
#include <objidl.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <iterator>
#endif

namespace ps2x::hdpack
{
    namespace
    {
        constexpr const char *kDefaultUrl =
            "https://github.com/tioitachinho/ben10-protetor-da-terra-hd/releases/latest/download/ben10-pacote-hd.zip";

        std::mutex g_mutex;
        Status g_status;
        std::filesystem::path g_partial; // file being downloaded

        void set(State state, const std::string &message)
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            g_status.state = state;
            g_status.message = message;
        }

        // Runs a program without a console window and waits for it; returns its exit code.
        int run(const std::wstring &program, const std::wstring &arguments)
        {
#ifdef _WIN32
            std::wstring line = L"\"" + program + L"\" " + arguments;
            STARTUPINFOW startup{};
            startup.cb = sizeof(startup);
            PROCESS_INFORMATION process{};
            if (!CreateProcessW(program.c_str(), line.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW, nullptr,
                                nullptr, &startup, &process))
                return -1;
            WaitForSingleObject(process.hProcess, INFINITE);
            DWORD code = 1;
            GetExitCodeProcess(process.hProcess, &code);
            CloseHandle(process.hThread);
            CloseHandle(process.hProcess);
            return static_cast<int>(code);
#else
            std::string line(program.begin(), program.end());
            line += " ";
            line += std::string(arguments.begin(), arguments.end());
            return std::system(line.c_str());
#endif
        }

        std::wstring systemTool(const wchar_t *name)
        {
#ifdef _WIN32
            wchar_t folder[MAX_PATH] = {};
            const UINT length = GetSystemDirectoryW(folder, MAX_PATH);
            return std::wstring(folder, length) + L"\\" + name;
#else
            return name;
#endif
        }

        std::wstring quoted(const std::filesystem::path &path)
        {
            return L"\"" + path.wstring() + L"\"";
        }

        void worker(std::filesystem::path root, std::string address)
        {
            std::error_code error;
            const std::filesystem::path mods = root / "mods";
            std::filesystem::create_directories(mods, error);
            const std::filesystem::path zip = mods / "pacote_hd.zip";
            const std::filesystem::path partial = mods / "pacote_hd.zip.part";
            std::filesystem::remove(partial, error);
            {
                std::lock_guard<std::mutex> lock(g_mutex);
                g_partial = partial;
                g_status.bytes = 0;
                g_status.total = 0;
            }
            set(State::Downloading, "Baixando...");
            const std::wstring url(address.begin(), address.end());
            // Tamanho do arquivo (cabeçalhos de um HEAD), para a barra de progresso.
            {
                const std::filesystem::path headers = mods / "pacote_hd.cabecalhos";
                if (run(systemTool(L"curl.exe"), L"-sIL --retry 2 -o " + quoted(headers) + L" \"" + url + L"\"") == 0)
                {
                    std::ifstream in(headers);
                    std::string line;
                    uint64_t total = 0;
                    while (std::getline(in, line))
                    {
                        std::string lowered = line;
                        std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                        if (lowered.rfind("content-length:", 0) == 0)
                            total = std::strtoull(line.c_str() + 15, nullptr, 10);
                    }
                    std::lock_guard<std::mutex> lock(g_mutex);
                    g_status.total = total;
                }
                std::filesystem::remove(headers, error);
            }
            int code = run(systemTool(L"curl.exe"), L"-L --fail --silent --show-error --retry 3 -o " + quoted(partial) +
                                                        L" \"" + url + L"\"");
            if (code != 0)
            {
                std::filesystem::remove(partial, error);
                set(State::Failed, "O download falhou (código " + std::to_string(code) +
                                       "). Confira a internet e tente de novo.");
                return;
            }
            std::filesystem::rename(partial, zip, error);
            if (error)
            {
                set(State::Failed, "Não deu para gravar o arquivo baixado na pasta mods.");
                return;
            }
            set(State::Extracting, "Extraindo...");
            code = run(systemTool(L"tar.exe"), L"-xf " + quoted(zip) + L" -C " + quoted(root));
            if (code != 0)
            {
                set(State::Failed, "A extração falhou (código " + std::to_string(code) + "). O arquivo ficou em " +
                                       zip.string() + ".");
                return;
            }
            std::filesystem::remove(zip, error);
            set(State::Done, "Pacote HD instalado. Reinicie o jogo para usar as texturas novas.");
        }
    }

    std::string url()
    {
        const char *custom = std::getenv("PS2X_HD_PACK_URL");
        return custom && *custom ? custom : kDefaultUrl;
    }

    void start(const std::filesystem::path &root)
    {
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (g_status.state == State::Downloading || g_status.state == State::Extracting)
                return;
            g_status.state = State::Downloading;
            g_status.message = "Baixando...";
        }
        std::thread(worker, root, url()).detach();
    }

    Status status()
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        Status copy = g_status;
        if (copy.state == State::Downloading && !g_partial.empty())
        {
            std::error_code error;
            const auto size = std::filesystem::file_size(g_partial, error);
            if (!error)
                copy.bytes = size;
        }
        return copy;
    }

    void count(const std::filesystem::path &root, size_t &videos, size_t &textures)
    {
        videos = textures = 0;
        std::error_code error;
        for (const auto &entry : std::filesystem::directory_iterator(root / "mods" / "videos" / "hd", error))
            videos += entry.is_regular_file() ? 1 : 0;
        error.clear();
        for (const auto &entry : std::filesystem::directory_iterator(root / "mods" / "texturas" / "hd", error))
            textures += entry.path().extension() == ".png" ? 1 : 0;
    }

    bool createShortcut(const std::filesystem::path &root, std::string &message)
    {
#ifdef _WIN32
        wchar_t exe[32768];
        const DWORD length = GetModuleFileNameW(nullptr, exe, static_cast<DWORD>(std::size(exe)));
        if (length == 0 || length >= std::size(exe))
        {
            message = "Não deu para achar o exe do jogo.";
            return false;
        }
        std::error_code error;
        std::filesystem::path icon = root / "mods" / "icone" / "icone.ico";
        const bool packIcon = std::filesystem::is_regular_file(icon, error);
        if (!packIcon)
            icon = exe; // sem o pacote HD: ícone embutido no exe

        PWSTR desktopRaw = nullptr;
        if (FAILED(SHGetKnownFolderPath(FOLDERID_Desktop, 0, nullptr, &desktopRaw)))
        {
            message = "Não deu para achar a Área de Trabalho.";
            return false;
        }
        const std::filesystem::path link = std::filesystem::path(desktopRaw) / L"Ben 10 Protetor da Terra.lnk";
        CoTaskMemFree(desktopRaw);

        const HRESULT init = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        bool ok = false;
        IShellLinkW *shell = nullptr;
        if (SUCCEEDED(CoCreateInstance(__uuidof(ShellLink), nullptr, CLSCTX_INPROC_SERVER, __uuidof(IShellLinkW),
                                       reinterpret_cast<void **>(&shell))))
        {
            shell->SetPath(exe);
            shell->SetWorkingDirectory(std::filesystem::path(exe).parent_path().c_str());
            shell->SetIconLocation(icon.c_str(), 0);
            shell->SetDescription(L"Ben 10: Protetor da Terra (port para PC)");
            IPersistFile *file = nullptr;
            if (SUCCEEDED(shell->QueryInterface(__uuidof(IPersistFile), reinterpret_cast<void **>(&file))))
            {
                ok = SUCCEEDED(file->Save(link.c_str(), TRUE));
                file->Release();
            }
            shell->Release();
        }
        if (SUCCEEDED(init))
            CoUninitialize();
        message = ok ? std::string("Atalho criado na Área de Trabalho") + (packIcon ? " com o ícone do pacote HD." : ".")
                     : "Não deu para criar o atalho.";
        return ok;
#else
        (void)root;
        message = "Só no Windows.";
        return false;
#endif
    }
}
