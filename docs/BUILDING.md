# Building

The program is built for Windows on Linux or WSL, with Zig as the compiler.

1. `python3 -m pip install ziglang`
2. Download `SDL3-devel-3.x-mingw.tar.gz` from [SDL's releases](https://github.com/libsdl-org/SDL/releases) and unpack it. The releases here use SDL 3.4.20.
3. `SDL=/path/to/SDL3-3.x/x86_64-w64-mingw32 ./build.sh`

The result is `build/VerditeAdditional.exe` with `SDL3.dll` next to it. `./package.sh` builds the release zip.

## Source

| File | |
|---|---|
| `src/main_sdl.cpp` | window, sound, controls, disc search, settings |
| `src/kf.cpp` | King's Field Additional: scenes, scripts, menus, drawing, saves |
| `src/player.cpp` | base of the engine, and the original Adventure Player format |
| `src/draw.cpp` | a picture as a list of parts, put together at 480 x 272 in software |
| `src/gpu.cpp` | the same list drawn on the graphics card at any size |
| `src/pictures.cpp` | saves the pictures, loads replacements in the background |
| `src/font.cpp` | the sharp lettering; `src/sjis.inc` is the table from Shift JIS to Unicode |
| `src/data.cpp` | disc image, decryption, pictures, archives |
| `src/sound.cpp` | music and sound effects |
| `src/movie.cpp` | movies |
| `tools/headless.cpp` | runs a game without a window, with random input, for testing |

The key for the game data is not in the source. The program takes it from the player's own disc (`find_keys` in `data.cpp`).

`tools/headless.cpp` builds natively with `src/{kf,player,data,sound,movie,translation,draw,font}.cpp`, `third_party/at3/*.cpp` and `third_party/h264/*.cpp`:
`headless game.iso FRAMES SEED PICTURE_EVERY OUTPUT_FOLDER [SCENE]`
