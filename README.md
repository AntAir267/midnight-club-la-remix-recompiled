# Midnight Club: L.A. Remix: Recompiled

The PSP's Midnight Club: L.A. Remix, translated from its original code into C and rebuilt as a native Linux game:
Vulkan graphics at up to six times the PSP's resolution, controller support with Xbox button prompts,
skippable movies, and a PC SETTINGS page in the game's own Options menu. The original look is one option away.

None of the game is included. You need:

- your own disc image of the game: USA, ULUS10383, version 1.03;
- PPSSPP installed (free, ppsspp.org or Flathub). The game's program on the disc is encrypted and this project
  contains no way to decrypt it, so setup has your PPSSPP open the disc for a few seconds and keeps the program it
  decrypts. If you already have that dump, you can choose it instead.

## Playing

1. Download the AppImage and make it executable.
2. Run it and show it your disc image. It checks the image, then translates and compiles the game on your computer,
   once (a few minutes). It needs about 1.5 GB, more during the build.
3. After that it starts the game straight away.

Saves and settings live in ~/.local/share/mclr-native. You need a graphics driver with Vulkan 1.3.

Controller: right trigger accelerates, left trigger brakes, the left stick steers. A selects, B goes back. The
game's own Controls page changes the rest. Keyboard: arrow keys, X accelerate, W brake, Enter start.

Linux on x86-64 only. Multiplayer was left out.

## Steam Deck

1. In Desktop Mode, install PPSSPP from Discover (the Deck's app store), and put the AppImage and your disc image
   somewhere in your home folder.
2. Run the AppImage and set the game up as above. Building takes longer on the Deck than on a desktop PC.
3. To play in Game Mode, add the AppImage to Steam (Add a Non-Steam Game), then return to Game Mode and start it
   from your library. The Deck's buttons work like an Xbox controller.

PC SETTINGS has the graphics options: on the Deck, keep the draw distance and the heavier effects lower than on a
desktop PC for a steady frame rate.

## Not affiliated

This is an unofficial fan project, not made or endorsed by Rockstar Games or Take-Two Interactive. The game and its
names belong to them.

## Licence

This project's own code is public domain (LICENSE). It is built on the AntStation Toolkit (public domain). CREDITS.md
lists the libraries and their licences.
Building from source: BUILDING.md. How it works: DESIGN.md.
