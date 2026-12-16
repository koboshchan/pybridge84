ARM_CC      = arm-none-eabi-gcc
ARM_OBJCOPY = arm-none-eabi-objcopy
ARM_SIZE    = arm-none-eabi-size
HOST_CC     = clang
PYTHON3    ?= python3

CEDEV      ?= $(shell cedev-config --prefix 2>/dev/null || echo $(HOME)/CEdev)
EZ_CC       = $(CEDEV)/bin/ez80-clang
EZ_LINK     = $(CEDEV)/bin/ez80-link
EZ_AS       = $(CEDEV)/binutils/bin/z80-none-elf-as
EZ_LD       = $(CEDEV)/binutils/bin/z80-none-elf-ld
CONVBIN     = $(CEDEV)/bin/convbin

SAMD_DEVICE = samd21/vendor/cmsis-atmel/CMSIS-Atmel/CMSIS/Device/ATMEL/samd21/include
SAMD_CORE   = samd21/vendor/cmsis/CMSIS/Core/Include

ARM_FLAGS = -mcpu=cortex-m0plus -mthumb -Os -g3 -std=gnu11 -ffreestanding -fno-builtin \
            -fno-common -ffunction-sections -fdata-sections -Wall -Wextra -Werror \
            -Wno-override-init -D__SAMD21E18A__ \
            -Iinclude -Isamd21/include -I$(SAMD_DEVICE) -I$(SAMD_CORE)
ARM_LDFLAGS = -nostdlib -Wl,--gc-sections -Tsamd21/ld/app.ld

EZ_CFLAGS = -nostdinc -isystem "$(CEDEV)/include" -Iinclude -Iez80 -D__TICE__=1 \
            -Oz -Wall -Wextra -Werror \
            -fno-autolink -fno-addrsig -fno-threadsafe-statics -fno-aligned-allocation \
            -fno-math-errno -ffunction-sections -fdata-sections \
            -mllvm -profile-guided-section-prefix=false -mllvm -z80-gas-style
EZ_ASFLAGS = -march=ez80+full

EZ_EXPORTS_KEEP = $(shell awk '/^[[:space:]]*export[[:space:]]+/ { printf " --undefined=_%s", $$2 }' ez80/libload/pybridge.lib)

SAMD_RUNTIME = samd21/src/startup.c samd21/src/clock.c samd21/src/spi_slave.c samd21/src/runtime.c
HOST_FLAGS   = -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g -Iinclude -Isamd21/include -Iez80

.SECONDARY:
.PHONY: all firmware ez80-lib install-cedev test clean

all: firmware test

build:
	mkdir -p build

build/basic_comm.elf: $(SAMD_RUNTIME) samd21/examples/basic_comm/basic_comm.c samd21/examples/basic_comm/basic_comm.h include/pybridge_proto.h samd21/include/pybridge_samd.h samd21/ld/app.ld | build
	$(ARM_CC) $(ARM_FLAGS) $(ARM_LDFLAGS) -Wl,-Map=build/basic_comm.map $(SAMD_RUNTIME) samd21/examples/basic_comm/basic_comm.c -lgcc -o $@

build/basic_comm.bin: build/basic_comm.elf
	$(ARM_OBJCOPY) -O binary $< $@

build/basic_comm.uf2: build/basic_comm.bin tools/make_uf2.py
	$(PYTHON3) tools/make_uf2.py pack $< $@

firmware: build/basic_comm.uf2
	$(PYTHON3) tools/make_uf2.py verify --out build/verified.json build/basic_comm
	$(ARM_SIZE) build/basic_comm.elf

# Shared CE LibLoad AppVar (PYBRIDGE.8xv + dist/libload/pybridge.lib + ZX0 bootstrap header)
build/ez80_pybridge.o: ez80/pybridge.c include/pybridge.h include/pybridge_proto.h ez80/pybridge_ll.h | build
	$(EZ_CC) -S $(EZ_CFLAGS) $< -o build/ez80_pybridge.s
	$(EZ_AS) $(EZ_ASFLAGS) build/ez80_pybridge.s -o $@

