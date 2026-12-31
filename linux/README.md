# Dino Crisis ME on Linux

## Setup window

Keep `DinoCrisisME_Setup_Linux.sh` and `DinoCrisisME_Setup.exe` in one folder and run the first one (a double click, or
`bash DinoCrisisME_Setup_Linux.sh`). It takes the mod's files out of the second, installs the build tools that are missing
with your package manager and builds the native version. `--text` asks its questions in the terminal, `--help` lists the rest.
On a read-only system (SteamOS, Bazzite, Silverblue) the build tools go into a distrobox container.

## By hand

Two ways. Both build the game from your own disc image: nothing of the game comes with the mod.

1. **Wine**: the Windows setup and the Windows game in a Wine prefix of their own (`linux/dcme-wine`).
2. **Native**: a Linux program built with your system's compiler and libraries (`installer/dcme_install_linux.py`).

Linux support is based on the work of Alef Felix (ariusxi), pull request #27.

## Wine

You need:

- 64-bit Wine with `winepath`;
- a working Vulkan driver;
- `DinoCrisisME_unpacked.zip` from Releases, unpacked: the Windows setup takes Python, the compiler, SDL2 and the
  Vulkan headers from it;
- a supported disc image (the Track 1 `.bin`).

```sh
bash linux/dcme-wine --package /path/to/DinoCrisisME_unpacked doctor
bash linux/dcme-wine --package /path/to/DinoCrisisME_unpacked install "/path/to/Track 1.bin" ~/Games/DinoCrisisME
bash linux/dcme-wine run ~/Games/DinoCrisisME
```

The Wine prefix is `~/.local/share/dcme/wineprefix` (`WINEPREFIX` or `--prefix` changes it).

## Native

Build tools (Debian and Ubuntu names; setup prints the command for apt, dnf, pacman or zypper):

```sh
sudo apt install build-essential clang cmake ninja-build pkg-config libsdl2-dev libvulkan-dev libpng-dev \
  libavcodec-dev libavformat-dev libavutil-dev libswscale-dev libswresample-dev
```

Then, from the unpacked `DinoCrisisME_unpacked.zip`:

```sh
python3 installer/dcme_install_linux.py -DiscPath "/path/to/Track 1.bin" -InstallPath ~/Games/DinoCrisisME
~/Games/DinoCrisisME/DinoCrisisME.sh
```

Setup runs the same steps as on Windows and builds `DinoCrisisME` with Clang (or GCC).
The game folder holds the program, `dcme_data.pak`, `data/`, `mods/` and `DinoCrisisME.sh`.
`DinoCrisisME.sh` starts the game and writes `DinoCrisisME_log.txt`.
A menu entry goes to `~/.local/share/applications`.
In a distrobox (SteamOS) setup also writes `DinoCrisisME-host.sh`, which starts the game from the host.

### What differs from Windows

- NVIDIA DLSS and AMD FSR are not in the native build.
- RetroAchievements: the game uses the system's libcurl (`libcurl.so.4`); the sign-in window needs `zenity` or `kdialog`.
- HD texture packs: PNG, JPEG, TGA and BMP pictures are imported; WEBP, DDS, TIFF, JPEG XL and AVIF are skipped.
- Mouse look: if the desktop gives no relative mouse movement (gamescope, some Wayland desktops), the game keeps the
  cursor in the window and reads its moves itself. `DC_MOUSE_MODE=relative|warp|centre` picks one way.
- Fonts: the system's sans font (fontconfig; DejaVu, Noto or Liberation).
