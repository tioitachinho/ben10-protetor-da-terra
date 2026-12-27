#include "runtime/ps2_window_mode.h"

#include "runtime/ps2_settings.h"

#include "raylib.h"

#include <algorithm>
#include <iostream>
#include <string>

namespace
{
    namespace settings = ps2x::settings;

    int g_restoreWidth = 0, g_restoreHeight = 0;
    std::string g_lastFullscreen = "fullscreen";

    std::string currentMode()
    {
        return IsWindowFullscreen() ? "fullscreen" : IsWindowState(FLAG_BORDERLESS_WINDOWED_MODE) ? "borderless" : "windowed";
    }

    void switchMode(const std::string &current, const std::string &wanted)
    {
        const int monitor = GetCurrentMonitor();
        const int monitorWidth = GetMonitorWidth(monitor), monitorHeight = GetMonitorHeight(monitor);
        if (current == "windowed")
        {
            g_restoreWidth = GetScreenWidth();
            g_restoreHeight = GetScreenHeight();
        }
        else if (current == "fullscreen")
            ToggleFullscreen();
        else
            ToggleBorderlessWindowed();

        if (wanted == "fullscreen")
        {
            SetWindowSize(monitorWidth, monitorHeight);
            ToggleFullscreen();
        }
        else if (wanted == "borderless")
            ToggleBorderlessWindowed();
        else
        {
            // Sem um tamanho de janela que caiba no monitor, usa dois terços dele.
            int width = g_restoreWidth, height = g_restoreHeight;
            if (width <= 0 || height <= 0 || width >= monitorWidth || height >= monitorHeight)
            {
                width = monitorWidth * 2 / 3;
                height = monitorHeight * 2 / 3;
            }
            SetWindowSize(width, height);
            const Vector2 origin = GetMonitorPosition(monitor);
            SetWindowPosition(static_cast<int>(origin.x) + (monitorWidth - width) / 2,
                              static_cast<int>(origin.y) + std::max(32, (monitorHeight - height) / 2));
        }
    }
}

namespace ps2x::window_mode
{
    void toggle()
    {
        settings::set("video", "window", settings::get("video", "window") == "windowed" ? g_lastFullscreen : "windowed");
        settings::save();
    }

    void update()
    {
        const bool shift = IsKeyDown(KEY_LEFT_SHIFT) || IsKeyDown(KEY_RIGHT_SHIFT); // Shift+F11: perfil
        if (IsKeyPressed(KEY_F11) && !shift)
            toggle();
        const std::string wanted = settings::get("video", "window");
        if (wanted != "windowed")
            g_lastFullscreen = wanted;
        if (IsWindowMinimized())
            return;
        // Só quando a opção muda: se o Windows recusar o modo, não insiste a cada quadro.
        static std::string applied;
        if (applied.empty())
            applied = currentMode();
        if (wanted == applied)
            return;
        switchMode(currentMode(), wanted);
        applied = wanted;
        std::cerr << "[janela] " << currentMode() << " " << GetScreenWidth() << "x" << GetScreenHeight() << std::endl;
    }

    bool minimizeIfFullscreen()
    {
        if (currentMode() == "windowed")
            return false;
        MinimizeWindow();
        return true;
    }
}
