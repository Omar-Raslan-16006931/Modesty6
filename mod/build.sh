#!/bin/sh
# Builds Modesty6.asi with mingw-w64 (Linux or MSYS2). Usage: sh mod/build.sh [version]
set -e
cd "$(dirname "$0")"
V="${1:-$(cat ../VERSION)}"
mkdir -p ../out
x86_64-w64-mingw32-dlltool -d src/ViceHook.def -l ../out/libvicehook.a -D ViceHook.dll
x86_64-w64-mingw32-g++ -std=c++17 -O2 -shared -static -s -Isdk/inc -DM6_VERSION="\"$V\"" \
    src/modesty6_menu.cpp ../out/libvicehook.a -o ../out/Modesty6.asi
echo "built out/Modesty6.asi ($V)"
