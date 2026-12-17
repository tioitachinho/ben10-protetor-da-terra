#include "ps2_win_dialogs.h"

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
#include <shobjidl.h>
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#endif

namespace ps2x::dialogs
{
    namespace
    {
        std::mutex g_mutex;
        bool g_busy = false;
        bool g_ready = false;
        Kind g_kind = Kind::IsoFile;
        std::filesystem::path g_path;

#ifdef _WIN32
        std::filesystem::path show(Kind kind, HWND owner, const std::wstring &title, const std::filesystem::path &initial)
        {
            std::filesystem::path chosen;
            if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)))
                return chosen;
            IFileOpenDialog *dialog = nullptr;
            if (SUCCEEDED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_ALL, IID_PPV_ARGS(&dialog))))
            {
                DWORD options = 0;
                dialog->GetOptions(&options);
                options |= FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST;
                if (kind == Kind::Folder)
                    options |= FOS_PICKFOLDERS;
                else
                {
                    options |= FOS_FILEMUSTEXIST;
                    const COMDLG_FILTERSPEC filters[] = {{L"Imagem de disco do PS2 (*.iso)", L"*.iso"},
                                                         {L"Todos os arquivos", L"*.*"}};
                    dialog->SetFileTypes(2, filters);
                }
                dialog->SetOptions(options);
                dialog->SetTitle(title.c_str());
                std::error_code error;
                const std::filesystem::path folder = std::filesystem::is_directory(initial, error) ? initial : initial.parent_path();
                IShellItem *start = nullptr;
                if (!folder.empty() &&
                    SUCCEEDED(SHCreateItemFromParsingName(folder.wstring().c_str(), nullptr, IID_PPV_ARGS(&start))))
                {
                    dialog->SetFolder(start);
                    start->Release();
                }
                if (SUCCEEDED(dialog->Show(owner)))
                {
                    IShellItem *item = nullptr;
                    if (SUCCEEDED(dialog->GetResult(&item)))
                    {
                        PWSTR name = nullptr;
                        if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &name)))
                        {
                            chosen = name;
                            CoTaskMemFree(name);
                        }
                        item->Release();
                    }
                }
                dialog->Release();
            }
            CoUninitialize();
            return chosen;
        }
#endif
    }

    bool start(Kind kind, void *owner, const std::wstring &title, const std::filesystem::path &initial)
    {
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (g_busy)
                return false;
            g_busy = true;
            g_ready = false;
            g_kind = kind;
        }
#ifdef _WIN32
        std::thread([kind, owner, title, initial]() {
            const std::filesystem::path chosen = show(kind, static_cast<HWND>(owner), title, initial);
            std::lock_guard<std::mutex> lock(g_mutex);
            g_path = chosen;
            g_busy = false;
            g_ready = true;
        }).detach();
#else
        (void)owner;
        (void)title;
        (void)initial;
        std::lock_guard<std::mutex> lock(g_mutex);
        g_busy = false;
        g_ready = true;
        g_path.clear();
#endif
        return true;
    }

    bool busy()
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        return g_busy;
    }

    bool result(Kind &kind, std::filesystem::path &path)
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        if (!g_ready)
            return false;
        g_ready = false;
        kind = g_kind;
        path = g_path;
        return true;
    }

    bool relaunch()
    {
#ifdef _WIN32
        wchar_t exe[4096];
        const DWORD length = GetModuleFileNameW(nullptr, exe, 4096);
        if (length == 0 || length >= 4096)
            return false;
        std::wstring command = GetCommandLineW();
        STARTUPINFOW startup{};
        startup.cb = sizeof(startup);
        PROCESS_INFORMATION process{};
        if (!CreateProcessW(exe, command.data(), nullptr, nullptr, FALSE, 0, nullptr, nullptr, &startup, &process))
            return false;
        CloseHandle(process.hThread);
        CloseHandle(process.hProcess);
        return true;
#else
        return false;
#endif
    }
}
