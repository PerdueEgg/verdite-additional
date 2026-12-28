#!/bin/bash
# Builds VerditeAdditional.exe for Windows (64-bit) on Linux or WSL.
# Needs Zig (python3 -m pip install ziglang) and SDL3-devel-3.x-mingw from https://github.com/libsdl-org/SDL/releases
# Usage: SDL=/path/to/SDL3-3.x/x86_64-w64-mingw32 ./build.sh
# ./build.sh echo-night builds EchoNight.exe, which plays Echo Night #1 from the Adventure Player disc.
set -e
: "${SDL:?Set SDL to the x86_64-w64-mingw32 folder of SDL3-devel-mingw}"
cd "$(dirname "$0")"
mkdir -p build
CXX="python3 -m ziglang c++ -target x86_64-windows-gnu"
FLAGS="-std=gnu++17 -D_USE_MATH_DEFINES -O2 -w -Ithird_party -Ithird_party/at3 -Ithird_party/h264 -Ithird_party/stb"
objects=()
for file in third_party/h264/*.cpp third_party/at3/*.cpp; do
    object="build/$(basename "$file" .cpp).o"
    [ "$object" -nt "$file" ] || $CXX $FLAGS -c "$file" -o "$object"
    objects+=("$object")
done
program() { # name, further options
    $CXX $FLAGS -s $2 -I"$SDL/include" -o "build/$1.exe" \
        src/main_sdl.cpp src/kf.cpp src/movie.cpp src/player.cpp src/data.cpp src/sound.cpp src/translation.cpp \
        src/draw.cpp src/font.cpp src/gpu.cpp src/pictures.cpp src/app.rc \
        "${objects[@]}" "$SDL/lib/libSDL3.dll.a" -Wl,--subsystem,windows
    echo "Built build/$1.exe"
}
if [ "$1" = echo-night ]; then
    program EchoNight
else
    program VerditeAdditional -DKFA
fi
cp "$SDL/bin/SDL3.dll" build/
cp -r fonts build/
