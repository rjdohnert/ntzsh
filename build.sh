#!/bin/sh
# ntzsh Copyright (C) 2026, PC/OpenSystems LLC
# Shell build script for ntzsh (reads canonical sources.txt)

set -e

mkdir -p bin bin/.obj

COMPILER="clang"
if command -v clang >/dev/null 2>&1; then
    COMPILER="clang"
elif [ -f "/c/Program Files/LLVM/bin/clang.exe" ]; then
    COMPILER="/c/Program Files/LLVM/bin/clang.exe"
fi

echo "Building ntzsh with $COMPILER..."

OBJS=""
REBUILT=0
while IFS= read -r src || [ -n "$src" ]; do
    src=$(printf '%s' "$src" | tr -d '\r')
    [ -z "$src" ] && continue
    case "$src" in \#*) continue ;; esac
    obj="bin/.obj/$(printf '%s' "$src" | tr '/\\' '__').o"
    OBJS="$OBJS $obj"
    if [ ! -f "$obj" ] || [ "$src" -nt "$obj" ]; then
        $COMPILER -c -Wall -Wextra -Wno-unused-parameter -O2 -Isrc "$src" -o "$obj"
        REBUILT=$((REBUILT + 1))
    fi
done < sources.txt

if [ "$REBUILT" -gt 0 ] || [ ! -f "bin/zsh.exe" ]; then
    $COMPILER $OBJS -ladvapi32 -luser32 -lpsapi -lrstrtmgr -lws2_32 -lwininet -liphlpapi -ldnsapi -lshell32 -Wl,/STACK:8388608 -o bin/zsh.exe
fi

echo "Build successful ($REBUILT compiled): bin/zsh.exe"
