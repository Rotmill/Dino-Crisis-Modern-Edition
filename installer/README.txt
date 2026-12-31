DINO CRISIS - Modern Edition v1.09

A fan mod of Dino Crisis (PS1): the game is rebuilt from your own disc
into a Windows or Linux program.

  Camera over the shoulder, Action or first person
  Modern or original controls, keyboard and mouse or a gamepad
  Lighting and shadows from the lamps of the rooms, path tracing
  NVIDIA DLSS and AMD FSR (Windows)
  Facial animation and lip sync
  Widescreen up to 32:9 or the original 4:3, up to 4K and 2000 FPS
  RetroAchievements
  Mods, HD texture packs and HD movies


DISC

Your own Dino Crisis disc image (not included), one of:

  Dino Crisis (USA) v1.1               SLUS-00922
  Dino Crisis (USA) v1.0               SLUS-00922
  Dino Crisis (Europe) PAL, English    SLES-02207   + .sbi
  Dino Crisis (France) PAL             SLES-02208   + .sbi
  Dino Crisis (Germany) PAL            SLES-02209   + .sbi
  Dino Crisis (Italy) PAL              SLES-02210   + .sbi
  Dino Crisis (Spain) PAL              SLES-02211   + .sbi
  Dino Crisis (Japan)                  SLPS-02180
  Dino Crisis, Russian translations    SLUS-00922   the USA disc translated:
    VIT / Akella (also v2 and ViT v3), Vector, Golden Leon, Enterity,
    RGR Studio, Paradox, Paradox / Akella
  Dino Crisis, Russian voice-over      SLPS-02180   the Japanese disc, by SRU
  Dino Crisis, Arabic translation      SLPS-02180   by abodora
  Dino Crisis, Brazilian Portuguese    SLUS-00922   the USA disc patched with
    the fan translation v1.3 by Lion-Man, Master_Luc and ajkmetiuk;
    also with the Brazilian Portuguese fan dub
  Dino Crisis, Polish                  SLUS-00922   the USA disc patched with
    the fan translation 0.9.0-beta.1 by RetroFajne.pl

.sbi: the LibCrypt file of your PAL disc dump, next to the image (the same
file DuckStation uses); the game says if it is the file of another disc.
Setup checks the image and says if it is not supported.


INSTALL ON WINDOWS

  1. Run DinoCrisisME_Setup.exe.
  2. Choose your disc image (Track 1 .bin or .cue).
  3. Choose the folder where to install (by default next to Setup) and
     press Install.

  NVIDIA DLSS (GeForce RTX, optional): tick it and Setup downloads it
  from NVIDIA, or choose your own nvngx_dlss.dll.
  AMD FSR (Radeon, optional): tick it and Setup downloads it from AMD,
  or choose your own amd_fidelityfx_upscaler_vk.dll.

  Without the setup window: download DinoCrisisME_unpacked.zip from
  Releases on GitHub (the same files Setup carries), unpack it and run
  from that folder:

  mod\tools\python\python.exe -I installer\dcme_install.py -DiscPath "D:\Dino Crisis (USA) (v1.1) (Track 1).bin" -InstallPath "C:\Games\DinoCrisisME"

  With NVIDIA DLSS: add -Dlss download at the end.
  With AMD FSR: add -Fsr download at the end.

  Windows 10 or 11, 64-bit, a graphics card with Vulkan.


INSTALL ON LINUX

  1. Keep DinoCrisisME_Setup_Linux.sh and DinoCrisisME_Setup.exe in one
     folder: the first takes the mod's files out of the second.
  2. Run DinoCrisisME_Setup_Linux.sh. If your file manager opens it as
     text, open a terminal in that folder:
     bash DinoCrisisME_Setup_Linux.sh
  3. Choose your disc image and the folder, press Install. Missing build
     tools are installed by your system's package manager, it asks for
     your password.

  The game becomes a Linux program, Wine and Proton are not needed.
  NVIDIA DLSS and AMD FSR are not in it.
  RetroAchievements: the sign-in window needs zenity or kdialog.
  64-bit PC (x86-64), Python 3.7 or newer, a graphics card with Vulkan.


KNOWN ISSUES

  Integrated graphics. At the first start the game turns its graphics
  down once: Shadows off, Anti-Aliasing SMAA, and Render Resolution 720p
  if it is still slow.
  You can change them in Modern Options > Graphics and Screen.

  Windows 11 Smart App Control. If setup stops at "Recompiling the game
  to C", this Windows feature is probably on. It only lets through apps
  it already knows, and the game is built from your disc right on your
  PC, so to Windows it is a brand-new app. To install and play, set
  Smart App Control to Off (Windows Security > App & browser control >
  Smart App Control settings) and run setup again.


PROBLEMS

  Send the log to the developer (Discord link in the main menu, or
  github.com/Rotmill/Dino-Crisis-Modern-Edition/issues):
  DinoCrisisME_log.txt in the game's folder, or install-log.txt in the
  install folder if setup stopped.

  The game runs slow: press F1 in the game, play the slow part, press F1
  again and send DinoCrisisME_perf.txt (in the game's folder) too.


First start and after a graphics driver update: the game prepares its
shaders, this takes a while.
Quicksave: F10 save, F7 or Del load, PageUp / PageDown slot (100 slots,
data\quicksaves). To change the keys: MODERN OPTIONS > CONTROLS.
Remove the game: delete its folder (saves and mods too) and the shortcut.
Portable: the game folder can be moved with the disc image in it.
Mods: the mods folder in the game's folder, made with Dino Crisis ME
Studio (separate download). A downloaded mod: its folder into mods.
HD texture packs: unpack the pack into mods and start the game.
HD movies: put the videos into mods, their names do not matter.

Dino Crisis belongs to Capcom. This is a fan mod, not made or endorsed by
Capcom. Mod: MIT (LICENSE.txt). Recompiler framework: PolyForm
Noncommercial, noncommercial use only. Other parts: THIRD-PARTY.txt.
The installed game holds code recompiled from your disc: for your own use,
do not share or sell it.
