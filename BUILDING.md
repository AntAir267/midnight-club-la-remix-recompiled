# Building

Developers build from source; players use the AppImage (README.md), which does all of this for them on first run.

You need clang 20, make, Python 3, the Vulkan loader and headers, glslangValidator, SDL3 in third_party/sdl3 and FFmpeg
in third_party/ffmpeg-rel. The runtime and translator are the AntStation Toolkit's PSP layer, the submodule
third_party/antstation (`git submodule update --init`); this repo holds Midnight Club's own parts: game/ and config/.

1. Put your disc image in ~/.local/share/mclr-native/disc/ and your decrypted program at
   ~/.local/share/mclr-native/elf/EBOOT.elf (third_party/antstation/psp/tools/install.py does both).
2. `make` translates it into gen/ and builds build/mclr; `make install` adds it to the applications menu. gen/ holds the
   game's translated code: never publish it.
3. `build/mclr` runs it. DESIGN.md lists the test options and the checks.

The player download: tools/release/linux.sh OUT_DIR, with Zig 0.17.0, a static SDL3 (sdl3-rel), standalone Python 3.14
(python-standalone), appimagetool and its runtime in third_party/release; tools/release/apptest.sh checks the player's path.
