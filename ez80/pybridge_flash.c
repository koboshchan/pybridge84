#include "pybridge_flash.h"
#include "pybridge.h"
#include "pybridge_ll.h"
#include <stdio.h>
#include <string.h>

static uint8_t g_inq[64];
static uint8_t g_status[32];
static uint8_t g_sec[PYB_UF2_BLOCK_SIZE];

static void set_diag(char* diag, size_t cap, const char* msg) {
 if (!diag || !cap) return;
 snprintf(diag, cap, "%s", msg ? msg : "");
}

static void step_cb(void (*on_step)(const char*), const char* msg) {
 if (on_step) on_step(msg);
}

uint32_t pyb_crc32(const uint8_t* data, size_t len) {
 uint32_t c = 0xFFFFFFFFu;
 while (len--) {
  c ^= *data++;
  for (uint8_t i = 0; i < 8; i++) {
   c = (c >> 1) ^ ((0u - (c & 1u)) & 0xEDB88320u);
  }
 }
 return ~c;
}

bool pyb_uf2_validate(const uint8_t* uf2, size_t len, uint32_t expected_crc32) {
 if (!uf2 || !len || (len % PYB_UF2_BLOCK_SIZE) != 0) return false;
 if (expected_crc32 && pyb_crc32(uf2, len) != expected_crc32) return false;

 size_t n = len / PYB_UF2_BLOCK_SIZE;
 for (size_t i = 0; i < n; i++) {
  const uint8_t* b = uf2 + i * PYB_UF2_BLOCK_SIZE;
  uint32_t addr = pyb_le32(b + 12);
  if (pyb_le32(b) != PYB_UF2_MAGIC0 ||
      pyb_le32(b + 4) != PYB_UF2_MAGIC1 ||
      pyb_le32(b + 508) != PYB_UF2_MAGIC_END ||
      pyb_le32(b + 8) != 0 ||
      pyb_le32(b + 16) != PYB_UF2_PAYLOAD_SZ ||
      pyb_le32(b + 20) != (uint32_t)i ||
      pyb_le32(b + 24) != (uint32_t)n ||
      addr != PYB_APP_FLASH_BASE + (uint32_t)i * PYB_UF2_PAYLOAD_SZ ||
      addr + PYB_UF2_PAYLOAD_SZ > PYB_APP_FLASH_END) {
   return false;
  }
 }

 uint32_t sp = pyb_le32(uf2 + 32);
 uint32_t pc = pyb_le32(uf2 + 36);
 if (sp < PYB_RAM_BASE || sp > PYB_RAM_STACK_TOP || !(pc & 1u) ||
     pc < PYB_APP_FLASH_BASE + 1u ||
     pc >= PYB_APP_FLASH_BASE + (uint32_t)n * PYB_UF2_PAYLOAD_SZ) {
  return false;
 }
 return true;
}

bool pyb_fw_present(const pyb_fw_spec_t* spec, char* diag, size_t diag_cap) {
 uint8_t sy = pyb_sync();
 uint8_t q = 0xFF, st = 0xFF;
 char id[9];
 memset(id, 0, sizeof(id));
 memset(g_inq, 0, sizeof(g_inq));
 memset(g_status, 0, sizeof(g_status));

 if (sy == PYB_SYNC_APP) {
  q = pyb_ll_inquiry(0, g_inq);
  for (unsigned i = 0; i < 8; i++) {
   uint8_t c = g_inq[8 + i];
   id[i] = (c >= 32 && c < 127) ? (char)c : '.';
  }
  bool vendor_ok = !spec || !spec->vendor || memcmp(g_inq + 8, spec->vendor, 8) == 0;
  if (!q && vendor_ok) {
   st = pyb_status(g_status);
   bool magic_ok = !spec || !spec->status_magic ||
                   memcmp(g_status, spec->status_magic, 4) == 0;
   bool ver_ok = !spec || !spec->status_ver || g_status[4] == spec->status_ver;
   if (!st && magic_ok && ver_ok) {
    set_diag(diag, diag_cap, "");
    return true;
   }
  }
 }
 if (diag && diag_cap) {
  snprintf(diag, diag_cap, "sy=%02X q=%02X st=%u id=%s", sy, q, st, id);
 }
 return false;
}

