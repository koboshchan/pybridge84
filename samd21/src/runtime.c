#include "pybridge_samd.h"

#ifndef PYB_HOST_TEST
#include "samd21.h"

void     pyb_samd_spi_init(void);
unsigned pyb_samd_spi_recv(uint8_t* p, unsigned cap);
void     pyb_samd_spi_send(const uint8_t* p, unsigned n);
void     pyb_samd_spi_send_byte(uint8_t value);
void     pyb_samd_spi_prefix(uint8_t status);
void     pyb_samd_spi_phase_prefix(uint8_t status);

__attribute__((noreturn)) static void enter_boot(void) {
 __disable_irq();
 *(volatile uint32_t*)PYB_BOOT_MAGIC_ADDR = PYB_BOOT_MAGIC;
 __DSB();
 SCB->AIRCR = (0x5FAu << SCB_AIRCR_VECTKEY_Pos) | SCB_AIRCR_SYSRESETREQ_Msk;
 __DSB();
 for (;;) {}
}
#endif

static void fill_builtin_status(const pyb_samd_app_t* app, uint8_t out[PYB_MAX_TRANSFER]) {
 for (unsigned i = 0; i < PYB_MAX_TRANSFER; i++) out[i] = 0;
 for (unsigned i = 0; i < 4; i++) out[i] = (uint8_t)app->status_magic[i];
 out[4] = app->status_ver;
 if (app->fill_status) app->fill_status(out);
}

uint8_t pyb_samd_dispatch_cbw(const pyb_samd_app_t* app,
                              const uint8_t cbw[31],
                              uint8_t* data_buf,
                              uint32_t* out_len,
                              uint32_t* out_residue,
                              bool* out_csw_barrier) {
 uint32_t length = pyb_le32(cbw + 8);
 bool dir_in = (cbw[12] & 0x80u) != 0;
 uint8_t lun = cbw[13];
 uint8_t op = cbw[15];
 uint8_t failed = 0;
 uint32_t residue = 0;
 bool need_barrier = false;

 if (dir_in) {
  for (unsigned i = 0; i < PYB_MAX_TRANSFER; i++) data_buf[i] = 0;
  if (op == PYB_OP_INQUIRY && lun < 2) {
   pyb_make_inquiry(data_buf, app->vendor, app->product, app->rev);
   if (length > 36) length = 36;
  } else if (op == PYB_OP_FLASH_READ && lun == 0) {
   uint32_t address = ((uint32_t)cbw[17] << 24) | ((uint32_t)cbw[18] << 16) |
                      ((uint32_t)cbw[19] << 8) | (uint32_t)cbw[20];
   if (address < PYB_APP_FLASH_BASE || address > PYB_APP_FLASH_END ||
       length > PYB_APP_FLASH_END - address) {
    failed = 1;
    residue = length;
   } else {
#ifndef PYB_HOST_TEST
    const volatile uint8_t* flash = (const volatile uint8_t*)address;
    for (uint32_t i = 0; i < length; i++) data_buf[i] = flash[i];
#else
    for (uint32_t i = 0; i < length; i++) data_buf[i] = (uint8_t)((address + i) & 0xFFu);
#endif
   }
  } else if (op == PYB_OP_STATUS && lun == 0) {
   fill_builtin_status(app, data_buf);
  } else if (app->on_cmd) {
   failed = app->on_cmd(op, true, lun, cbw + 15, data_buf, length, &need_barrier);
   if (failed) residue = length;
  } else {
   failed = 1;
   residue = length;
  }
 } else {
  if (op == PYB_OP_TUR && lun <= 1 && length == 0) {
   failed = 0;
  } else if (app->on_cmd) {
   failed = app->on_cmd(op, false, lun, cbw + 15, data_buf, length, &need_barrier);
   if (failed) residue = length;
  } else {
   failed = 1;
   residue = length;
  }
 }

 if (out_len) *out_len = length;
 if (out_residue) *out_residue = residue;
 if (out_csw_barrier) *out_csw_barrier = need_barrier;
 return failed;
}

#ifndef PYB_HOST_TEST
static uint8_t g_cmd[32];
static uint8_t g_buf[PYB_MAX_TRANSFER];

static void send_phase_prefix(const pyb_samd_app_t* app, uint8_t status) {
 if (app->use_phase_barrier) pyb_samd_spi_phase_prefix(status);
 else pyb_samd_spi_prefix(status);
}

static void process_command(const pyb_samd_app_t* app, unsigned n) {
 if (pyb_is_boot_request(g_cmd, n)) {
  pyb_samd_spi_prefix(0xFF);
  enter_boot();
 }
 if (n == 8 && g_cmd[0] == 0xA1 && g_cmd[1] == 0xFE) {
  pyb_samd_spi_prefix(0xFF);
  pyb_samd_spi_send_byte(g_cmd[2] == 0 ? 0 : 0xF3);
  return;
 }
 if (!pyb_valid_cbw(g_cmd, n)) return;

 uint32_t length = pyb_le32(g_cmd + 8);
 bool dir_in = (g_cmd[12] & 0x80u) != 0;
 uint8_t op = g_cmd[15];
 uint8_t status = (uint8_t)(op + 1);
 uint8_t failed = 0;
 uint32_t residue = 0;
 bool need_csw_barrier = false;

 if (dir_in) {
  uint32_t send_len = length;
  failed = pyb_samd_dispatch_cbw(app, g_cmd, g_buf, &send_len, &residue, &need_csw_barrier);
  if (send_len) {
   send_phase_prefix(app, status);
   pyb_samd_spi_send(g_buf, send_len);
  }
 } else {
  unsigned received = 0;
  if (length) {
   send_phase_prefix(app, status);
   received = pyb_samd_spi_recv(g_buf, PYB_MAX_TRANSFER);
  }
  if (received != length) {
   failed = 1;
   residue = length;
  } else {
   failed = pyb_samd_dispatch_cbw(app, g_cmd, g_buf, NULL, &residue, &need_csw_barrier);
  }
 }

 uint8_t csw[13];
 for (unsigned i = 0; i < 13; i++) csw[i] = 0;
 pyb_put32(csw, PYB_CSW_SIG);
 for (unsigned i = 0; i < 4; i++) csw[4 + i] = g_cmd[4 + i];
 pyb_put32(csw + 8, residue);
 csw[12] = failed;

 if (app->use_phase_barrier && need_csw_barrier && !failed) {
  pyb_samd_spi_phase_prefix(status);
 } else {
  pyb_samd_spi_prefix(status);
 }
 pyb_samd_spi_send(csw, sizeof(csw));
}

__attribute__((noreturn)) void pyb_samd_run(const pyb_samd_app_t* app) {
 pyb_samd_clock_init();
 pyb_samd_spi_init();
 if (app->init) app->init();
 for (;;) {
  unsigned n = pyb_samd_spi_recv(g_cmd, sizeof(g_cmd));
  if (n != 1) continue;
  if (g_cmd[0] != 0xA5 && g_cmd[0] != 0x1A && g_cmd[0] != 0x1C) continue;
  pyb_samd_spi_prefix(g_cmd[0] == 0x1A ? 0xA1 : PYB_SYNC_APP);
  n = pyb_samd_spi_recv(g_cmd, sizeof(g_cmd));
  process_command(app, n);
 }
}
#endif
