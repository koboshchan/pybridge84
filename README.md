# pybridge84

C library and bare-metal runtime for communication between the eZ80 CPU and SAMD21E18A Python coprocessor inside the TI-84 Plus CE Python.

Use it to send commands and bytes over the calculator's existing SPI link, build a custom coprocessor application, or embed a compatible UF2 image in a CEdev program. It does not run Python code or provide a Python package.

## What is included

The eZ80 client handles hardware detection, coprocessor power, SPI transfers, status queries, and flash readback. A separate updater validates and installs compatible SAMD21 UF2 images through TI's bootloader, with raw and ZX0-compressed payload support.

The SAMD21 side includes Cortex-M0+ startup, a 48 MHz clock setup, a SERCOM0 SPI slave, and a command dispatcher with application callbacks. The included `basic_comm` application provides ping/echo and a 1 KiB message ring buffer. It has no UART or networking dependency.

> [!IMPORTANT]
> This targets the TI-84 Plus CE **Python** model and relies on fixed TI OS ROM entry points. Call `pyb_supported()` before using the client. Host tests do not establish compatibility with every OS revision or replace physical-device testing.

## Build

You need Make, Python 3.10 or newer, Arm GNU Toolchain (`arm-none-eabi-gcc`, `objcopy`, `readelf`, and `size`), and Clang with AddressSanitizer and UndefinedBehaviorSanitizer support. CMSIS headers are vendored in `samd21/vendor/`.

```sh
git clone https://github.com/koboshchan/pybridge84.git
cd pybridge84
make all
```

`make firmware` builds `build/basic_comm.elf`, `.bin`, and `.uf2`, checks the vector table, memory layout, and UF2 contents, and writes `build/verified.json`. It does not flash a calculator.

`make test` builds and runs the three sanitizer-enabled host test programs. It does not require the Arm toolchain. Override `HOST_CC`, `ARM_CC`, `ARM_OBJCOPY`, or `ARM_SIZE` on the Make command line if needed. The verifier invokes `arm-none-eabi-readelf` by name, so keep it on `PATH`.

## Use from a CEdev program

You can either link dynamically against the shared CE `LibLoad` library AppVar (`PYBRIDGE.8xv`, recommended so multiple apps share one archived copy) or compile `ez80/pybridge.c` (`+ ez80/pybridge_flash.c`) statically into your program.

To build the shared `LibLoad` AppVar and link descriptor (`dist/PYBRIDGE.8xv` and `dist/libload/pybridge.lib`):

```sh
make ez80-lib
```

Link against `pybridge.lib` in your CEdev `Makefile` (keeping the exact same `#include "pybridge.h"` / `#include "pybridge_flash.h"` headers):

```makefile
CFLAGS = -Wall -Wextra -Oz -Ipath/to/pybridge84/include
EXTRA_LIBLOAD_LIBS = $(abspath path/to/pybridge84/ez80/libload/pybridge.lib)
```

Transfer `dist/PYBRIDGE.8xv` (alongside `LibLoad.8xv`) to the calculator, or run `make install-cedev` to copy `pybridge.lib` and the headers into `$(CEDEV)`.

If you prefer static compilation instead, make `include/` visible to the compiler and add `ez80/pybridge.c` (and `ez80/pybridge_flash.c` if you need the firmware updater) to `EXTRA_C_SOURCES`.

This example assumes compatible `basic_comm` firmware is already installed.

```c
#include <string.h>
#include "pybridge.h"

bool bridge_echo_ok(void) {
    static const char message[] = "hello";
    char echo[sizeof(message)];

    if (!pyb_supported()) return false;
    pyb_power_on();

    uint8_t err = pyb_ping(message, echo, sizeof(message));
    pyb_power_off();
    return err == PYB_OK && memcmp(message, echo, sizeof(message)) == 0;
}
```

See [the client API](include/pybridge.h) for `pyb_send()`, `pyb_recv()`, `pyb_status()`, and generic `pyb_xfer_cdb()` transfers. Transfers are limited to 512 bytes. `pyb_recv()` uses two bytes for the returned length, leaving at most 510 bytes of message data per call. The client uses shared static buffers, so serialize access.

## Embed and install firmware

Generate a C header from a compatible UF2 image.

```sh
python3 tools/pack_uf2_c.py \
    --uf2 build/basic_comm.uf2 \
    --out build/basic_comm_uf2.h \
    --raw --symbol basic_comm_uf2
```

Omit `--raw` to compress with CEdev's `convbin`. The default location is `~/CEdev/bin/convbin`; use `--convbin` to choose another executable.

Fill a [`pyb_fw_spec_t`](include/pybridge_flash.h) with the firmware's expected INQUIRY vendor, status identity/version, generated array, raw size, and CRC32, then call `pyb_ensure_firmware()`. For compressed payloads, set `is_zx0` and supply a scratch buffer large enough for the entire uncompressed UF2. The updater skips installation when the expected firmware is already running.

> [!WARNING]
> Installing firmware replaces the SAMD21 application, including the stock Python application if it is currently installed. Have a recovery plan before flashing. The updater accepts this project's contiguous 256-byte UF2 payload format starting at `0x2000`, not arbitrary UF2 files for unrelated boards.

The validator checks headers, block order, flash bounds, the initial stack/reset vectors, and an optional CRC32. CRC32 detects accidental corruption; it does not authenticate firmware.

## Write a SAMD21 application

Implement `app_main()`, create a `pyb_samd_app_t` descriptor, and pass it to `pyb_samd_run()`. The descriptor supplies INQUIRY/status identity and optional initialization, status, and command callbacks.

Link your application with `samd21/src/startup.c`, `clock.c`, `spi_slave.c`, and `runtime.c`, using `samd21/ld/app.ld`. The [basic communication example](samd21/examples/basic_comm/basic_comm.c) and [runtime API](samd21/include/pybridge_samd.h) show the callback contract, including phase barriers for blocking command handlers.

## Protocol

The link uses SCSI-style command and status wrappers (`USBC` and `USBS`) over SPI. [pybridge_proto.h](include/pybridge_proto.h) defines framing, byte-order helpers, memory bounds, and bootloader constants.

| Opcode | Purpose |
| --- | --- |
| `0x00` | Test Unit Ready |
| `0x12` | INQUIRY |
| `0x20` | Basic communication ping/echo |
| `0x21` | Write bytes into the basic communication queue |
| `0x22` | Read queued bytes |
| `0x32` | Status |
| `0x33` | Flash readback |

The basic communication queue loops sent bytes back for receipt. Applications can define their own commands through `on_cmd`; keep built-in opcodes reserved.

## Tests and layout

Host tests cover protocol helpers, mocked firmware installation and failure paths, and the basic communication dispatcher. The ZX0 host mock is not a test of the actual decompressor. Firmware verification checks generated files without accessing hardware.

| Path | Contents |
| --- | --- |
| `include/` | Public eZ80 API, updater API, shared protocol |
| `ez80/` | Client implementation and TI ROM bindings |
| `samd21/src/` | Startup, clocks, SPI transport, command runtime |
| `samd21/examples/basic_comm/` | Example application |
| `tools/` | UF2 packing, verification, C-header generation |
| `tests/` | Host-side C tests |

## Licensing

Vendored dependencies retain their [CMSIS license](samd21/vendor/cmsis/LICENSE.txt) and [CMSIS-Atmel license](samd21/vendor/cmsis-atmel/LICENSE). No separate license has been specified for the project's own code.
