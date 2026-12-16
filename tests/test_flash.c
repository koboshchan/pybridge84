/* Host test for ez80/pybridge_flash.c: UF2 validation + mocked bootloader flash state machine. */
#include "pybridge.h"
#include "pybridge_flash.h"
#include "pybridge_ll.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

/* Simulated SAMD21 state */
enum { MODE_STOCK = 0, MODE_BOOT = 1, MODE_INSTALLED = 2 };
static int     sim_mode = MODE_STOCK;
static bool    sim_powered = false;
static uint8_t sim_last_cbw[31];
static int     sim_phase = 0; /* 0=expect CBW, 1=expect data, 2=expect CSW */
static uint8_t sim_flashed[4 * 512];
static int     sim_flashed_blocks = 0;
static bool    sim_fail_mbr = false;
static bool    sim_fail_write = false;

bool    pyb_ll_supported(void) { return true; }
void    pyb_ll_configure_spi(void) {}
void    pyb_ll_power_on(void) { sim_powered = true; }
void    pyb_ll_power_off(void) { sim_powered = false; }
void    pyb_ll_delay_ms(unsigned ms) { (void)ms; }
void    pyb_ll_zx0_decompress(void* dst, const void* src) { memcpy(dst, src, 2 * 512); }

uint8_t pyb_ll_sync(void) {
 if (!sim_powered) return 0x00;
 return (sim_mode == MODE_BOOT) ? PYB_SYNC_BOOT : PYB_SYNC_APP;
}

uint8_t pyb_ll_poll_ready(void) { return 0x33; }

uint8_t pyb_ll_inquiry(uint8_t lun, void* out) {
 (void)lun;
 uint8_t* p = (uint8_t*)out;
 if (sim_mode == MODE_INSTALLED) {
  pyb_make_inquiry(p, "PYBRDG  ", "BASIC COMM      ", "0001");
 } else if (sim_mode == MODE_BOOT) {
  pyb_make_inquiry(p, "TI      ", "BOOTLOADER      ", "1.21");
 } else {
  pyb_make_inquiry(p, "TI      ", "PYTHON          ", "5.8 ");
 }
 return 0;
}

uint8_t pyb_ll_spi_frame(const void* tx, void* rx, size_t len) {
 if (tx && len == 8 && pyb_is_boot_request((const uint8_t*)tx, len)) {
  sim_mode = MODE_BOOT;
  return 1;
 }
 if (tx && len == 31 && sim_phase == 0) {
  memcpy(sim_last_cbw, tx, 31);
  sim_phase = pyb_le32(sim_last_cbw + 8) ? 1 : 2;
  return 1;
 }
 if (sim_phase == 1) {
  if (rx) {
   memset(rx, 0, len);
   if (sim_last_cbw[15] == PYB_OP_STATUS && sim_mode == MODE_INSTALLED) {
    memcpy(rx, "PYBC", 4);
    ((uint8_t*)rx)[4] = 1;
   }
  }
  sim_phase = 2;
  return 1;
 }
 if (rx && len == 13 && sim_phase == 2) {
  uint8_t* csw = (uint8_t*)rx;
  memset(csw, 0, 13);
  pyb_put32(csw, PYB_CSW_SIG);
  memcpy(csw + 4, sim_last_cbw + 4, 4);
  csw[12] = (sim_mode == MODE_INSTALLED) ? 0 : 1;
  sim_phase = 0;
  return 1;
 }
 return 0;
}

uint8_t pyb_ll_msc_read(uint8_t lun, size_t count, uint32_t lba, size_t bytes, void* buf) {
 (void)lun; (void)count;
 if (lba != 0 || bytes != 512) return 1;
 memset(buf, 0, 512);
 if (!sim_fail_mbr) {
  ((uint8_t*)buf)[510] = 0x55;
  ((uint8_t*)buf)[511] = 0xAA;
 }
 return 0;
}

uint8_t pyb_ll_msc_write(uint8_t lun, size_t count, uint32_t lba, size_t bytes, void* buf) {
 (void)lun; (void)count;
 if (sim_fail_write || bytes != 512 || lba < 0x1000u) return 1;
 size_t idx = (size_t)(lba - 0x1000u);
 assert(idx < 4);
 memcpy(sim_flashed + idx * 512, buf, 512);
 sim_flashed_blocks++;
 if (sim_flashed_blocks == 2) sim_mode = MODE_INSTALLED;
 return 0;
}

