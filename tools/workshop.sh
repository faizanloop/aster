#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."

usage() {
  echo 'Usage: bash tools/workshop.sh [core|studio|developer] [--owner OWNER.pub]' >&2
  exit 2
}
profile=core
case "${1-}" in
  core|studio|developer) profile=$1; shift ;;
  --owner|"") ;;
  *) usage ;;
esac
out="media/workshop-$profile"
owner=()
if (($#)); then
  [[ $# == 2 && $1 == --owner && -n $2 ]] || usage
  owner=(--owner "$2")
  out+="-owner"
fi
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
  bash tools/build_vm_beta.sh "${owner[@]}" --out "$out"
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
  bash tools/build_vm_beta.sh "${flags[@]}" "${owner[@]}" --out "$out"
fi
printf 'Built %s profile in %s\n' "$profile" "$out"
