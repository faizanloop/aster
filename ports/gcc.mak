# SPDX-License-Identifier: GPL-2.0-only
TARGET = x86_64-linux-musl
LINUX_VER =
GCC_VER = 14.3.0
DL_CMD = false
COMMON_CONFIG += CFLAGS="-g0 -Os" CXXFLAGS="-g0 -Os"
COMMON_CONFIG += --disable-nls --disable-gprofng --disable-shared --enable-static
GCC_CONFIG += --disable-lto --disable-libitm --disable-libquadmath --disable-libgomp --disable-libssp
GCC_CONFIG += --disable-decimal-float --disable-fixed-point --disable-plugin --disable-linker-plugin
ifneq ($(NATIVE),)
COMMON_CONFIG += CC="x86_64-linux-musl-gcc -static" CXX="x86_64-linux-musl-g++ -static"
COMMON_CONFIG += LDFLAGS="-s -static"
endif
