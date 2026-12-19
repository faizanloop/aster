#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# First build a temporary cross compiler, then build the actual guest
# compiler and binutils with that cross compiler. No external binary
# toolchain is needed by this build. GCC targets the AMD64 musl ABI.
set -eu
cd "$(dirname "$0")/.."
root=$PWD
src="$root/vendor/toolchain"
b="$root/build/toolchain/gnu"
jobs=${TOOL_JOBS:-3}
export SOURCE_DATE_EPOCH=1797508800 LC_ALL=C TZ=UTC
unset CFLAGS CPPFLAGS CXXFLAGS LDFLAGS CPATH LIBRARY_PATH
sha256sum -c ports/TOOL-SHA256SUMS
mkdir -p "$b/sources"
if [ ! -f "$b/Makefile" ]; then
    tar -xf "$src/cross.tar.gz" --strip-components=1 -C "$b"
fi
cp ports/gcc.mak "$b/config.mak"
cd "$b"
for file in binutils-2.44.tar.gz gcc-14.3.0.tar.xz gmp-6.3.0.tar.xz mpc-1.3.1.tar.gz mpfr-4.2.2.tar.xz musl-1.2.6.tar.gz; do
    ln -sf "$src/$file" "sources/$file"
done
if [ ! -f .bootstrap ];then
    make -j"$jobs"
    make -j"$jobs" install
    touch .bootstrap
fi
export PATH="$b/output/bin:$PATH"
target=x86_64-linux-musl
for pair in cc:gcc c++:g++; do
    test -e "output/bin/$target-${pair%:*}" || ln -s "$target-${pair#*:}" "output/bin/$target-${pair%:*}"
done
# Link new guest programs as static PIE, including C++ exceptions. These
# flags apply to the target support archives, not the bootstrap compiler.
target_flags="-Os -g0 -fPIC"
make -j"$jobs" NATIVE=yes CFLAGS_FOR_TARGET="$target_flags" CXXFLAGS_FOR_TARGET="$target_flags"
make -j"$jobs" NATIVE=yes CFLAGS_FOR_TARGET="$target_flags" CXXFLAGS_FOR_TARGET="$target_flags" install
# Libtool strips -static during program links. Relink binutils explicitly
# so the guest can load them without a dynamic linker.
obj="$b/build/$target/$target/obj_binutils"
for pair in gas:as ld:ld; do
    bin=${pair#*:}
    sub="$obj/${pair%:*}"
    mv "$sub/$bin-new" "$sub/$bin-original"
    make -C "$sub" "$bin-new" LDFLAGS="-all-static -s"
    if readelf -l "$sub/$bin-new" | grep -q INTERP; then
        echo "expected a static $bin" >&2
        exit 1
    fi
    cp "$sub/$bin-new" "$b/output-$target/bin/$bin"
done
touch .ready
