#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
# Prepare a guest Rust sysroot. The official compiler ships as a small PIE
# and a driver shared object. Start the musl loader as a separate user ELF.
set -eu
cd "$(dirname "$0")/.."
root=$PWD
src="$root/vendor/toolchain"
out="$root/build/toolchain/rust"
v=1.100.1
t=x86_64-unknown-linux-musl
export SOURCE_DATE_EPOCH=1797508800 LC_ALL=C TZ=UTC
sha256sum -c ports/TOOL-SHA256SUMS
mkdir -p "$out/bin" "$out/lib" "$out/loader"
cd "$out"
tar -xf "$src/rustc-$v-$t.tar.xz" "rustc-$v-$t/rustc/bin/rustc" "rustc-$v-$t/rustc/lib"
tar -xf "$src/rust-std-$v-$t.tar.xz"
cp "rustc-$v-$t/rustc/bin/rustc" bin/
cp "rustc-$v-$t/rustc/lib/"librustc_driver-*.so lib/
strip --strip-unneeded lib/librustc_driver-*.so
cp -R "rust-std-$v-$t/rust-std-$t/lib/rustlib" lib/
# The Rust distribution supplies LLVM libunwind for its musl target.
# Export its existing unwind API under the SONAME imported by rustc.
# The loader locates libunwind's own frames through PT_GNU_EH_FRAME.
# Without the header, rustc aborts while unwinding a normal type error.
ld -shared -soname libgcc_s.so.1 --eh-frame-hdr -z noexecstack -o lib/libgcc_s.so.1 \
    --whole-archive lib/rustlib/$t/lib/self-contained/libunwind.a --no-whole-archive
(
    cd loader
    "$root/build/ports/musl/configure" --prefix=/lib --disable-static --enable-shared
    make -j"${PORT_JOBS:-3}" lib/libc.so
    strip -o ../musl lib/libc.so
)
./musl --library-path ./lib ./bin/rustc --version --verbose
# Bundle the target's standard library and default allocator into one archive
# for the in-guest linker. No user code is part of this empty library.
printf '\n' > empty.rs
./musl --library-path ./lib ./bin/rustc --sysroot . --edition=2021 --crate-type=staticlib \
    -Cpanic=abort -Ccodegen-units=1 -Crelocation-model=static -Cdebuginfo=0 \
    -o libstdlib.a empty.rs
strip --strip-debug libstdlib.a
# Exercise the error path, since successful compilations do not unwind.
printf 'fn main() { let _bad: i32 = "string"; }\n' > negative.rs
rc=0
./musl --library-path ./lib ./bin/rustc --sysroot . --edition=2021 --emit=obj \
    -Cpanic=abort --color=never negative.rs 2>negative.log || rc=$?
[ "$rc" = 1 ] && grep -qF 'error[E0308]' negative.log || {
    cat negative.log >&2
    echo "rustc type error handling failed" >&2
    exit 1
}
touch .ready
