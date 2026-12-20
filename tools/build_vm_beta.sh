#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
want_python=0
want_dev=0
out=media/beta
owner=()
while (($#)); do
  case "$1" in
    --cpython) want_python=1 ;;
    --dev) want_dev=1 ;;
    --owner)
      if [[ $# -lt 2 || ${#owner[@]} != 0 || ! -f $2 || -L $2 ]]; then
        echo "Pass --owner once with a regular Ed25519 public key file" >&2
        exit 2
      fi
      owner=(--owner "$2")
      shift ;;
    --out) [[ $# -ge 2 && -n $2 ]] || { echo "--out needs a directory" >&2; exit 2; }; out=$2; shift ;;
    *) printf 'Usage: %s [--cpython] [--dev] [--owner OWNER.pub] [--out DIR]\n' "$0" >&2; exit 2 ;;
  esac
  shift
done
if [[ -L $out ]]; then echo "Choose a non-symlink media directory" >&2; exit 2; fi
make -j"${JOBS:-5}" build/kernel.bin build/micropython.elf build/hello.elf build/squares.elf build/fib.elf build/workshop.elf build/uefi.o
lab=$(mktemp -d)
trap 'rm -rf -- "$lab"' EXIT
mkdir -p "$lab/tree/bin" "$lab/tree/apps" "$lab/tree/usr/lib" "$lab/tree/lib" "$out"
cp build/kernel.bin "$lab/"
cp build/micropython.elf "$lab/tree/bin/micropython"
cp build/hello.elf build/squares.elf build/fib.elf build/workshop.elf "$lab/tree/apps/"
if [[ $want_python == 1 ]]; then
  cp build/ports/tree/bin/python3 "$lab/tree/bin/"
  cp build/ports/tree/usr/lib/python313.zip "$lab/tree/usr/lib/"
  cp build/ports/tree/lib/{debug.py,aster-fonts.bin} "$lab/tree/lib/"
fi
if [[ $want_dev == 1 ]]; then
  cp build/ports/tree/bin/{js,tcc} "$lab/tree/bin/"
  cp ports/react/{render.js,live.js} "$lab/tree/lib/"
  cp sdk/window/aster.mjs "$lab/tree/lib/"
  cp user/fonts.bin "$lab/tree/lib/aster-fonts.bin"
  mkdir -p "$lab/tree/usr/include"
  cp -r build/ports/tree/usr/include/. "$lab/tree/usr/include/"
  cp sdk/window/aster.h include/surface.h "$lab/tree/usr/include/"
  cp -r build/ports/tree/usr/lib/tcc "$lab/tree/usr/lib/"
  cp build/ports/tree/usr/lib/*.a build/ports/tree/usr/lib/*.o "$lab/tree/usr/lib/"
fi
python3 tools/pack.py "$lab/tree" "$lab/Apps.pack" "${owner[@]}"
k=$(python3 tools/disk.py --build-dir "$lab" --out "$lab" --chunks)
p=$(python3 tools/disk.py --build-dir "$lab" --out "$lab" --pack-chunks)
"${CC:-gcc}" -m32 "-DKERNEL_CHUNKS=$k" "-DPACK_CHUNKS=$p" -c boot/boot.S -o "$lab/boot.o"
"${LD:-ld}" -m elf_i386 -Ttext 0x7c00 --oformat binary "$lab/boot.o" -o "$lab/boot.bin"
python3 tools/disk.py --build-dir "$lab" --out "$lab"
cp "$lab/Apps.pack" build/Apps.pack
# The Apps.pack is built by this script, not the Makefile's full edition.
# Force the payload to embed this invocation's pack even when the native
# kernel did not change (for example when switching from lean to developer).
rm -f build/payload.o build/BOOTX64.EFI
make -o build/Apps.pack build/BOOTX64.EFI
python3 tools/uefi_image.py build/BOOTX64.EFI "$lab/Aster12-UEFI.img"
for f in Aster12.iso Aster12-UEFI.img Workspace.disk Blank.disk; do
  [[ -f "$lab/$f" ]] && cp "$lab/$f" "$out/$f"
done
if [[ ! -f "$out/EmptyBuilds.disk" ]]; then
  python3 tools/builds.py create "$out/EmptyBuilds.disk"
fi
