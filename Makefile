# SPDX-License-Identifier: GPL-2.0-only
CC = gcc
CXX = g++
RUSTC ?= rustc
LD = ld
OBJCOPY = objcopy
PY = python3
BASE = -Iinclude -m64 -std=gnu11 -O2 -Wall -Wextra -Werror -ffreestanding -fno-stack-protector -fno-pie -fno-asynchronous-unwind-tables -fno-unwind-tables -fno-strict-aliasing -mno-red-zone -fcf-protection=none -MMD -MP
KFLAGS = $(BASE) -mgeneral-regs-only -fstack-protector-strong -mstack-protector-guard=global $(KEXTRA)
LFLAGS = -nostdlib -z max-page-size=4096 -z noexecstack
K = build/session.o build/uaccess.o build/channels.o build/builds.o build/window.o build/applications.o build/check-signature.o build/threads.o build/virtio.o build/netlab.o build/runner.o build/runtime.o build/sandbox.o build/pack.o build/digest.o build/entry.o build/arch.o build/main.o build/memory.o build/input.o build/store.o build/journal.o build/services.o build/kernel-common.o build/programs.o
D = build/desktop.o build/apps.o build/workbench.o build/project.o build/syntax.o build/draw.o build/scenery.o build/reader.o build/library.o build/webdoc.o build/font.o build/common.o
PROGRAMS = build/desktop.elf build/shell.elf build/worker.elf build/probe.elf build/calculator.elf build/editor.elf
QEMU ?= qemu-system-x86_64

OVMF_DIR ?= /usr/share/OVMF
.SECONDARY:
.PHONY: all clean run run-uefi test test-edition test-developer test-stress verify benchmark test-secure developer test-storage test-apps test-recovery test-projects test-local test-workbench test-launch verify-tools
all: media/EmptyBuilds.disk media/Aster12.iso media/Blank.disk media/Workspace.disk media/Aster12-UEFI.img
media/EmptyBuilds.disk: | build
	mkdir -p media
	$(PY) tools/builds.py create $@
build:
	mkdir -p build
# Changing trace or hardening options must recompile all kernel C objects,
# even if the previous invocation had no custom flags.
build/kernel.options: FORCE Makefile | build
	@printf '%s\n' "$(CC)" "$(BASE)" "$(KEXTRA)" > $@.new
	@cmp -s $@.new $@ || mv $@.new $@
MONO = vendor/monocypher/src
build/session.o: KFLAGS += -I$(MONO)
build/applications.o: KFLAGS += -I$(MONO)/optional -I$(MONO)
build/monocypher.o: $(MONO)/monocypher.c build/kernel.options | build
	$(CC) $(KFLAGS) -Os -ffunction-sections -fdata-sections -c $< -o $@
build/ed25519.o: $(MONO)/optional/monocypher-ed25519.c build/kernel.options | build
	$(CC) $(KFLAGS) -I$(MONO) -Os -ffunction-sections -fdata-sections -c $< -o $@
build/check-signature.o: build/monocypher.o build/ed25519.o Makefile
	$(LD) -r --gc-sections -u crypto_ed25519_check -u crypto_argon2 -u crypto_argon2_no_extras -u crypto_verify32 -u crypto_wipe $(filter %.o,$^) -o $@
build/%.o: kernel/%.c build/kernel.options | build
	$(CC) $(KFLAGS) -c $< -o $@
build/%.o: kernel/%.S | build
	$(CC) -m64 -c $< -o $@
build/common.o: include/common.c | build
	$(CC) $(BASE) -mgeneral-regs-only -c $< -o $@
build/kernel-common.o: include/common.c build/kernel.options | build
	$(CC) $(KFLAGS) -c $< -o $@
build/%.o: user/%.c | build
	$(CC) $(BASE) -c $< -o $@
build/font.o: user/font.S user/fonts.bin | build
	$(CC) -m64 -c $< -o $@
build/desktop.elf: $(D) user/user.ld
	$(LD) $(LFLAGS) -s -T user/user.ld $(D) -o $@
