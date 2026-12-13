#include "pybridge.h"
#include "pybridge_ll.h"
#include <string.h>

static uint8_t  g_cbw[31];
static uint8_t  g_csw[13];
static uint8_t  g_msg_buf[PYB_MAX_TRANSFER];
static uint32_t g_tag = 100;
static uint8_t  g_ready1, g_ready2;

bool pyb_supported(void) {
 return pyb_ll_supported();
}

void pyb_configure_spi(void) {
 pyb_ll_configure_spi();
}

void pyb_power_on(void) {
 pyb_ll_power_on();
 pyb_ll_delay_ms(1500);
 pyb_ll_configure_spi();
}

void pyb_power_off(void) {
 pyb_ll_power_off();
}

uint8_t pyb_sync(void) {
 return pyb_ll_sync();
}

uint8_t pyb_inquiry(uint8_t out[36]) {
 memset(out, 0, 36);
 return pyb_ll_inquiry(0, out);
}

uint8_t pyb_last_ready1(void) { return g_ready1; }
uint8_t pyb_last_ready2(void) { return g_ready2; }

uint8_t pyb_xfer_cdb(uint8_t op, bool dir_in, const uint8_t cdb_args[9],
                     void* buf, size_t len) {
 if (len > PYB_MAX_TRANSFER || (len && !buf)) return PYB_ERR_ARG;
 if (pyb_ll_sync() != PYB_SYNC_APP) return PYB_ERR_NOT_READY;

 memset(g_cbw, 0, sizeof(g_cbw));
 memcpy(g_cbw, "USBC", 4);
 pyb_put32(g_cbw + 4, ++g_tag);
 pyb_put32(g_cbw + 8, (uint32_t)len);
 g_cbw[12] = dir_in ? 0x80u : 0x00u;
 g_cbw[13] = 0;  /* LUN 0 */
 g_cbw[14] = 10; /* CDB length */
 g_cbw[15] = op;
 if (cdb_args) memcpy(g_cbw + 16, cdb_args, 9);

 if (pyb_ll_spi_frame(g_cbw, NULL, sizeof(g_cbw)) != 1) return PYB_ERR_CBW;
 g_ready1 = pyb_ll_poll_ready();

 if (len) {
  if (pyb_ll_spi_frame(dir_in ? NULL : buf, dir_in ? buf : NULL, len) != 1) {
   return PYB_ERR_DATA;
  }
  g_ready2 = pyb_ll_poll_ready();
 } else {
  g_ready2 = g_ready1;
 }

 memset(g_csw, 0, sizeof(g_csw));
 if (pyb_ll_spi_frame(NULL, g_csw, sizeof(g_csw)) != 1) return PYB_ERR_CSW;
 if (memcmp(g_csw, "USBS", 4) != 0) return PYB_ERR_CSW_SIG;
 if (pyb_le32(g_csw + 4) != g_tag) return PYB_ERR_CSW_TAG;
 if (g_csw[12] != 0) return PYB_ERR_CSW_FAIL;
 if (pyb_le32(g_csw + 8) != 0) return PYB_ERR_RESIDUE;
 return PYB_OK;
}

uint8_t pyb_xfer(uint8_t op, bool dir_in, void* buf, size_t len) {
 return pyb_xfer_cdb(op, dir_in, NULL, buf, len);
}

uint8_t pyb_status(uint8_t out[32]) {
 memset(out, 0, 32);
 return pyb_xfer(PYB_OP_STATUS, true, out, 32);
}

uint8_t pyb_read_flash(uint32_t addr, void* out, size_t len) {
 uint8_t args[9];
 memset(args, 0, sizeof(args));
 /* CDB bytes 2..5 = CBW bytes 17..20 (args[1..4]) hold big-endian flash address. */
 args[1] = (uint8_t)(addr >> 24);
 args[2] = (uint8_t)(addr >> 16);
 args[3] = (uint8_t)(addr >> 8);
 args[4] = (uint8_t)addr;
 return pyb_xfer_cdb(PYB_OP_FLASH_READ, true, args, out, len);
}

uint8_t pyb_enter_bootloader(void) {
 static const uint8_t boot_cmd[8] = {0xA1, 0xFF, 0x55, 0xAA, 0, 0, 0, 0};
 uint8_t sy = pyb_ll_sync();
 if (sy == PYB_SYNC_APP) {
  (void)pyb_ll_spi_frame(boot_cmd, NULL, sizeof(boot_cmd));
  (void)pyb_ll_poll_ready();
  pyb_ll_delay_ms(1000);
  pyb_ll_configure_spi();
  sy = pyb_ll_sync();
 }
 return sy;
}

uint8_t pyb_ping(const void* data, void* echo_out, size_t len) {
 if (!len || len > PYB_MAX_TRANSFER || !data || !echo_out) return PYB_ERR_ARG;
 uint8_t err = pyb_xfer(PYB_OP_PING, false, (void*)data, len);
 if (err) return err;
 return pyb_xfer(PYB_OP_PING, true, echo_out, len);
}

uint8_t pyb_send(const void* data, size_t len) {
 if (len > PYB_MAX_TRANSFER || (len && !data)) return PYB_ERR_ARG;
 return pyb_xfer(PYB_OP_MSG_TX, false, (void*)data, len);
}

uint8_t pyb_recv(void* out, size_t cap, uint16_t* got) {
 if (got) *got = 0;
 if (!out || !cap) return PYB_ERR_ARG;
 size_t req = cap + 2;
 if (req > PYB_MAX_TRANSFER) req = PYB_MAX_TRANSFER;
 uint8_t err = pyb_xfer(PYB_OP_MSG_RX, true, g_msg_buf, req);
 if (err) return err;
 uint16_t n = pyb_le16(g_msg_buf);
 if (n > req - 2) n = (uint16_t)(req - 2);
 if (n) memcpy(out, g_msg_buf + 2, n);
 if (got) *got = n;
 return PYB_OK;
}
