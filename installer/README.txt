DINO CRISIS - Modern Edition v1.08

Dino Crisis (PS1) for Windows: over-the-shoulder camera, widescreen,
modern graphics.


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
    the fan translation v1.3 by Lion-Man, Master_Luc and ajkmetiuk
  Dino Crisis, Polish                  SLUS-00922   the USA disc patched with
    the fan translation 0.9.0-beta.1 by RetroFajne.pl

.sbi: the LibCrypt file of your PAL disc dump, next to the image (the same
file DuckStation uses); the game says if it is the file of another disc.
Setup checks the image and says if it is not supported.


INSTALL

  1. Download DinoCrisisME_Setup.exe and run it.
  2. Choose your disc image (Track 1 .bin or .cue).
  3. Choose the folder where to install and press Install.

  Without the setup window: download DinoCrisisME_unpacked.zip from
  Releases (the same files Setup carries), unpack it and run from that
  folder:

  mod\tools\python\python.exe -I installer\dcme_install.py -DiscPath "D:\Dino Crisis (USA) (v1.1) (Track 1).bin" -InstallPath "C:\Games\DinoCrisisME"

  Windows 10 or 11, 64-bit, a graphics card with Vulkan.


KNOWN ISSUES

  Integrated graphics. At the first start the game turns its graphics
  down once: Shadows off, Ambient Occlusion Low, Anti-Aliasing SMAA,
  and Render Resolution 720p if it is still slow.
  You can change them in Modern Options > Graphics.

  Windows 11 Smart App Control. If setup stops at "Recompiling the game
  to C", this Windows feature is probably on. It only lets through apps
  it already knows, and the game is built from your disc right on your
  PC, so to Windows it is a brand-new app. To install and play, set
  Smart App Control to Off (Windows Security > App & browser control >
  Smart App Control settings) and run setup again.


PROBLEMS

  Send the log to the developer (Discord link in the main menu, or
  github.com/Rotmill/Dino-Crisis-Modern-Edition/issues):
  DinoCrisisME_log.txt next to DinoCrisisME.exe, or install-log.txt in
  the install folder if setup stopped.

  The game runs slow: press F1 in the game, play the slow part, press F1
  again and send DinoCrisisME_perf.txt (next to DinoCrisisME.exe) too.


Quicksave: F10 save, F7 or Del load, PageUp / PageDown slot (100 slots,
data\quicksaves). To change the keys: MODERN OPTIONS > CONTROLS.
Remove the game: Uninstall.exe in its folder (the saves and mods there go too).
Portable: the game folder can be moved with the disc image in it.
Mods: the mods folder next to DinoCrisisME.exe, made with Dino Crisis ME
Studio (separate download). A downloaded mod: its folder into mods.
HD texture packs: unpack the pack into a folder in
mods\Third-Party Texture Packs and start the game.

Dino Crisis belongs to Capcom. This is a fan mod, not made or endorsed by
Capcom. Mod: MIT (LICENSE.txt). Recompiler framework: PolyForm
Noncommercial, noncommercial use only. Other parts: THIRD-PARTY.txt.
The installed game holds code recompiled from your disc: for your own use,
do not share or sell it.