static bool wait_fw_ready(const pyb_fw_spec_t* spec, unsigned attempts, unsigned step_ms,
                          char* diag, size_t diag_cap) {
 for (unsigned i = 0; i < attempts; i++) {
  if (pyb_fw_present(spec, diag, diag_cap)) return true;
  pyb_ll_delay_ms(step_ms);
  pyb_configure_spi();
 }
 return false;
}

uint8_t pyb_ensure_firmware(const pyb_fw_spec_t* spec,
                            void (*on_step)(const char* msg),
                            uint8_t* scratch,
                            char* diag,
                            size_t diag_cap) {
 set_diag(diag, diag_cap, "");
 if (!spec || !spec->uf2_data || !spec->uf2_raw_size) {
  set_diag(diag, diag_cap, "bad fw spec");
  return PYB_FLASH_ERR_VERIFY;
 }

 step_cb(on_step, "Checking SAMD21 bridge...");
 pyb_power_on();

 if (wait_fw_ready(spec, 3, 250, diag, diag_cap)) return PYB_FLASH_ALREADY_OK;

 const uint8_t* raw_uf2 = spec->uf2_data;
 if (spec->is_zx0) {
  if (!scratch) {
   set_diag(diag, diag_cap, "missing scratch");
   pyb_power_off();
   return PYB_FLASH_ERR_VERIFY;
  }
  step_cb(on_step, "Bridge missing. Unpacking ZX0...");
  pyb_ll_zx0_decompress(scratch, spec->uf2_data);
  raw_uf2 = scratch;
 }

 if (!pyb_uf2_validate(raw_uf2, spec->uf2_raw_size, spec->uf2_crc32)) {
  set_diag(diag, diag_cap, "uf2 verify fail");
  pyb_power_off();
  return PYB_FLASH_ERR_VERIFY;
 }

 step_cb(on_step, "Entering SAMD21 bootloader...");
 uint8_t sy = pyb_enter_bootloader();
 if (sy != PYB_SYNC_BOOT) {
  if (diag && diag_cap) snprintf(diag, diag_cap, "boot sy=%02X", sy);
  pyb_power_off();
  return PYB_FLASH_ERR_BOOT;
 }
 if (pyb_ll_inquiry(0, g_inq)) {
  set_diag(diag, diag_cap, "boot inq fail");
  pyb_power_off();
  return PYB_FLASH_ERR_BOOT;
 }

 memset(g_sec, 0, sizeof(g_sec));
 if (pyb_ll_msc_read(0, 1, 0, PYB_UF2_BLOCK_SIZE, g_sec) ||
     g_sec[510] != 0x55 || g_sec[511] != 0xAA) {
  if (diag && diag_cap) snprintf(diag, diag_cap, "mbr %02X%02X", g_sec[510], g_sec[511]);
  pyb_power_off();
  return PYB_FLASH_ERR_MBR;
 }

 step_cb(on_step, "Installing SAMD21 bridge...");
 size_t blocks = spec->uf2_raw_size / PYB_UF2_BLOCK_SIZE;
 for (size_t i = 0; i < blocks; i++) {
  memcpy(g_sec, raw_uf2 + i * PYB_UF2_BLOCK_SIZE, PYB_UF2_BLOCK_SIZE);
  if (pyb_ll_msc_write(0, 1, 0x1000u + (uint32_t)i, PYB_UF2_BLOCK_SIZE, g_sec)) {
   if (diag && diag_cap) {
    snprintf(diag, diag_cap, "write blk %u/%u", (unsigned)i, (unsigned)blocks);
   }
   pyb_power_off();
   return PYB_FLASH_ERR_WRITE;
  }
 }

 /* Wait for UF2 bootloader to finish flashing and boot cleanly.
  * Do NOT power-cycle immediately after UF2 write (triggers double-reset into 0x5A). */
 step_cb(on_step, "Waiting for bridge boot...");
 pyb_ll_delay_ms(1200);
 pyb_configure_spi();
 if (!wait_fw_ready(spec, 6, 350, diag, diag_cap)) {
  pyb_power_off();
  return PYB_FLASH_ERR_POST;
 }
 return PYB_FLASH_INSTALLED_OK;
}
