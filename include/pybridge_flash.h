#pragma once
/* Generic SAMD21 UF2 validator and bootloader flasher for TI-84 Plus CE Python.
 *
 * Works with any valid SAMD21E18A UF2 image (raw or ZX0-compressed) — completely
 * independent of Uplink84, UART, or ESP-01. */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

enum pyb_flash_result {
 PYB_FLASH_ALREADY_OK   = 0,
 PYB_FLASH_INSTALLED_OK = 1,
 PYB_FLASH_ERR_VERIFY   = 2,
 PYB_FLASH_ERR_BOOT     = 3,
 PYB_FLASH_ERR_MBR      = 4,
 PYB_FLASH_ERR_WRITE    = 5,
 PYB_FLASH_ERR_POST     = 6
};

typedef struct {
 const char*    vendor;        /* 8-byte expected INQUIRY vendor (e.g. "PYBRDG  ") */
 const char*    status_magic;  /* 4-byte expected OP_STATUS[0..3] (e.g. "PYBC")   */
 uint8_t        status_ver;    /* expected OP_STATUS[4] (0 = skip version check)  */
 const uint8_t* uf2_data;      /* raw UF2 bytes, or ZX0 stream if is_zx0 == true  */
 size_t         uf2_raw_size;  /* exact uncompressed UF2 size (multiple of 512)   */
 uint32_t       uf2_crc32;     /* expected CRC32 of raw UF2 (0 = skip CRC check)  */
 bool           is_zx0;        /* true if uf2_data is ZX0-compressed              */
} pyb_fw_spec_t;

/* Standard IEEE 802.3 CRC32 used to verify UF2 payloads. */
uint32_t pyb_crc32(const uint8_t* data, size_t len);

/* Validates UF2 magics, contiguous 256-byte blocks from 0x2000, ARM Cortex-M0+
 * initial SP/reset vector, and optional CRC32 (if expected_crc32 != 0). */
bool pyb_uf2_validate(const uint8_t* uf2, size_t len, uint32_t expected_crc32);

/* Checks if the currently powered SAMD21 matches spec->vendor + status_magic/ver.
 * If diag != NULL (cap >= 48), writes diagnostic info on mismatch. */
bool pyb_fw_present(const pyb_fw_spec_t* spec, char* diag, size_t diag_cap);

/* Powers on SAMD21, verifies if spec is already running, and otherwise enters the
 * UF2 bootloader, flashes spec->uf2_data, and waits for clean boot verification.
 *
 * - on_step: optional progress callback (may be NULL).
 * - scratch: required when spec->is_zx0 == true (must hold spec->uf2_raw_size bytes).
 * - diag: optional error detail buffer (recommended 48 bytes; may be NULL).
 *
 * Leaves the SAMD21 powered & ready on PYB_FLASH_ALREADY_OK / PYB_FLASH_INSTALLED_OK,
 * and powers it off on any error. */
uint8_t pyb_ensure_firmware(const pyb_fw_spec_t* spec,
                            void (*on_step)(const char* msg),
                            uint8_t* scratch,
                            char* diag,
                            size_t diag_cap);

#ifdef __cplusplus
}
#endif
