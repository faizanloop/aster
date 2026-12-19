#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Skills: native Aster kernel, MicroPython, and host-compiled SDK examples.
set -euo pipefail
cd "$(dirname "$0")/.."
if [[ ! -f user/fonts.bin || ! -f vendor/monocypher/src/monocypher.c || ! -f vendor/micropython/py/py.mk ]]; then
    printf '%s\n' 'Provide the documented vendors and generate user/fonts.bin first.' >&2
    exit 1
fi
make -j"${JOBS:-4}" build/kernel.bin build/micropython.elf build/hello.elf build/squares.elf build/fib.elf
lab=$(mktemp -d)
trap 'rm -rf -- "$lab"' EXIT
mkdir -p "$lab/tree/bin" "$lab/tree/apps"
cp build/kernel.bin "$lab/"
cp build/micropython.elf "$lab/tree/bin/micropython"
cp build/hello.elf build/squares.elf build/fib.elf "$lab/tree/apps/"
python3 tools/pack.py "$lab/tree" "$lab/Apps.pack"
k=$(python3 tools/disk.py --build-dir "$lab" --out "$lab" --chunks)
p=$(python3 tools/disk.py --build-dir "$lab" --out "$lab" --pack-chunks)
"${CC:-gcc}" -m32 "-DKERNEL_CHUNKS=$k" "-DPACK_CHUNKS=$p" -c boot/boot.S -o "$lab/boot.o"
"${LD:-ld}" -m elf_i386 -Ttext 0x7c00 --oformat binary "$lab/boot.o" -o "$lab/boot.bin"
python3 tools/disk.py --build-dir "$lab" --out "$lab"
mkdir -p media
cp "$lab/Aster12.iso" media/Aster12-Calm-Python-Edition.iso