build/ez80_pybridge_flash.o: ez80/pybridge_flash.c include/pybridge_flash.h include/pybridge.h include/pybridge_proto.h ez80/pybridge_ll.h | build
	$(EZ_CC) -S $(EZ_CFLAGS) $< -o build/ez80_pybridge_flash.s
	$(EZ_AS) $(EZ_ASFLAGS) build/ez80_pybridge_flash.s -o $@

build/pybridge_lib.elf: build/ez80_pybridge.o build/ez80_pybridge_flash.o ez80/pybridge_lib.ld ez80/libload/pybridge.lib
	$(EZ_LD) -static --no-warn-rwx-segments --gc-sections --omagic --emit-relocs \
		--defsym __TICE__=1 -Tez80/pybridge_lib.ld -Map=build/pybridge_lib.map \
		$(EZ_EXPORTS_KEEP) \
		build/ez80_pybridge.o build/ez80_pybridge_flash.o \
		--start-group \
		"$(CEDEV)/lib/crt/libcrt_os.a" \
		"$(CEDEV)/lib/ce/libce.a" \
		"$(CEDEV)/lib/libc/libc_os.a" \
		--end-group \
		-o $@

dist/PYBRIDGE.8xv: build/pybridge_lib.elf ez80/libload/pybridge.lib tools/pack_libload.py
	mkdir -p dist/libload
	cp ez80/libload/pybridge.lib dist/libload/pybridge.lib
	$(PYTHON3) tools/pack_libload.py \
		--elf build/pybridge_lib.elf \
		--lib ez80/libload/pybridge.lib \
		--out-8xv dist/PYBRIDGE.8xv \
		--out-bin dist/PYBRIDGE.bin \
		--convbin "$(CONVBIN)"
	"$(CONVBIN)" -j bin -k c -c zx0 -n pybridge_appvar_zx0 -i dist/PYBRIDGE.bin -o dist/pybridge_bootstrap_zx0.h
	$(PYTHON3) -c 'import pathlib; p=pathlib.Path("dist/pybridge_bootstrap_zx0.h"); raw=len(pathlib.Path("dist/PYBRIDGE.bin").read_bytes()); p.write_text(f"#pragma once\n#define PYBRIDGE_APPVAR_VER 1\n#define PYBRIDGE_APPVAR_RAW_SIZE {raw}U\nstatic const " + p.read_text())'

ez80-lib: dist/PYBRIDGE.8xv

install-cedev: ez80-lib
	cp dist/libload/pybridge.lib "$(CEDEV)/lib/libload/pybridge.lib"
	cp include/pybridge.h include/pybridge_flash.h include/pybridge_proto.h "$(CEDEV)/include/"

build/test_proto: tests/test_proto.c include/pybridge_proto.h | build
	$(HOST_CC) $(HOST_FLAGS) tests/test_proto.c -o $@

build/test_flash: tests/test_flash.c ez80/pybridge.c ez80/pybridge_flash.c include/pybridge.h include/pybridge_flash.h include/pybridge_proto.h | build
	$(HOST_CC) $(HOST_FLAGS) -DPYB_HOST_MOCK tests/test_flash.c ez80/pybridge.c ez80/pybridge_flash.c -o $@

build/test_basic_comm: tests/test_basic_comm.c ez80/pybridge.c samd21/src/runtime.c samd21/examples/basic_comm/basic_comm.c | build
	$(HOST_CC) $(HOST_FLAGS) -DPYB_HOST_MOCK -DPYB_HOST_TEST -Isamd21/examples/basic_comm \
		tests/test_basic_comm.c ez80/pybridge.c samd21/src/runtime.c samd21/examples/basic_comm/basic_comm.c -o $@

test: build/test_proto build/test_flash build/test_basic_comm
	./build/test_proto
	./build/test_flash
	./build/test_basic_comm

clean:
	rm -rf build dist tests/ez80_smoke/bin tests/ez80_smoke/obj
