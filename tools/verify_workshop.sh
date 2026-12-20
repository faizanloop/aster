#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
profile=${1:-core}
out=${2:-workshop-evidence}
qemu=${QEMU:-qemu-system-x86_64}
ovmf=${OVMF_DIR:-/usr/share/OVMF}
flags=()
py=()
case "$profile" in
    core) py=(--micropython) ;;
    studio) flags=(--dev); py=(--micropython) ;;
    developer) flags=(--cpython --dev) ;;
    *) echo 'Usage: bash tools/verify_workshop.sh [core|studio|developer] [NEW_EVIDENCE_DIR]' >&2; exit 2 ;;
esac
if (($# > 2)); then echo 'Expected at most two arguments' >&2; exit 2; fi
media=${ASTER_MEDIA:-media/workshop-$profile}
mkdir "$out"
for check in test_app_input test_beta_launcher test_execution test_media test_reader_launcher test_web_pages test_web_media test_webdoc test_workshop; do
    python3 "tests/$check.py"
done
for boot in bios uefi; do
    opt=()
    if [[ $boot == uefi ]]; then opt=(--uefi); fi
    python3 tools/run.py --media "$media" --check --lite --qemu "$qemu" --ovmf "$ovmf" "${opt[@]}"
    opt=()
    if [[ $boot == uefi ]]; then opt=(--ovmf "$ovmf"); fi
    python3 tests/reader_lab.py --media "$media" --qemu "$qemu" --output "$out/reader-$boot" --negative "${opt[@]}" "${py[@]}"
    if [[ $profile == core ]]; then
        python3 tests/reader_media_guest.py --media "$media" --qemu "$qemu" --output "$out/media-$boot" "${opt[@]}"
    fi
done
if [[ $profile != core ]]; then
    python3 tests/runtime.py --execution-on "$media" --qemu "$qemu" --evidence "$out/execution"
fi
python3 tests/vm_beta.py --media "$media" --qemu "$qemu" --ovmf "$ovmf" --output "$out/runtime" "${flags[@]}"
python3 tests/web_guest.py --media "$media" --qemu "$qemu" --ovmf "$ovmf" --output "$out/web-desktop"
