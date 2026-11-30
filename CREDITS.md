# Credits

- **Midnight Club: L.A. Remix** by Rockstar London (Rockstar Games, 2008). None of the game is in this repository or the
  download: each player translates their own copy.
- The runtime, translator and installer are the AntStation Toolkit's PSP layer (public domain; its NOTICE lists code
  it took from other projects), built from this port's first runtime together with Rock Band Unplugged's.
- The launcher, and the packaging method, come from
  [1NSANE: Recompiled](https://github.com/AntAir267/1nsane-recompiled) by way of Hard Truck 2's port (public domain).
- [PPSSPP](https://www.ppsspp.org) (GPL 2 or later) is not part of this project. Setup runs the player's own installed
  copy to get the game's decrypted program. It was also the reference for the instruction check (the toolkit's psp/tools/insntest.py).
- The icon is drawn for this project (lettering only, no game art).

Libraries the game uses (their licences are in the AppImage, under usr/lib/mclr-recompiled/licenses):

- [SDL3](https://github.com/libsdl-org/SDL) (zlib licence): window, input, controllers, audio output. Linked statically.
- [FFmpeg](https://ffmpeg.org) 8.0.1 (LGPL 2.1 or later), built small and static: only the ATRAC3, ATRAC3+ and H.264
  decoders, with its source tarball and build options in the download.
- [DejaVu Fonts](https://dejavu-fonts.github.io) (free licence, assets/DejaVu-LICENSE.txt): the native screens' text and the
  letters on the Xbox prompts.
- Vulkan (the system's loader and driver).

The AppImage also carries:

- [Zig](https://ziglang.org) 0.17.0 (MIT licence; LLVM's libc++, libc++abi and libunwind inside it): compiles the game on the
  player's computer.
- [Python](https://www.python.org) 3.14 (PSF licence), from python-build-standalone: runs the translator and the installer.
