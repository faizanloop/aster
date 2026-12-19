#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Build static extension libraries with the same ABI as the interpreter.
set -eu
cd "$(dirname "$0")/.."
root=$PWD
base="$root/build/ports"
work="$base/python"
lib="$work/support"
cc="$base/sys/bin/musl-gcc"
jobs=${PORT_JOBS:-4}
flags="-Os -g0 -ffile-prefix-map=$base=/aster -ffunction-sections -fdata-sections"
export SOURCE_DATE_EPOCH=1797508800 LC_ALL=C TZ=UTC PKG_CONFIG=false
unset CFLAGS CPPFLAGS CXXFLAGS LDFLAGS CPATH LIBRARY_PATH
sha256sum -c ports/PYTHON-SHA256SUMS
mkdir -p "$lib/include" "$lib/lib"
extract() {
    mkdir -p "$work/$1"
    tar -xf "$root/vendor/ports/$2" --strip-components=1 -C "$work/$1"
    cd "$work/$1"
}
if [ ! -f "$lib/.bz" ]; then
    extract bzip2 bzip2_1.0.8.orig.tar.gz
    make -j"$jobs" CC="$cc" CFLAGS="$flags -D_FILE_OFFSET_BITS=64" libbz2.a
    cp libbz2.a "$lib/lib/"
    cp bzlib.h "$lib/include/"
    touch "$lib/.bz"
fi
if [ ! -f "$lib/.lzma" ]; then
    extract xz xz-utils_5.8.5.orig.tar.xz
    CC="$cc" CFLAGS="$flags" LDFLAGS="-static -no-pie" ./configure --prefix="$lib" --disable-shared --enable-static \
        --disable-doc --disable-nls --disable-scripts --disable-xz --disable-xzdec --disable-lzmadec \
        --disable-lzmainfo --disable-lzma-links --disable-ifunc --disable-assembly
    make -j"$jobs" -C src/liblzma install
    touch "$lib/.lzma"
fi
if [ ! -f "$lib/.sqlite" ]; then
    cd "$work"
    python3 -m zipfile -e "$root/vendor/ports/sqlite-amalgamation-3550000.zip" .
    cd sqlite-amalgamation-3550000
    # Only built-in functions and extensions. Never load native code by path.
    "$cc" $flags -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_DEFAULT_MEMSTATUS=0 \
        -DSQLITE_ENABLE_FTS5 -DSQLITE_ENABLE_RTREE -DSQLITE_ENABLE_MATH_FUNCTIONS \
        -DSQLITE_TEMP_STORE=2 -DSQLITE_DQS=0 -c sqlite3.c -o sqlite3.o
    ar rcs "$lib/lib/libsqlite3.a" sqlite3.o
    cp sqlite3.h sqlite3ext.h "$lib/include/"
    touch "$lib/.sqlite"
fi
if [ ! -f "$lib/.ssl" ]; then
    extract openssl openssl_3.5.10.orig.tar.gz
    # Aster has no swapping or mlock2. Use the portable mlock fallback.
    sed -i '/include <sys\/syscall.h>/a #undef SYS_mlock2' crypto/mem_sec.c
    CC="$cc" CFLAGS="$flags" ./Configure linux-x86_64 --prefix="$lib" --libdir=lib \
        --openssldir=/usr/ssl no-shared no-dso no-tests no-docs no-apps no-module no-engine \
        no-async no-afalgeng no-devcryptoeng
    make -j"$jobs" build_libs
    # install_dev provides the versioned and generated headers as well.
    make -j"$jobs" install_dev
    touch "$lib/.ssl"
fi
extract cpython Python-3.13.18.tar.xz
printf '%s\n' '#!/bin/sh' 'if [ "$1" = "--print-multiarch" ]; then echo x86_64-linux-musl; exit; fi' "exec \"$cc\" \"\$@\"" > "$work/cc"
chmod +x "$work/cc"
CC="$work/cc" CFLAGS="$flags" LDFLAGS="-static -no-pie -L$base/z/lib -L$lib/lib -Wl,--gc-sections" \
    CPPFLAGS="-I$base/z/include -I$lib/include" ZLIB_CFLAGS="-I$base/z/include" ZLIB_LIBS="-L$base/z/lib -lz" \
    LIBLZMA_CFLAGS="-I$lib/include" LIBLZMA_LIBS="-L$lib/lib -llzma" \
    BZIP2_CFLAGS="-I$lib/include" BZIP2_LIBS="-L$lib/lib -lbz2" \
    LIBSQLITE3_CFLAGS="-I$lib/include" LIBSQLITE3_LIBS="-L$lib/lib -lsqlite3 -lm" \
    MODULE_BUILDTYPE=static ./configure --prefix=/usr --without-ensurepip --with-openssl="$lib" \
        --disable-test-modules --disable-shared --without-static-libpython
make -j"$jobs" MACHDEP=aster -W Python/getplatform.c python
./python -I -B -S -m sysconfig --generate-posix-vars
./python -B -S -c 'import _sqlite3, _bz2, _lzma, _ssl, _hashlib, zlib'
strip -o "$work/python3" python
touch "$work/.ready"
