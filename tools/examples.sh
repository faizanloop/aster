#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
set -eu
cd "$(dirname "$0")/.."
out=build/examples
mkdir -p "$out"
for name in words.c radix.rs orbit.cpp;do
    python3 tools/sdk.py "sdk/programs/$name" "$out/${name%.*}.elf"
done
build/ports/sys/bin/musl-gcc -static -no-pie -std=c11 -Os -s -Wl,-z,noexecstack sdk/programs/stats.c -lm -o "$out/stats.elf"
cp sdk/programs/*.json "$out/"
python3 tools/apps.py create --key "$1" --out "$2" "$out"/*.json
