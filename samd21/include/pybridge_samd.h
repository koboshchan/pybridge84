#pragma once
/* SAMD21E18A runtime API for building TI-84 Plus CE Python coprocessor firmware
 * on top of pybridge84's SERCOM0 SCSI-over-SPI slave transport. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "pybridge_proto.h"

typedef struct {
 const char vendor[9];          /* 8-byte space-padded INQUIRY vendor (+ NUL) */
 const char product[17];        /* 16-byte space-padded INQUIRY product (+ NUL) */
 const char rev[5];             /* 4-byte INQUIRY revision (+ NUL) */
 const char status_magic[5];    /* 4-byte OP_STATUS[0..3] identifier (+ NUL) */
 uint8_t    status_ver;         /* OP_STATUS[4] protocol version */
 bool       use_phase_barrier;  /* true if app uses IRQs or blocking ops (V3 barrier) */

 /* Optional: called right after clocks + SPI are initialized, before main loop. */
 void (*init)(void);

 /* Optional: populate app-specific telemetry into status[6..31] (bytes 0..5 pre-filled). */
 void (*fill_status)(uint8_t status[32]);

 /* Optional: handle app-specific CBW opcodes (e.g. 0x20..0x2F, 0x30..0x31).
  *  - dir_in == true:  fill buf[0..len-1], return 0 for success (non-zero fails CSW).
  *  - dir_in == false: consume buf[0..len-1], return 0 for success.
  *  - Set *need_csw_barrier = true if an OUT handler performed blocking work (e.g. UART TX)
  *    that can outlast several master poll pairs before the CSW phase. */
 uint8_t (*on_cmd)(uint8_t op, bool dir_in, uint8_t lun,
                   const uint8_t cdb[16], uint8_t* buf, uint32_t len,
                   bool* need_csw_barrier);
} pyb_samd_app_t;

/* Low-level pin/clock helpers exposed for apps configuring extra SERCOM peripherals. */
void pyb_samd_clock_init(void);
void pyb_samd_mux_pin(uint32_t pinmux);
void pyb_samd_sercom_clock(unsigned gclk_id);

/* Initialize clocks + SERCOM0 SPI slave + app->init(), then run the SPI command loop. */
__attribute__((noreturn)) void pyb_samd_run(const pyb_samd_app_t* app);

/* Host-testable CBW dispatcher (used by runtime.c and host unit tests). */
uint8_t pyb_samd_dispatch_cbw(const pyb_samd_app_t* app,
                              const uint8_t cbw[31],
                              uint8_t* data_buf,
                              uint32_t* out_len,
                              uint32_t* out_residue,
                              bool* out_csw_barrier);
