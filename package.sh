#!/bin/bash
# Builds the release zip. Same requirements as build.sh.
set -e
cd "$(dirname "$0")"
./build.sh
version=$(sed -n 's/.*VERSION = "\(.*\)".*/\1/p' src/main_sdl.cpp)
name="VerditeAdditional-$version-win"
rm -rf "build/$name" "build/$name.zip"
mkdir -p "build/$name"
cp build/VerditeAdditional.exe build/SDL3.dll LICENSE "build/$name/"
cp -r licenses fonts "build/$name/"
sed 's/$/\r/' packaging/README.txt > "build/$name/README.txt"
(cd build && zip -9qr "$name.zip" "$name")
echo "Built build/$name.zip"
