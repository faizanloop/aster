#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# Run from a fresh checkout, once per profile. No upload or publication.
set -euo pipefail
cd "$(dirname "$0")/.."
profile=${1:-}
case "$profile" in
    core|studio|developer) ;;
    *) echo "Expected core, studio or developer" >&2; exit 2 ;;
esac
out="ci-$profile"
mkdir "$out"
export OVMF_DIR=${OVMF_DIR:-/usr/share/OVMF}
media="media/workshop-$profile"
python3 -m unittest discover -s tests -p 'test_*.py'
bash tools/workshop.sh "$profile"
bash tools/verify_workshop.sh "$profile" "$out/workshop"
python3 tests/session_guest.py --media "$media" --ovmf "$OVMF_DIR" --output "$out/session"
python3 tests/files_guest.py --media "$media" --output "$out/files-bios"
python3 tests/files_guest.py --media "$media" --ovmf "$OVMF_DIR" --output "$out/files-uefi"
{
    git rev-parse HEAD
    echo "$profile / BIOS + UEFI"
    qemu-system-x86_64 --version
    gcc --version
    python3 --version
    sha256sum "$media/Aster12.iso" "$media/Aster12-UEFI.img"
} > "$out/verified.txt"
cat "$out/verified.txt"
