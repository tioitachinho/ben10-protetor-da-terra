#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

// HD replacements for a game's own movies (mods/videos/hd/<name>.mkv or .mp4).
// The game keeps playing its original movie (sound, timing, skipping); the game override
// reports which movie and which frame is on screen, and the window draws the matching
// frame of the HD file over the picture instead.
namespace ps2x::hdvideo
{
    // Folder that holds the HD files; set once at start.
    void setFolder(const std::filesystem::path &folder);

    // Game thread, once per game frame: the movie on screen (name without extension, nullptr
    // when none), its current frame (counted from 1) and its frame count.
    void report(const char *name, uint32_t frame, uint32_t frames);

    // Window thread, after the game picture was drawn into picture (x, y, width, height):
    // draws the HD frame over it when one is ready. Returns true when it drew.
    bool draw(float x, float y, float width, float height);

    // Window thread: the movie on screen (empty when none) and its current frame.
    std::string current(uint32_t &frame);
}
