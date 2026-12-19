#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
grep 'vendor/ports/musl.tar.gz$' ports/PYTHON-SHA256SUMS | sha256sum -c -
p="$PWD/build/ports"
if [[ -f "$p/sys/.done" && -x "$p/sys/bin/musl-gcc" ]]; then exit 0; fi
mkdir -p "$p/musl"
tar --strip-components=1 -xf vendor/ports/musl.tar.gz -C "$p/musl"
(cd "$p/musl"; ./configure --prefix="$p/sys" --disable-shared --enable-wrapper=gcc; make -j"${PORT_JOBS:-6}" install)
touch "$p/sys/.done"
