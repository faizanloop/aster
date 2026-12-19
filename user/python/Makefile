# SPDX-License-Identifier: GPL-2.0-only
# The interpreter is a freestanding user ELF. Never link the host C runtime.
BUILD = ../../build/mp
export MICROPY_GIT_TAG := v1.25.0
export MICROPY_GIT_HASH := release
export SOURCE_DATE_EPOCH := 1744675200
include ../../vendor/micropython/py/mkenv.mk
MICROPY_ROM_TEXT_COMPRESSION = 0
include $(TOP)/py/py.mk
CSUPEROPT = -Os
CFLAGS += -I. -I$(TOP) -I$(BUILD) -I../../include -I.. -std=gnu11 -Os -m64 -fno-pie -ffreestanding -fno-stack-protector -fno-asynchronous-unwind-tables -mno-red-zone -fno-strict-aliasing -fno-unwind-tables -fdata-sections -ffunction-sections -DNDEBUG -Wall -Wno-unused-function -Wno-unused-parameter
SRC_C = port.c shared/libc/string0.c shared/libc/printf.c
SRC_C += $(patsubst $(TOP)/%,%,$(filter-out %/thumb_vfp_sqrt.c,$(wildcard $(TOP)/lib/libm_dbl/*.c)))
SRC_QSTR += port.c
OBJ = $(PY_CORE_O) $(addprefix $(BUILD)/,$(SRC_C:.c=.o))
all: ../../build/micropython.elf
../../build/micropython.elf: $(OBJ) ../user.ld
	$(LD) -nostdlib -z noexecstack -z max-page-size=4096 --gc-sections -s -T ../user.ld $(OBJ) -o $@
include $(TOP)/py/mkrules.mk
$(BUILD)/lib/libm_dbl/%.o: CFLAGS += -include math_private.h -Wno-maybe-uninitialized
