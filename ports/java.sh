#!/bin/sh
# SPDX-License-Identifier: GPL-2.0-only
set -eu
cd "$(dirname "$0")/.."
root=$PWD
build="$root/build/ports"
J="$build/java"
out="$build/tree"
export LC_ALL=C.UTF-8 SOURCE_DATE_EPOCH=1797508800
mkdir -p "$J" "$J/rt" "$J/compiler" "$J/janino" "$out/lib/java"
tar -xf vendor/ports/minijvm.tar.gz -C "$J"
tar -xf vendor/ports/janino-continue.tar.gz -C "$J/janino" --strip-components=1
cd "$J"
if [ ! -e "$out/lib/java/rt.jar" ]; then
    find minijvm/java/src/main/java -name '*.java' | sort > rt.args
    javac --release 8 -Xlint:-options -proc:none -encoding UTF-8 -d rt @rt.args
    cp -R minijvm/java/src/main/resource/. rt/
    cp minijvm/java/LICENSE minijvm/java/CLASSPATH_EXCEPTION minijvm/java/MIT_LICENSE rt/META-INF/
    jar --create --date=2026-12-09T00:00:00Z --file "$out/lib/java/rt.jar" -C rt .
fi
if [ ! -e "$out/lib/java/compiler.jar" ]; then
    find janino/commons-compiler/src/main/java janino/janino/src/main/java -name '*.java' | sort > compiler.args
    javac --release 8 -Xlint:-options -proc:none -encoding UTF-8 -d compiler @compiler.args
    cp -R janino/janino/src/main/resources/. compiler/
    cp janino/LICENSE compiler/META-INF/
    jar --create --date=2026-12-09T00:00:00Z --file "$out/lib/java/compiler.jar" -C compiler .
fi
cd minijvm/c
# Interpreter only. Aster rejects writable executable mappings.
sed -i 's/^#define JIT_ENABLE 01$/#define JIT_ENABLE 0/' jvm/jit.h
sed -i 's/^#define __JVM_PRI_ALLOC__ 1$/#define __JVM_PRI_ALLOC__ 0/' utils/d_type.h
sed -i 's/^    set_working_dir_to_startup_dir(startup_dir);/    \/\/ Aster keeps the private work directory. /' main.c
# Hide native startup and garbage-collector tracing only. Standard I/O,
# exceptions, compiler errors and user logging remain attached to the job.
sed -i 's/jvm_printf("\[INFO\] object layout/if (0) jvm_printf("[INFO] object layout/' jvm/jvm.c
sed -i 's/jvm_printf("\[INFO\] gc backend/if (0) jvm_printf("[INFO] gc backend/; s/jvm_printf("\[INFO\]immix trim/if (0) jvm_printf("[INFO]immix trim/' jvm/garbage.c
sed -i 's/"os.name", "Linux"/"os.name", "Aster"/' jvm/jvm_util.c
sed -i 's/jvm_printf("App dir:/if (0) jvm_printf("App dir:/' main.c
"$build/sys/bin/musl-gcc" -Os -std=gnu11 -static -no-pie -ffunction-sections -fdata-sections \
  -Wl,--gc-sections -Wl,-z,noexecstack -Wno-incompatible-pointer-types -Wno-implicit-function-declaration \
  -Ijvm -Iutils -Iutils/sljit -Iutils/https -Iutils/https/mbedtls/include \
  jvm/*.c utils/*.c utils/https/*.c utils/https/mbedtls/library/*.c main.c \
  -o "$out/bin/java" -s
