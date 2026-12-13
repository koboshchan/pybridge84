#pragma once
/* eZ80 (TI-84 Plus CE Python) client API for talking to the SAMD21 coprocessor. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#include "pybridge_proto.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Transfer error codes returned by pyb_xfer() and convenience wrappers. */
enum pyb_err {
 PYB_OK            = 0,
 PYB_ERR_CBW       = 1,
 PYB_ERR_DATA      = 2,
 PYB_ERR_CSW       = 3,
 PYB_ERR_ARG       = 4,
 PYB_ERR_NOT_READY = 5,
 PYB_ERR_CSW_SIG   = 6,
 PYB_ERR_CSW_TAG   = 7,
 PYB_ERR_CSW_FAIL  = 8,
 PYB_ERR_RESIDUE   = 9
};

/* Returns true if running on a TI-84 Plus CE Python with compatible SPI ROM hooks. */
bool pyb_supported(void);

/* Configure SPI master controller registers via TI OS ROM routines. */
void pyb_configure_spi(void);

/* Power on SAMD21, wait for boot settle (1500 ms), and configure SPI. */
void pyb_power_on(void);

/* Power down the SAMD21 coprocessor cleanly. */
void pyb_power_off(void);

/* Send 1-byte sync; returns 0xC3 (running app), 0x5A (UF2 bootloader), or other. */
uint8_t pyb_sync(void);

/* Issue standard SCSI INQUIRY on LUN 0 (returns 0 on success). */
uint8_t pyb_inquiry(uint8_t out[36]);

/* Generic CBW -> Data -> CSW SCSI-over-SPI command.
 * cdb_args (optional, 9 bytes -> CDB[1..9]) lets callers pass extra params such as
 * flash read addresses; pass NULL for zero-filled CDB args. */
uint8_t pyb_xfer_cdb(uint8_t op, bool dir_in, const uint8_t cdb_args[9],
                     void* buf, size_t len);

/* Convenience wrapper for commands with zeroed CDB args (e.g. 0x20..0x32). */
uint8_t pyb_xfer(uint8_t op, bool dir_in, void* buf, size_t len);

/* Last ready-handshake bytes observed during pyb_xfer_cdb() (useful for diagnostics). */
uint8_t pyb_last_ready1(void);
uint8_t pyb_last_ready2(void);

/* Built-in standard pybridge84 commands. */
uint8_t pyb_status(uint8_t out[32]);
uint8_t pyb_read_flash(uint32_t addr, void* out, size_t len);

/* Ask running SAMD21 app to reboot into the TI UF2 bootloader (sync == 0x5A). */
uint8_t pyb_enter_bootloader(void);

/* Basic CPU <-> Python chip comm wrappers (for basic_comm SAMD21 firmware). */
uint8_t pyb_ping(const void* data, void* echo_out, size_t len);
uint8_t pyb_send(const void* data, size_t len);
uint8_t pyb_recv(void* out, size_t cap, uint16_t* got);

#ifdef __cplusplus
}
#endif
