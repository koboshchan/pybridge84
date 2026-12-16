#include "pybridge_flash.h"
#include "pybridge.h"
#include "pybridge_ll.h"
#include <string.h>

static void diag_put(char* diag, size_t cap, size_t* pos, char c) {
 if (!diag || !cap) return;
 if (*pos + 1 < cap) {
  diag[(*pos)++] = c;
  diag[*pos] = '\0';
 }
}

static void diag_puts(char* diag, size_t cap, size_t* pos, const char* s) {
 if (!diag || !cap || !s) return;
 while (*s) diag_put(diag, cap, pos, *s++);
}

static void diag_hex8(char* diag, size_t cap, size_t* pos, uint8_t v) {
 static const char hex[] = "0123456789ABCDEF";
 diag_put(diag, cap, pos, hex[v >> 4]);
 diag_put(diag, cap, pos, hex[v & 0x0Fu]);
}

static void diag_u16(char* diag, size_t cap, size_t* pos, unsigned v) {
 char tmp[6];
 unsigned n = 0;
 do {
  tmp[n++] = (char)('0' + (v % 10u));
  v /= 10u;
 } while (v && n < sizeof(tmp));
 while (n--) diag_put(diag, cap, pos, tmp[n]);
}

static void set_diag(char* diag, size_t cap, const char* msg) {
 if (!diag || !cap) return;
 diag[0] = '\0';
 size_t pos = 0;
 diag_puts(diag, cap, &pos, msg);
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
 uint8_t inq[64];
 uint8_t status[32];
 uint8_t sy = pyb_sync();
 uint8_t q = 0xFF, st = 0xFF;
 char id[9];
 memset(id, 0, sizeof(id));
 memset(inq, 0, sizeof(inq));
 memset(status, 0, sizeof(status));

 if (sy == PYB_SYNC_APP) {
  q = pyb_ll_inquiry(0, inq);
  for (unsigned i = 0; i < 8; i++) {
   uint8_t c = inq[8 + i];
   id[i] = (c >= 32 && c < 127) ? (char)c : '.';
  }
  bool vendor_ok = !spec || !spec->vendor || memcmp(inq + 8, spec->vendor, 8) == 0;
  if (!q && vendor_ok) {
   st = pyb_status(status);
   bool magic_ok = !spec || !spec->status_magic ||
                   memcmp(status, spec->status_magic, 4) == 0;
   bool ver_ok = !spec || !spec->status_ver || status[4] == spec->status_ver;
   if (!st && magic_ok && ver_ok) {
    set_diag(diag, diag_cap, "");
    return true;
   }
  }
 }
 if (diag && diag_cap) {
  diag[0] = '\0';
  size_t pos = 0;
  diag_puts(diag, diag_cap, &pos, "sy=");
  diag_hex8(diag, diag_cap, &pos, sy);
  diag_puts(diag, diag_cap, &pos, " q=");
  diag_hex8(diag, diag_cap, &pos, q);
  diag_puts(diag, diag_cap, &pos, " st=");
  diag_u16(diag, diag_cap, &pos, st);
  diag_puts(diag, diag_cap, &pos, " id=");
  diag_puts(diag, diag_cap, &pos, id);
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
 uint8_t sec[PYB_UF2_BLOCK_SIZE];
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
  if (diag && diag_cap) {
   diag[0] = '\0';
   size_t pos = 0;
   diag_puts(diag, diag_cap, &pos, "boot sy=");
   diag_hex8(diag, diag_cap, &pos, sy);
  }
  pyb_power_off();
  return PYB_FLASH_ERR_BOOT;
 }
 memset(sec, 0, 64);
 if (pyb_ll_inquiry(0, sec)) {
  set_diag(diag, diag_cap, "boot inq fail");
  pyb_power_off();
  return PYB_FLASH_ERR_BOOT;
 }

 memset(sec, 0, sizeof(sec));
 if (pyb_ll_msc_read(0, 1, 0, PYB_UF2_BLOCK_SIZE, sec) ||
     sec[510] != 0x55 || sec[511] != 0xAA) {
  if (diag && diag_cap) {
   diag[0] = '\0';
   size_t pos = 0;
   diag_puts(diag, diag_cap, &pos, "mbr ");
   diag_hex8(diag, diag_cap, &pos, sec[510]);
   diag_hex8(diag, diag_cap, &pos, sec[511]);
  }
  pyb_power_off();
  return PYB_FLASH_ERR_MBR;
 }

 step_cb(on_step, "Installing SAMD21 bridge...");
 size_t blocks = spec->uf2_raw_size / PYB_UF2_BLOCK_SIZE;
 for (size_t i = 0; i < blocks; i++) {
  memcpy(sec, raw_uf2 + i * PYB_UF2_BLOCK_SIZE, PYB_UF2_BLOCK_SIZE);
  if (pyb_ll_msc_write(0, 1, 0x1000u + (uint32_t)i, PYB_UF2_BLOCK_SIZE, sec)) {
   if (diag && diag_cap) {
    diag[0] = '\0';
    size_t pos = 0;
    diag_puts(diag, diag_cap, &pos, "write blk ");
    diag_u16(diag, diag_cap, &pos, (unsigned)i);
    diag_put(diag, diag_cap, &pos, '/');
    diag_u16(diag, diag_cap, &pos, (unsigned)blocks);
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
