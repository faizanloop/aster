#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."

case "${1:-core}" in
  core) profile=core ;;
  studio) profile=studio ;;
  developer) profile=developer ;;
  *) echo 'Usage: bash tools/workshop.sh [core|studio|developer]' >&2; exit 2 ;;
esac
if (($# > 1)); then echo 'Expected at most one profile argument' >&2; exit 2; fi
for program in gcc g++ ld objcopy "${RUSTC:-rustc}" python3 make curl; do
  command -v "$program" >/dev/null || { echo "Missing build tool: $program" >&2; exit 1; }
done
if [[ $profile != core ]]; then
  for program in node npm; do
    command -v "$program" >/dev/null || { echo "Missing build tool: $program" >&2; exit 1; }
  done
fi
python3 -c 'import PIL' || { echo 'Install Pillow for the font atlas' >&2; exit 1; }
python3 tools/make_preview_atlas.py
if [[ $profile == core ]]; then
  python3 tools/fetch_vm_beta_sources.py
  bash tools/build_vm_beta.sh --out media/workshop-core
else
  python3 tools/fetch_vm_beta_sources.py --ports
  bash tools/build_musl_port.sh
  flags=(--dev)
  if [[ $profile == developer ]]; then
    command -v perl >/dev/null || { echo "Missing build tool: perl" >&2; exit 1; }
    bash tools/build_cpython_port.sh
    flags+=(--cpython)
  fi
  bash tools/build_quickjs_port.sh
  bash tools/build_tinycc_port.sh
  (cd ports/react && npm ci --ignore-scripts --no-audit --no-fund --cache ../../build/npm-cache && sh bundle.sh)
  bash tools/build_vm_beta.sh "${flags[@]}" --out "media/workshop-$profile"
fi
printf 'Built %s profile in media/workshop-%s\n' "$profile" "$profile"
