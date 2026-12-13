#pragma once
/* Default basic_comm SAMD21 application built on pybridge84:
 *   - PYB_OP_PING (0x20): OUT writes echo buffer, IN reads it back.
 *   - PYB_OP_MSG_TX (0x21): OUT pushes bytes into a 1 KB message ring buffer.
 *   - PYB_OP_MSG_RX (0x22): IN drains LE16 count + bytes from the ring buffer.
 *   - PYB_OP_STATUS (0x32): reports magic "PYBC", queued bytes, overflows, TX/RX totals.
 *
 * No UART, Wi-Fi, or ESP code — pure CPU <-> Python chip basic communication. */
#include "pybridge_samd.h"

const pyb_samd_app_t* pyb_basic_comm_app(void);
void pyb_basic_comm_reset(void);