MP_INPUTS = $(wildcard user/python/* vendor/micropython/lib/libm_dbl/*.[ch] vendor/micropython/py/*.[ch] vendor/micropython/py/*.mk vendor/micropython/py/*.py vendor/micropython/extmod/*.h vendor/micropython/shared/libc/*.c)
build/micropython.elf: $(MP_INPUTS) include/abi.h user/api.h user/user.ld | build
	$(MAKE) -C user/python all
build/hello.o: sdk/hello.c sdk/aster.h | build
	$(CC) $(BASE) -c $< -o $@
build/workshop.o: sdk/workshop.c sdk/aster.h include/surface.h | build
	$(CC) $(BASE) -c $< -o $@
build/squares.o: sdk/squares.cpp sdk/aster.h | build
	$(CXX) $(filter-out -std=gnu11,$(BASE)) -std=c++17 -fno-rtti -fno-exceptions -fno-threadsafe-statics -c $< -o $@
build/fib.o: sdk/fib.rs | build
	$(RUSTC) --edition=2021 --crate-type=lib --emit=obj -C panic=abort -C no-redzone=yes -C relocation-model=static -C opt-level=s $< -o $@
build/hello.elf build/squares.elf build/fib.elf build/workshop.elf: build/%.elf: build/%.o build/native.o build/common.o user/user.ld
	$(LD) $(LFLAGS) -s -T user/user.ld $< build/native.o build/common.o -o $@
build/editor.elf: build/editor.o build/common.o user/user.ld
	$(LD) $(LFLAGS) -s -T user/user.ld build/editor.o build/common.o -o $@
build/calculator.elf: build/calculator.o build/common.o user/user.ld
	$(LD) $(LFLAGS) -s -T user/user.ld build/calculator.o build/common.o -o $@
build/shell.elf: build/shell.o build/common.o user/user.ld
	$(LD) $(LFLAGS) -s -T user/user.ld build/shell.o build/common.o -o $@
build/%.elf: build/%.o user/user.ld
	$(LD) $(LFLAGS) -s -T user/user.ld $< -o $@
build/programs.o: $(PROGRAMS)
build/kernel.elf: $(K) kernel/kernel.ld
	$(LD) $(LFLAGS) -T kernel/kernel.ld $(K) -o $@
build/kernel.bin: build/kernel.elf
	$(OBJCOPY) -O binary $< $@
build/ports/.ready: ports/build.sh ports/python.sh ports/SHA256SUMS $(wildcard vendor/ports/*) | build
	+ports/build.sh
build/ports/tree/usr/lib/python313.zip: build/ports/.ready ports/stdlib.py sdk/window/aster.py
	env -u PYTHONHOME -u PYTHONPATH PYTHONHASHSEED=0 build/ports/python/cpython/python -B -s -S ports/stdlib.py
TOOL_INPUTS = ports/TOOL-SHA256SUMS $(wildcard vendor/toolchain/*)
build/toolchain/gnu/.ready: ports/gnu.sh ports/gcc.mak $(TOOL_INPUTS)
	+ports/gnu.sh
build/toolchain/rust/.ready: ports/rust.sh build/ports/.ready $(TOOL_INPUTS)
	+ports/rust.sh
media/Tools.disk build/toolchain/tools.sha256 &: build/toolchain/gnu/.ready build/toolchain/rust/.ready tools/tool_disk.py tools/pack.py
	$(PY) tools/tool_disk.py --anchor build/toolchain/tools.sha256
# Rebuilt versions of the compilers may vary with the host path or compiler.
# Pin the actual build instead of trusting an unknown drive at boot.
developer: media/Tools.disk build/toolchain/tools.sha256
	$(MAKE) all
# Only the explicit developer build creates a local pin. An arbitrary
# replacement media/Tools.disk cannot enroll itself on an ordinary make.
TOOL_ANCHOR = $(firstword $(wildcard build/toolchain/tools.sha256 ports/trust/tools.sha256))
build/ports/.java: ports/java.sh build/ports/.ready
	ports/java.sh
	touch $@
JAVA_API = build/ports/tree/lib/java/launch/aster
$(JAVA_API)/Launch.class $(JAVA_API)/Canvas.class &: ports/Launch.java sdk/window/Canvas.java build/ports/.java
	mkdir -p build/ports/tree/lib/java/launch
	javac --release 8 -Xlint:-options -proc:none -encoding UTF-8 -d build/ports/tree/lib/java/launch $(filter %.java,$^)
.PHONY: FORCE
FORCE:
build/pack.options: FORCE | build
	@printf '%s\n' "$(OWNER)" "$(TOOLS_VOLUME)" "$(TOOL_ANCHOR)" "$(APPS)" > $@.new
	@cmp -s $@.new $@ || mv $@.new $@
WINDOW_INPUTS = ports/debug.py sdk/window/aster.rs sdk/window/aster.h include/surface.h sdk/window/aster.mjs user/fonts.bin build/ports/tree/usr/lib/python313.zip
build/Apps.pack: $(WINDOW_INPUTS) Makefile build/pack.options ports/trust/preview.pub $(OWNER) $(TOOLS_VOLUME) $(TOOL_ANCHOR) $(if $(APPS),$(wildcard $(APPS)/*)) $(JAVA_API)/Launch.class $(JAVA_API)/Canvas.class build/micropython.elf ports/react/render.js ports/react/live.js tools/pack.py build/hello.elf build/squares.elf build/fib.elf build/workshop.elf
	mkdir -p build/ports/tree/apps
	cp ports/debug.py ports/react/render.js ports/react/live.js sdk/window/aster.mjs build/ports/tree/lib/
	cp user/fonts.bin build/ports/tree/lib/aster-fonts.bin
	cp sdk/window/aster.h include/surface.h build/ports/tree/usr/include/
	cp sdk/window/aster.rs build/ports/tree/usr/lib/
	cp build/micropython.elf build/ports/tree/bin/micropython
	cp build/hello.elf build/squares.elf build/fib.elf build/workshop.elf build/ports/tree/apps/
	$(PY) tools/pack.py build/ports/tree $@ --key ports/trust/preview.pub $(if $(OWNER),--owner "$(OWNER)") $(if $(TOOLS_VOLUME),--tools "$(TOOLS_VOLUME)",$(if $(TOOL_ANCHOR),--anchor $(TOOL_ANCHOR))) $(if $(APPS),--apps "$(APPS)")
media/Aster12.iso media/Blank.disk media/Workspace.disk &: build/kernel.bin build/Apps.pack boot/boot.S tools/disk.py tools/home.py
	$(CC) -m32 -DKERNEL_CHUNKS=$$($(PY) tools/disk.py --chunks) -DPACK_CHUNKS=$$($(PY) tools/disk.py --pack-chunks) -c boot/boot.S -o build/boot.o
	$(LD) -m elf_i386 -Ttext 0x7c00 --oformat binary build/boot.o -o build/boot.bin
	$(PY) tools/disk.py
RUN = $(PY) tools/run.py --qemu "$(QEMU)" --ovmf "$(OVMF_DIR)"
run: all
	$(RUN)
run-uefi: all
	$(RUN) --uefi
test-launch: all
	$(RUN) --check
	$(RUN) --check --uefi
	$(RUN) --check --live --lite
test: all
	$(PY) tests/smoke.py --qemu "$(QEMU)"
test-edition: all
	$(PY) tests/edition.py --qemu "$(QEMU)" --ovmf "$(OVMF_DIR)"
test-developer: all
	$(PY) tests/developer.py --qemu "$(QEMU)" --ovmf "$(OVMF_DIR)"
test-stress: all
	$(PY) tests/developer.py --qemu "$(QEMU)" --ovmf "$(OVMF_DIR)" --stress
test-apps: all
	$(PY) tests/applications.py --qemu "$(QEMU)" --ovmf "$(OVMF_DIR)"
test-storage: all
	$(PY) tests/storage.py --qemu "$(QEMU)" --ovmf "$(OVMF_DIR)"
test-recovery: all
	$(PY) tests/recovery.py --qemu "$(QEMU)" --ovmf "$(OVMF_DIR)"
test-projects test-local test-workbench: all
	@test -f media/Tools.disk || { echo "Run make developer to build Tools.disk first"; exit 1; }
	$(PY) tests/$(patsubst test-%,%,$@).py --qemu "$(QEMU)" --ovmf "$(OVMF_DIR)"
verify: test test-edition test-developer test-apps test-storage test-recovery test-launch
verify-tools: test-projects test-local test-workbench
benchmark: all
	$(PY) tests/edition.py --benchmark --qemu "$(QEMU)" --ovmf "$(OVMF_DIR)"
test-secure: all
	$(PY) tests/secure_boot.py --qemu "$(QEMU)" --ovmf "$(OVMF_DIR)"
clean:
	rm -rf build
	rm -f media/Aster12.iso media/Blank.disk media/Workspace.disk media/Aster12-UEFI.img media/EmptyBuilds.disk
-include $(wildcard build/*.d)

# The UEFI live image contains the same kernel bytes as the BIOS image.
EFIFLAGS = -fno-ident -O2 -m64 -fpie -ffreestanding -mno-red-zone -fshort-wchar -Iinclude -fno-asynchronous-unwind-tables -fno-stack-protector -maccumulate-outgoing-args -mgeneral-regs-only -Wall -Wextra -Werror
build/uefi.o: boot/uefi.c include/boot.h | build
	$(CC) $(EFIFLAGS) -c $< -o $@
build/payload.o: boot/payload.S build/kernel.bin build/Apps.pack | build
	$(CC) -m64 -c $< -o $@
build/BOOTX64.EFI: build/uefi.o build/payload.o
	$(LD) -mi386pep -s --subsystem 10 -e efi_main --no-insert-timestamp --image-base 0x400000 --enable-reloc-section $^ -o $@
media/Aster12-UEFI.img: build/BOOTX64.EFI tools/uefi_image.py
	$(PY) tools/uefi_image.py
