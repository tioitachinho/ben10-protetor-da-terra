# Ben 10: Protector of Earth for PC 0.1.2

Native Windows port of Ben 10: Protector of Earth (PS2, Europe, SLES-54952), made by static recompilation. **You only provide the ISO of your own copy of the game.** The package includes no files from the disc. The port starts in Brazilian Portuguese; switch to the original English in the settings (**Idioma / Language**).

## Install and first run
1. Download `ben10-port-0.1.2.zip` from [Releases](../../releases) and extract the whole ZIP to a writable folder outside `Program Files` and synced folders (OneDrive, Dropbox etc.).
2. Open `Ben10.exe`. On first run the **Arquivos do jogo** (Game files) screen opens: click PROCURAR (Browse) and pick your ISO. The files are extracted to the `jogo` folder (about 2.5 GB). The ISO is only read, never changed, and is not needed afterwards.
3. Press **JOGAR** (Play).

Requirements: Windows 10/11 64-bit and a Vulkan GPU. On first start the screen may stay black for a few seconds while shaders are prepared; they are then kept in the `cache` folder.

## Settings
F1 in game opens the menu: video, audio, controller, language and saves, plus a button to restart the game. F11 switches between fullscreen and window, and F12 takes a screenshot (`logs` folder). Saves are in `jogo\mc0` and `jogo\mc1`, with 5 automatic backups.

In the controls settings you can pick the button icons shown in the game and in the menus: PlayStation, Xbox or Nintendo. Only the drawing changes.

## Reporting a problem
Use the **Informar problema** (Report a problem) button on the start screen or in the F1 menu. It opens an issue in the browser, already filled with the version, Windows, the graphics card and the game options. Nothing is sent by itself: you review and send it on the site, with your GitHub account. Issues are public; if you attach a file from the `logs` folder, it shows the path of the game folder on your PC.

## Optional packs
Download them with the **Pacotes** (Packs) button on the start screen, or both at once in step 2 of the **Arquivos do jogo** screen.
- **HD Pack:** upscaled textures and videos and the logo icon.
- **Dubbed music:** the opening in Portuguese. It plays when the language is Portuguese; in English the original plays. It can be turned off in the audio settings.

## Updates
The game checks GitHub when it opens and tells you on the start screen when there is a new version. The **Atualização** (Update) screen shows what changed, installs after you confirm, and can go back to the previous version. Saves, settings, game files and packs are not replaced.

Version 0.1.0 does not have this button yet: extract the new ZIP over the old folder and accept replacing the files.

## Building from source
Tools: Visual Studio Build Tools (x64), LLVM/clang-cl, CMake, Ninja, Python 3 and Ghidra. Copy the `SLES_549.52` ELF from your own ISO to `jogo/`, recompile it with `ps2xRecomp` and `ben10/config/ben10.toml` (the generated code **must not be redistributed**). Get [paraLLEl-GS](https://github.com/Arntzen-Software/parallel-gs) (commit `cc6184a`, with submodules) into `ferramentas/parallel-gs` and apply `ben10/parallel-gs/ben10.patch` with `git apply`. Then run `ben10/ferramentas/compilar_release.bat` and `ben10/ferramentas/montar_pacote.ps1`.

## License and notices
Code under GPL-3.0. See [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md), [CREDITS.md](CREDITS.md) and [LEGAL.md](LEGAL.md). Non-profit fan project.
