# pybridge84

Minimal CPU ↔ Python-chip (**eZ80 ↔ SAMD21E18A**) communication library and generic UF2 flasher for the **TI-84 Plus CE Python**.

## What it provides

- **Shared wire protocol** (`include/pybridge_proto.h`): SCSI-over-SPI (`USBC`/`USBS` CBW/CSW) framing, boot-entry magic (`0xF01669EF` @ `0x20007FFC`), standard opcodes (`0x00` TUR, `0x12` INQUIRY, `0x32` STATUS, `0x33` flash readback), and default basic-comm opcodes (`0x20` ping/echo, `0x21` msg TX, `0x22` msg RX).
- **eZ80 client** (`include/pybridge.h`, `ez80/pybridge.c`): hardware detection, SAMD21 power control, SPI setup, generic `pyb_xfer()` / `pyb_xfer_cdb()`, flash readback, bootloader entry, and `pyb_ping()` / `pyb_send()` / `pyb_recv()` helpers.
- **eZ80 generic UF2 flasher** (`include/pybridge_flash.h`, `ez80/pybridge_flash.c`): validates any SAMD21 UF2 image (CRC32, block headers, ARM Cortex-M0+ SP/PC vectors), enters the stock TI `0x5A` UF2 bootloader, checks the `0x55AA` MBR, flashes sectors `0x1000+i`, and verifies clean boot — supporting raw or ZX0-compressed payloads.
- **SAMD21 runtime** (`samd21/`): bare-metal Cortex-M0+ startup, 48 MHz DFLL48M clock init, SERCOM0 SPI slave (V3 phase-barrier + PRIMASK active-frame guard), and CBW/CSW command dispatcher (`pyb_samd_run()`) with a clean callback hook for custom apps.
- **Default `basic_comm` firmware** (`samd21/examples/basic_comm/`): standalone CPU ↔ Python chip ping/echo + 1 KB bidirectional message queue (no UART, Wi-Fi, or ESP code).

## Building & Testing

```bash
make all        # builds basic_comm.uf2, verifies ELF/UF2, and runs all host tests (ASan/UBSan)
make test       # runs host unit tests only
```

## Using in a CEdev project (e.g. Uplink84)

Add `pybridge84` as a git submodule (e.g. `libs/pybridge84`), then in your CEdev `makefile`:

```makefile
CFLAGS += -I../../libs/pybridge84/include
EXTRA_C_SOURCES += ../../libs/pybridge84/ez80/pybridge.c \
                   ../../libs/pybridge84/ez80/pybridge_flash.c
```

## Building a custom SAMD21 firmware on top of pybridge84

Include `samd21/include/pybridge_samd.h`, fill a `pyb_samd_app_t` descriptor with your INQUIRY vendor/product strings and `on_cmd` callback, call `pyb_samd_run(&app)` from `app_main()`, and link with `samd21/src/{startup.c,clock.c,spi_slave.c,runtime.c}` and `samd21/ld/app.ld`.
