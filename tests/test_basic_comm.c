/* End-to-end host loopback test: eZ80 client (pybridge.c) <-> SAMD21 runtime + basic_comm. */
#include "pybridge.h"
#include "pybridge_ll.h"
#include "pybridge_samd.h"
#include "basic_comm.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

static uint8_t  g_cbw[31];
static uint8_t  g_data[PYB_MAX_TRANSFER];
static uint8_t  g_csw[13];
static int      g_phase = 0; /* 0=CBW, 1=DATA, 2=CSW */

bool    pyb_ll_supported(void) { return true; }
void    pyb_ll_configure_spi(void) {}
void    pyb_ll_power_on(void) { pyb_basic_comm_reset(); }
void    pyb_ll_power_off(void) {}
void    pyb_ll_delay_ms(unsigned ms) { (void)ms; }
void    pyb_ll_zx0_decompress(void* d, const void* s) { (void)d; (void)s; }
uint8_t pyb_ll_sync(void) { return PYB_SYNC_APP; }
uint8_t pyb_ll_poll_ready(void) { return (uint8_t)(g_cbw[15] + 1u); }
uint8_t pyb_ll_msc_read(uint8_t l, size_t c, uint32_t a, size_t b, void* p) {
 (void)l; (void)c; (void)a; (void)b; (void)p; return 1;
}
uint8_t pyb_ll_msc_write(uint8_t l, size_t c, uint32_t a, size_t b, void* p) {
 (void)l; (void)c; (void)a; (void)b; (void)p; return 1;
}

uint8_t pyb_ll_inquiry(uint8_t lun, void* out) {
 uint8_t cbw[31] = {0};
 pyb_put32(cbw, PYB_CBW_SIG);
 pyb_put32(cbw + 8, 36);
 cbw[12] = 0x80; cbw[13] = lun; cbw[14] = 6; cbw[15] = PYB_OP_INQUIRY;
 uint32_t olen = 0, res = 0;
 uint8_t fail = pyb_samd_dispatch_cbw(pyb_basic_comm_app(), cbw, g_data, &olen, &res, NULL);
 memcpy(out, g_data, 36);
 return fail;
}

static void finish_csw(uint8_t fail, uint32_t residue) {
 memset(g_csw, 0, sizeof(g_csw));
 pyb_put32(g_csw, PYB_CSW_SIG);
 memcpy(g_csw + 4, g_cbw + 4, 4);
 pyb_put32(g_csw + 8, residue);
 g_csw[12] = fail;
}

uint8_t pyb_ll_spi_frame(const void* tx, void* rx, size_t len) {
 if (g_phase == 0 && tx && len == 31) {
  memcpy(g_cbw, tx, 31);
  assert(pyb_valid_cbw(g_cbw, 31));
  uint32_t xlen = pyb_le32(g_cbw + 8);
  bool dir_in = (g_cbw[12] & 0x80u) != 0;
  if (dir_in || xlen == 0) {
   uint32_t olen = 0, res = 0;
   uint8_t fail = pyb_samd_dispatch_cbw(pyb_basic_comm_app(), g_cbw, g_data, &olen, &res, NULL);
   finish_csw(fail, res);
  }
  g_phase = xlen ? 1 : 2;
  return 1;
 }
 if (g_phase == 1) {
  bool dir_in = (g_cbw[12] & 0x80u) != 0;
  if (dir_in) {
   assert(rx);
   memcpy(rx, g_data, len);
  } else {
   assert(tx);
   memcpy(g_data, tx, len);
   uint32_t res = 0;
   uint8_t fail = pyb_samd_dispatch_cbw(pyb_basic_comm_app(), g_cbw, g_data, NULL, &res, NULL);
   finish_csw(fail, res);
  }
  g_phase = 2;
  return 1;
 }
 if (g_phase == 2 && rx && len == 13) {
  memcpy(rx, g_csw, 13);
  g_phase = 0;
  return 1;
 }
 return 0;
}

int main(void) {
 pyb_power_on();

 /* 1. INQUIRY & STATUS */
 uint8_t inq[36], st[32];
 assert(pyb_inquiry(inq) == 0);
 assert(memcmp(inq + 8, PYB_BASIC_VENDOR, 8) == 0);
 assert(pyb_status(st) == PYB_OK);
 assert(memcmp(st, PYB_BASIC_MAGIC, 4) == 0 && st[4] == PYB_BASIC_VERSION);

 /* 2. Ping / echo */
 const char* hello = "hello samd21!";
 char echo[32] = {0};
 assert(pyb_ping(hello, echo, strlen(hello)) == PYB_OK);
 assert(strcmp(echo, hello) == 0);

 /* 3. Bidirectional message send/recv */
 const char* m1 = "calc->py ";
 const char* m2 = "basic_comm!";
 assert(pyb_send(m1, strlen(m1)) == PYB_OK);
 assert(pyb_send(m2, strlen(m2)) == PYB_OK);

 assert(pyb_status(st) == PYB_OK);
 assert(pyb_le16(st + 6) == strlen(m1) + strlen(m2));
 assert(pyb_le32(st + 12) == strlen(m1) + strlen(m2));

 char got_buf[64] = {0};
 uint16_t got = 0;
 assert(pyb_recv(got_buf, 64, &got) == PYB_OK);
 assert(got == strlen(m1) + strlen(m2));
 assert(strcmp(got_buf, "calc->py basic_comm!") == 0);

 /* Empty recv returns 0 bytes cleanly */
 assert(pyb_recv(got_buf, 64, &got) == PYB_OK && got == 0);

 /* 4. Flash readback bounds checking */
 uint8_t fl[16] = {0};
 assert(pyb_read_flash(PYB_APP_FLASH_BASE, fl, sizeof(fl)) == PYB_OK);
 assert(fl[0] == 0x00 && fl[1] == 0x01 && fl[15] == 0x0F);
 assert(pyb_read_flash(0x1000u, fl, sizeof(fl)) == PYB_ERR_CSW_FAIL);

 /* 5. Zero-length Test Unit Ready */
 assert(pyb_xfer(PYB_OP_TUR, false, NULL, 0) == PYB_OK);

 puts("PASS test_basic_comm");
 return 0;
}
