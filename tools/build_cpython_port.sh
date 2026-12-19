#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
set -euo pipefail
cd "$(dirname "$0")/.."
sha256sum -c ports/PYTHON-SHA256SUMS
root=$PWD
p="$root/build/ports"
jobs=${PORT_JOBS:-6}
export LC_ALL=C TZ=UTC SOURCE_DATE_EPOCH=1797508800
mkdir -p "$p"/{musl,zlib,tree/bin,tree/usr/lib,tree/lib,tree/usr/include}
bash tools/build_musl_port.sh
if [[ ! -f "$p/z/.done" ]]; then
  tar --strip-components=1 -xf vendor/ports/zlib.tar.gz -C "$p/zlib"
  (cd "$p/zlib"; CC="$p/sys/bin/musl-gcc" ./configure --static --prefix="$p/z"; make -j"$jobs" install)
  touch "$p/z/.done"
fi
if [[ ! -f "$p/python/.ready" ]]; then
  PORT_JOBS="$jobs" bash ports/python.sh
fi
cp "$p/python/python3" "$p/tree/bin/"
cp ports/debug.py "$p/tree/lib/"
cp user/fonts.bin "$p/tree/lib/aster-fonts.bin"
env -u PYTHONHOME -u PYTHONPATH PYTHONHASHSEED=0 "$p/python/cpython/python" -B -s -S ports/stdlib.py
test -s "$p/tree/usr/lib/python313.zip"
