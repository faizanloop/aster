#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
grep 'vendor/ports/quickjs.tar.xz' ports/SHA256SUMS | sha256sum -c -
root=$PWD
p="$root/build/ports"
test -x "$p/sys/bin/musl-gcc"
mkdir -p "$p/quickjs" "$p/tree/bin"
tar --strip-components=1 -xf vendor/ports/quickjs.tar.xz -C "$p/quickjs"
make -j"${PORT_JOBS:-4}" -C "$p/quickjs" CC="$p/sys/bin/musl-gcc" LDFLAGS="-static -no-pie" qjs
strip -o "$p/tree/bin/js" "$p/quickjs/qjs"
