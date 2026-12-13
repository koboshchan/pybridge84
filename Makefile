ARM_CC      = arm-none-eabi-gcc
ARM_OBJCOPY = arm-none-eabi-objcopy
ARM_SIZE    = arm-none-eabi-size
HOST_CC     = clang

SAMD_DEVICE = samd21/vendor/cmsis-atmel/CMSIS-Atmel/CMSIS/Device/ATMEL/samd21/include
SAMD_CORE   = samd21/vendor/cmsis/CMSIS/Core/Include

ARM_FLAGS = -mcpu=cortex-m0plus -mthumb -Os -g3 -std=gnu11 -ffreestanding -fno-builtin \
            -fno-common -ffunction-sections -fdata-sections -Wall -Wextra -Werror \
            -Wno-override-init -D__SAMD21E18A__ \
            -Iinclude -Isamd21/include -I$(SAMD_DEVICE) -I$(SAMD_CORE)
ARM_LDFLAGS = -nostdlib -Wl,--gc-sections -Tsamd21/ld/app.ld

SAMD_RUNTIME = samd21/src/startup.c samd21/src/clock.c samd21/src/spi_slave.c samd21/src/runtime.c
HOST_FLAGS   = -std=c11 -Wall -Wextra -Werror -fsanitize=address,undefined -g -Iinclude -Isamd21/include -Iez80

.SECONDARY:
.PHONY: all firmware test clean

all: firmware test

build:
	mkdir -p build

build/basic_comm.elf: $(SAMD_RUNTIME) samd21/examples/basic_comm/basic_comm.c samd21/examples/basic_comm/basic_comm.h include/pybridge_proto.h samd21/include/pybridge_samd.h samd21/ld/app.ld | build
	$(ARM_CC) $(ARM_FLAGS) $(ARM_LDFLAGS) -Wl,-Map=build/basic_comm.map $(SAMD_RUNTIME) samd21/examples/basic_comm/basic_comm.c -lgcc -o $@

build/basic_comm.bin: build/basic_comm.elf
	$(ARM_OBJCOPY) -O binary $< $@

build/basic_comm.uf2: build/basic_comm.bin tools/make_uf2.py
	python3 tools/make_uf2.py pack $< $@

firmware: build/basic_comm.uf2
	python3 tools/make_uf2.py verify --out build/verified.json build/basic_comm
	$(ARM_SIZE) build/basic_comm.elf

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
	rm -rf build
