#include "basic_comm.h"

#define MSG_RING_SIZE 1024u

static uint8_t  g_echo[PYB_MAX_TRANSFER];
static uint16_t g_echo_len;

static uint8_t  g_ring[MSG_RING_SIZE];
static uint16_t g_head, g_tail;
static uint32_t g_overflow, g_rx_total, g_tx_total;

void pyb_basic_comm_reset(void) {
 g_echo_len = 0;
 g_head = g_tail = 0;
 g_overflow = g_rx_total = g_tx_total = 0;
}

static uint16_t ring_avail(void) {
 return (uint16_t)((g_head - g_tail) & (MSG_RING_SIZE - 1u));
}

static void ring_push(const uint8_t* p, uint32_t n) {
 for (uint32_t i = 0; i < n; i++) {
  uint16_t next = (uint16_t)((g_head + 1u) & (MSG_RING_SIZE - 1u));
  if (next == g_tail) {
   g_overflow++;
  } else {
   g_ring[g_head] = p[i];
   g_head = next;
  }
 }
 g_rx_total += n;
}

static uint16_t ring_pop(uint8_t* out, uint32_t max_n) {
 uint16_t i = 0;
 while (i < max_n && g_tail != g_head) {
  out[i++] = g_ring[g_tail];
  g_tail = (uint16_t)((g_tail + 1u) & (MSG_RING_SIZE - 1u));
 }
 g_tx_total += i;
 return i;
}

static void basic_fill_status(uint8_t out[32]) {
 uint16_t avail = ring_avail();
 pyb_put16(out + 6, avail);
 pyb_put32(out + 8, g_overflow);
 pyb_put32(out + 12, g_rx_total);
 pyb_put32(out + 16, g_tx_total);
}

static uint8_t basic_on_cmd(uint8_t op, bool dir_in, uint8_t lun,
                            const uint8_t cdb[16], uint8_t* buf, uint32_t len,
                            bool* need_csw_barrier) {
 (void)cdb;
 (void)need_csw_barrier;
 if (lun != 0) return 1;

 if (op == PYB_OP_PING) {
  if (!dir_in) {
   for (uint32_t i = 0; i < len; i++) g_echo[i] = buf[i];
   g_echo_len = (uint16_t)len;
   return 0;
  }
  uint32_t n = len < g_echo_len ? len : g_echo_len;
  for (uint32_t i = 0; i < n; i++) buf[i] = g_echo[i];
  return 0;
 }

 if (op == PYB_OP_MSG_TX && !dir_in) {
  ring_push(buf, len);
  return 0;
 }

 if (op == PYB_OP_MSG_RX && dir_in) {
  if (len < 2) return 1;
  uint16_t got = ring_pop(buf + 2, len - 2);
  pyb_put16(buf, got);
  return 0;
 }

 return 1;
}

static const pyb_samd_app_t g_basic_app = {
 .vendor            = PYB_BASIC_VENDOR,
 .product           = PYB_BASIC_PRODUCT,
 .rev               = PYB_BASIC_REV,
 .status_magic      = PYB_BASIC_MAGIC,
 .status_ver        = PYB_BASIC_VERSION,
 .use_phase_barrier = false,
 .init              = pyb_basic_comm_reset,
 .fill_status       = basic_fill_status,
 .on_cmd            = basic_on_cmd,
};

const pyb_samd_app_t* pyb_basic_comm_app(void) {
 return &g_basic_app;
}

#ifndef PYB_HOST_TEST
void app_main(void) {
 pyb_samd_run(pyb_basic_comm_app());
}
#endif
