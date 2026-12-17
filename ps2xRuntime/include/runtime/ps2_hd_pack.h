#ifndef PS2_HD_PACK_H
#define PS2_HD_PACK_H

#include <cstdint>
#include <filesystem>
#include <string>

// HD pack (videos and textures upscaled from the game, kept out of the port's package): a .zip
// attached to a GitHub release, holding mods/videos/hd, mods/texturas/hd and mods/texturas/hd_en.
// The F1 menu downloads it in the background and extracts it next to the game's folder.
// PS2X_HD_PACK_URL=<url> picks another file.
namespace ps2x::hdpack
{
    enum class State : uint8_t
    {
        Idle,
        Downloading,
        Extracting,
        Done,
        Failed,
    };

    struct Status
    {
        State state = State::Idle;
        uint64_t bytes = 0; // downloaded so far
        uint64_t total = 0; // size of the file (0: unknown)
        std::string message;
    };

    std::string url();
    // root: the folder that holds mods/ (the parent of the game's ELF folder).
    void start(const std::filesystem::path &root);
    Status status();
    // Files already in the HD folders.
    void count(const std::filesystem::path &root, size_t &videos, size_t &textures);
    // Desktop shortcut to the exe, with the HD pack's icon (mods/icone/icone.ico) when installed.
    bool createShortcut(const std::filesystem::path &root, std::string &message);
}

#endif // PS2_HD_PACK_H
