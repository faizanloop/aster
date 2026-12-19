#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-2.0-only
# The beta's reviewed build uses a declared substitute upstream revision.
set -euo pipefail
cd "$(dirname "$0")/.."
tcc=vendor/ports/tcc-3d75aa81765c1231b00a54249e3febb3619f0fb0.tar.gz
printf '06acd940a72fae3a1e36becdda72b150e0796fe8c1f80396f0807168376ff5e2  %s\n' "$tcc" | sha256sum -c -
p="$PWD/build/ports"
test -x "$p/sys/bin/musl-gcc"
mkdir -p "$p/tcc" "$p/tree/bin" "$p/tree/usr/lib/tcc" "$p/tree/usr/include"
tar --strip-components=1 -xf "$tcc" -C "$p/tcc"
cd "$p/tcc"
./configure --cc="$p/sys/bin/musl-gcc" --prefix=/usr --config-musl --enable-static \
    --extra-ldflags="-static -no-pie" --config-backtrace=no --config-bcheck=no \
    --sysincludepaths="{B}/include:/usr/include" --libpaths=/usr/lib --crtprefix=/usr/lib
gcc -DC2STR conftest.c -o c2str.exe
make -j"${PORT_JOBS:-4}" tcc libtcc1.a x86_64-libtcc1-usegcc=yes
cp -r include libtcc1.a "$p/tree/usr/lib/tcc/"
cp -r "$p/sys/include/." "$p/tree/usr/include/"
cp "$p/sys/lib/"*.a "$p/sys/lib/"*.o "$p/tree/usr/lib/"
strip -o "$p/tree/bin/tcc" tcc
