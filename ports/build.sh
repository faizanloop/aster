#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Source-only build of statically linked tools for the Aster runner ABI.
set -eu
cd "$(dirname "$0")/.."
ROOT=$PWD
P="$ROOT/build/ports"
CC="$P/sys/bin/musl-gcc"
DEST="$P/tree"
export SOURCE_DATE_EPOCH=1797508800
export LC_ALL=C TZ=UTC
export PKG_CONFIG=false
unset CFLAGS CPPFLAGS LDFLAGS LIBRARY_PATH CPATH
J=${PORT_JOBS:-4}
sha256sum -c ports/SHA256SUMS
mkdir -p "$P" "$DEST/bin" "$DEST/lib" "$DEST/usr" "$DEST/usr/lib"
unpack() {
    mkdir -p "$P/$1"
    tar --strip-components=1 -xf "$ROOT/vendor/ports/$2" -C "$P/$1"
    cd "$P/$1"
}
if [ ! -e "$P/sys/.done" ]; then
    unpack musl musl.tar.gz
    ./configure --prefix="$P/sys" --disable-shared --enable-wrapper=gcc
    make -j"$J" install
    touch "$P/sys/.done"
fi
if [ ! -e "$P/z/.done" ]; then
    unpack zlib zlib.tar.gz
    CC="$CC" ./configure --static --prefix="$P/z"
    make -j"$J" install
    touch "$P/z/.done"
fi
if [ ! -e "$P/python/.ready" ] || [ "$ROOT/ports/python.sh" -nt "$P/python/.ready" ] ||
   [ "$ROOT/ports/SHA256SUMS" -nt "$P/python/.ready" ]; then
    "$ROOT/ports/python.sh"
fi
cp "$P/python/python3" "$DEST/bin/python3"
if [ ! -e "$DEST/bin/js" ]; then
    unpack quickjs quickjs.tar.xz
    make -j"$J" CC="$CC" LDFLAGS="-static -no-pie" qjs
    strip -o "$DEST/bin/js" qjs
fi
if [ ! -e "$DEST/bin/tcc" ]; then
    unpack tinycc tinycc.tar.gz
    ./configure --cc="$CC" --prefix=/usr --config-musl --enable-static \
      --extra-ldflags="-static -no-pie" --config-backtrace=no --config-bcheck=no \
      --sysincludepaths="{B}/include:/usr/include" --libpaths=/usr/lib --crtprefix=/usr/lib
    gcc -DC2STR conftest.c -o c2str.exe
    make -j"$J" tcc libtcc1.a x86_64-libtcc1-usegcc=yes
    mkdir -p "$DEST/usr/lib/tcc"
    cp -r include libtcc1.a "$DEST/usr/lib/tcc/"
    cp -r "$P/sys/include" "$DEST/usr/"
    cp "$P/sys/lib/"*.a "$P/sys/lib/"*.o "$DEST/usr/lib/"
    strip -o "$DEST/bin/tcc" tcc
fi
cd "$ROOT"
touch "$P/.ready"
