#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Produce BGRX frames for visual review. Run on x86-64 Linux.
set -euo pipefail
cd "$(dirname "$0")/.."
python3 tools/make_preview_atlas.py
make -s build/desktop.elf
gcc -Iinclude -O2 -Wall -Wextra -Werror -ffreestanding -no-pie \
  -ffunction-sections -fdata-sections -Wl,--gc-sections tools/desktop_preview.c \
  build/{apps,workbench,project,syntax,draw,scenery,reader,library,webdoc,font,common}.o -o build/preview
for n in 0 1 2 3; do
    build/preview "$n" > "build/scene-$n.bgrx"
    convert -size 1280x720 -depth 8 "bgra:build/scene-$n.bgrx" -alpha off -strip "PNG24:build/scene-$n.png"
done
