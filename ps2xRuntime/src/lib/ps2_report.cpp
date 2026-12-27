#include "runtime/ps2_report.h"

#include "runtime/ps2_settings.h"
#include "runtime/ps2_update.h"
#include "runtime/ps2_window_mode.h"

#include <cstdio>
#include <cstdlib>
#include <iostream>
#include <mutex>

#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#endif

namespace
{
    constexpr const char *kNewIssue = "https://github.com/tioitachinho/ben10-protetor-da-terra/issues/new";

    std::mutex g_mutex;
    std::string g_gpu;

    std::string encode(const std::string &text)
    {
        std::string out;
        for (const unsigned char c : text)
        {
            if ((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_' || c == '.' || c == '~')
                out += static_cast<char>(c);
            else
            {
                char hex[4];
                std::snprintf(hex, sizeof(hex), "%%%02X", c);
                out += hex;
            }
        }
        return out;
    }

#ifdef _WIN32
    std::string narrow(const wchar_t *text)
    {
        const int size = WideCharToMultiByte(CP_UTF8, 0, text, -1, nullptr, 0, nullptr, nullptr);
        if (size <= 1)
            return {};
        std::string out(static_cast<size_t>(size), '\0');
        WideCharToMultiByte(CP_UTF8, 0, text, -1, out.data(), size, nullptr, nullptr);
        out.pop_back();
        return out;
    }
#endif

    std::string gpuName()
    {
        {
            std::lock_guard<std::mutex> lock(g_mutex);
            if (!g_gpu.empty())
                return g_gpu;
        }
        std::string names;
#ifdef _WIN32
        DISPLAY_DEVICEW device{};
        device.cb = sizeof(device);
        for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &device, 0); ++i)
        {
            const std::string name = narrow(device.DeviceString);
            if ((device.StateFlags & DISPLAY_DEVICE_ATTACHED_TO_DESKTOP) && !name.empty() && names.find(name) == std::string::npos)
                names += (names.empty() ? "" : " + ") + name;
            device.cb = sizeof(device);
        }
#endif
        return names.empty() ? "?" : names;
    }

    std::string systemName()
    {
#ifdef _WIN32
        // GetVersionEx mente sem manifesto; RtlGetVersion não.
        using GetVersionFn = LONG(WINAPI *)(OSVERSIONINFOW *);
        OSVERSIONINFOW info{};
        info.dwOSVersionInfoSize = sizeof(info);
        if (const HMODULE ntdll = GetModuleHandleW(L"ntdll.dll"))
        {
            const auto get = reinterpret_cast<GetVersionFn>(reinterpret_cast<void *>(GetProcAddress(ntdll, "RtlGetVersion")));
            if (get && get(&info) == 0)
                return std::string(info.dwBuildNumber >= 22000 ? "Windows 11" : "Windows 10") + " (" + std::to_string(info.dwBuildNumber) + ")";
        }
        return "Windows";
#else
        return "?";
#endif
    }
}

namespace ps2x::report
{
    void setGpu(const std::string &name)
    {
        std::lock_guard<std::mutex> lock(g_mutex);
        g_gpu = name;
    }

    std::string issueUrl()
    {
        const bool english = settings::get("language", "language") == "en";
        const auto option = [](const char *section, const char *key) { return settings::get(section, key); };
        const std::string setup = "- Port " + update::installedVersion() + ", " + systemName() + "\n- GPU: " + gpuName() +
                                  "\n- renderer=" + option("video", "renderer") + ", resolution=" + option("video", "internal_resolution") +
                                  ", window=" + option("video", "window") + ", aspect=" + option("video", "aspect") +
                                  ", hd_textures=" + option("video", "hd_textures") + ", hd_videos=" + option("video", "hd_videos") +
                                  ", language=" + option("language", "language") + "\n";
        std::string title, body;
        if (english)
        {
            title = "Problem: ";
            body = "**What happened?**\n\n\n**Where in the game?** (level, menu, video)\n\n\n**How can I make it happen again?**\n\n\n"
                   "**Picture or log** (optional): drag here an F12 capture, or `ultima_partida.txt` and `partida_anterior.txt` "
                   "from the `logs` folder. The logs show the path of the game folder.\n\n---\n" + setup;
        }
        else
        {
            title = "Problema: ";
            body = "**O que aconteceu?**\n\n\n**Em que parte do jogo?** (fase, menu, vídeo)\n\n\n**Como fazer acontecer de novo?**\n\n\n"
                   "**Imagem ou log** (opcional): arraste para cá uma captura (F12) ou os arquivos `ultima_partida.txt` e "
                   "`partida_anterior.txt` da pasta `logs`. Os logs mostram o caminho da pasta do jogo.\n\n---\n" + setup;
        }
        return std::string(kNewIssue) + "?title=" + encode(title) + "&body=" + encode(body);
    }

    bool openIssue()
    {
        const std::string url = issueUrl();
        window_mode::minimizeIfFullscreen(); // senão o navegador abre atrás do jogo
        if (const char *test = std::getenv("PS2X_ISSUE_TESTE"); test && *test == '1')
        {
            std::cerr << "[issue] " << url << std::endl;
            return true;
        }
#ifdef _WIN32
        const std::wstring wide(url.begin(), url.end()); // só ASCII: já codificado
        return reinterpret_cast<INT_PTR>(ShellExecuteW(nullptr, L"open", wide.c_str(), nullptr, nullptr, SW_SHOWNORMAL)) > 32;
#else
        return false;
#endif
    }
}
