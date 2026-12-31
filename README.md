# Dino Crisis - Modern Edition

A fan mod of Dino Crisis (PS1, 1999): the game is rebuilt from your own disc into a native Windows or Linux program, made to look and play like the Resident Evil remakes.

**Download:** `DinoCrisisME_Setup.exe` on the [Releases](../../releases) page. For Linux also `DinoCrisisME_Setup_Linux.sh`.

## Install on Windows

1. Download `DinoCrisisME_Setup.exe` and run it.
2. Choose your disc image (Track 1 `.bin` or `.cue`).
3. Choose the folder where to install and press **Install**.

NVIDIA DLSS (GeForce RTX) and AMD FSR (Radeon) are optional: tick them and Setup downloads them from NVIDIA and AMD, or choose your own files.

Remove the game: delete its folder (saves and mods too) and the shortcut.

Portable: the game folder can be moved with the disc image in it.

Without the setup window: download `DinoCrisisME_unpacked.zip` from Releases (the same files Setup carries), unpack it and run from that folder:

```
mod\tools\python\python.exe -I installer\dcme_install.py -DiscPath "D:\Dino Crisis (USA) (v1.1) (Track 1).bin" -InstallPath "C:\Games\DinoCrisisME"
```

## Install on Linux

1. Keep `DinoCrisisME_Setup_Linux.sh` and `DinoCrisisME_Setup.exe` in one folder: the first takes the mod's files out of the second.
2. Run `DinoCrisisME_Setup_Linux.sh`, or `bash DinoCrisisME_Setup_Linux.sh` in a terminal.
3. Choose your disc image and the folder, press **Install**. Missing build tools are installed by your system's package manager, it asks for your password.

The game becomes a Linux program, Wine and Proton are not needed. NVIDIA DLSS and AMD FSR are not in it.

## Features

- Camera over the shoulder, Action (further back and higher) or first person
- Modern controls and movement, or the original ones
- Lighting and shadows from the lamps of the rooms, materials, ambient occlusion, anti-aliasing
- Path tracing on video cards with ray tracing
- NVIDIA DLSS and AMD FSR (Windows)
- Facial animation and lip sync
- Widescreen 16:9, 21:9 and 32:9 without stretching, or the original 4:3
- Render resolution up to 4K, 30 to 2000 FPS
- RetroAchievements (Casual mode)
- Many quality-of-life options
- Keyboard and mouse or a gamepad, every button can be remapped
- HD texture packs: unpack the pack into `mods` and start the game
- HD movies: put the videos into `mods`, their names do not matter
- Mod support: a mods folder the game picks up while running, and [Dino Crisis ME Studio](../../../Dino-Crisis-Studio) to export and replace characters, rooms, textures, sounds and videos

## How it works

Nothing of the game is in this repository or in the installer. Setup reads your own disc image, recompiles the game's code to C and builds it on your PC together with the mod (a few minutes). The compiler and everything else it needs come with Setup.

That is also why there is no ready-made game to download: the built game contains code from your disc.

## Requirements

Your own Dino Crisis disc image (Track 1 `.bin` or `.cue`), one of:

| Disc | Code | |
|---|---|---|
| Dino Crisis (USA) v1.1 | SLUS-00922 | |
| Dino Crisis (USA) v1.0 | SLUS-00922 | |
| Dino Crisis (Europe) PAL, English | SLES-02207 | + `.sbi` |
| Dino Crisis (France) PAL | SLES-02208 | + `.sbi` |
| Dino Crisis (Germany) PAL | SLES-02209 | + `.sbi` |
| Dino Crisis (Italy) PAL | SLES-02210 | + `.sbi` |
| Dino Crisis (Spain) PAL | SLES-02211 | + `.sbi` |
| Dino Crisis (Japan) | SLPS-02180 | |
| Dino Crisis, Russian translations | SLUS-00922 | the USA disc translated: VIT / Akella (also v2 and ViT v3), Vector, Golden Leon, Enterity, RGR Studio, Paradox, Paradox / Akella |
| Dino Crisis, Russian voice-over | SLPS-02180 | the Japanese disc, by SRU |
| Dino Crisis, Arabic translation | SLPS-02180 | by abodora |
| Dino Crisis, Brazilian Portuguese | SLUS-00922 | the USA disc patched with the fan translation v1.3 by Lion-Man, Master_Luc and ajkmetiuk; also with the Brazilian Portuguese fan dub |
| Dino Crisis, Polish | SLUS-00922 | the USA disc patched with the fan translation 0.9.0-beta.1 by RetroFajne.pl |

`.sbi` is the LibCrypt file of a PAL disc, next to the image (the same file DuckStation uses).

Windows 10 or 11, 64-bit, or 64-bit Linux (x86-64), a graphics card with Vulkan.

## Known issues

- Integrated graphics. At the first start the game turns its graphics down once: Shadows off, Anti-Aliasing SMAA, and Render Resolution 720p if it is still slow. You can change them in Modern Options > Graphics and Screen.
- Windows 11 Smart App Control. If setup stops at "Recompiling the game to C", this Windows feature is probably on. It only lets through apps it already knows, and the game is built from your disc right on your PC, so to Windows it is a brand-new app. To install and play, set Smart App Control to Off (Windows Security > App & browser control > Smart App Control settings) and run setup again.

## Reporting a problem

Send the log to the developer: `DinoCrisisME_log.txt` in the game's folder, or `install-log.txt` in the install folder if setup stopped. Attach it to an [issue](../../issues), or use the Discord link in the game's main menu.

The game runs slow: press F1 in the game, play the slow part, press F1 again and send `DinoCrisisME_perf.txt` (in the game's folder) too.

## What is in this repository

- `mod/` - everything Setup uses to build the game:
  - `src/` - the mod's runtime: renderer, camera, controls, menus, BIOS replacement, mods loader
  - `patches/` - the mod's changes to the recompiler framework
  - `generated/`, `versions/` - hooks into the recompiled game code, per disc version
  - `shaders/`, `assets/`, `config/`, `collision/` - shaders, the mod's own images and data, default settings, camera collision
  - `roombake/` - the baked light of the rooms: light, shadows and ambient occlusion computed in advance
  - `build/`, `project/`, `tools/` - build plans, the game project, the scripts Setup runs
- `installer/` - the setup window (`Setup.cs`), the install scripts (`dcme_install.py`, `dcme_install_linux.py`), the README that comes with Setup
- `linux/` - the setup for Linux

Not here: the compiler (llvm-mingw), Python, SDL2 and the Vulkan headers. Setup and `DinoCrisisME_unpacked.zip` carry them. The recompiler framework [psxrecomp](https://github.com/mstan/psxrecomp) is downloaded by Setup at a fixed commit.

## Credits

Linux: based on the work of Alef Felix ([ariusxi](https://github.com/ariusxi)), pull request #27.

## Licence

The mod's own files: MIT (`LICENSE`). Recompiler framework and the mod's changes to it: PolyForm Noncommercial 1.0.0. Other parts: `mod/THIRD-PARTY.txt`.

Dino Crisis belongs to Capcom. This is a free fan mod, not made or endorsed by Capcom. The installed game holds code recompiled from your disc: for your own use, do not share or sell it.