static void make_valid_uf2(uint8_t out[2 * 512]) {
 memset(out, 0, 2 * 512);
 for (uint32_t i = 0; i < 2; i++) {
  uint8_t* b = out + i * 512;
  pyb_put32(b + 0, PYB_UF2_MAGIC0);
  pyb_put32(b + 4, PYB_UF2_MAGIC1);
  pyb_put32(b + 8, 0);
  pyb_put32(b + 12, PYB_APP_FLASH_BASE + i * 256u);
  pyb_put32(b + 16, 256u);
  pyb_put32(b + 20, i);
  pyb_put32(b + 24, 2u);
  memset(b + 32, 0xFF, 256);
  pyb_put32(b + 508, PYB_UF2_MAGIC_END);
 }
 pyb_put32(out + 32, PYB_RAM_STACK_TOP);
 pyb_put32(out + 36, PYB_APP_FLASH_BASE + 0x41u); /* valid Thumb reset vector */
}

int main(void) {
 uint8_t uf2[2 * 512], scratch[2 * 512];
 make_valid_uf2(uf2);
 uint32_t crc = pyb_crc32(uf2, sizeof(uf2));

 /* 1. UF2 validator accepts valid image and rejects corruption */
 assert(pyb_uf2_validate(uf2, sizeof(uf2), crc));
 assert(!pyb_uf2_validate(uf2, sizeof(uf2), crc ^ 1u));
 uf2[36] &= ~1u; /* clear Thumb bit */
 assert(!pyb_uf2_validate(uf2, sizeof(uf2), 0));
 make_valid_uf2(uf2);

 pyb_fw_spec_t spec = {
  .vendor       = "PYBRDG  ",
  .status_magic = "PYBC",
  .status_ver   = 1,
  .uf2_data     = uf2,
  .uf2_raw_size = sizeof(uf2),
  .uf2_crc32    = crc,
  .is_zx0       = true,
 };
 char diag[48] = {0};

 /* 2. Stock Python -> enters bootloader -> flashes -> verifies */
 sim_mode = MODE_STOCK; sim_flashed_blocks = 0; sim_fail_mbr = false; sim_fail_write = false;
 assert(pyb_ensure_firmware(&spec, NULL, scratch, diag, sizeof(diag)) == PYB_FLASH_INSTALLED_OK);
 assert(sim_powered && sim_flashed_blocks == 2);
 assert(memcmp(sim_flashed, uf2, sizeof(uf2)) == 0);

 /* 3. Already installed -> fast-path PYB_FLASH_ALREADY_OK without re-flashing */
 sim_flashed_blocks = 0;
 assert(pyb_ensure_firmware(&spec, NULL, scratch, diag, sizeof(diag)) == PYB_FLASH_ALREADY_OK);
 assert(sim_powered && sim_flashed_blocks == 0);

 /* 4. Bad MBR aborts safely and powers off */
 sim_mode = MODE_STOCK; sim_flashed_blocks = 0; sim_fail_mbr = true;
 assert(pyb_ensure_firmware(&spec, NULL, scratch, diag, sizeof(diag)) == PYB_FLASH_ERR_MBR);
 assert(strcmp(diag, "mbr 0000") == 0);
 assert(!sim_powered && sim_flashed_blocks == 0);

 /* 5. Write error aborts safely and powers off */
 sim_mode = MODE_STOCK; sim_flashed_blocks = 0; sim_fail_mbr = false; sim_fail_write = true;
 assert(pyb_ensure_firmware(&spec, NULL, scratch, diag, sizeof(diag)) == PYB_FLASH_ERR_WRITE);
 assert(strcmp(diag, "write blk 0/2") == 0);
 assert(!sim_powered);

 /* 6. Diagnostic string formatting on stock firmware mismatch */
 sim_mode = MODE_STOCK; sim_powered = true;
 assert(!pyb_fw_present(&spec, diag, sizeof(diag)));
 assert(strcmp(diag, "sy=C3 q=00 st=255 id=TI      ") == 0);

 puts("PASS test_flash");
 return 0;
}
