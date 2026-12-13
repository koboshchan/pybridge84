#include "pybridge_proto.h"
#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
 uint8_t c[40] = {0}, p[36];
 const uint8_t b[8] = {0xA1, 0xFF, 0x55, 0xAA, 0, 0, 0, 0};
 assert(pyb_is_boot_request(b, 8));
 assert(!pyb_is_boot_request(b, 7));
 for (unsigned i = 0; i < 8; i++) {
  memcpy(c, b, 8);
  c[i] ^= 1;
  assert(!pyb_is_boot_request(c, 8));
 }

 memset(c, 0, sizeof(c));
 pyb_put32(c, PYB_CBW_SIG);
 c[12] = 0x80;
 c[14] = 6;
 c[15] = PYB_OP_INQUIRY;
 assert(pyb_valid_cbw(c, 31));
 assert(!pyb_valid_cbw(c, 30));
 pyb_put32(c + 8, PYB_MAX_TRANSFER);
 assert(pyb_valid_cbw(c, 31));
 pyb_put32(c + 8, PYB_MAX_TRANSFER + 1);
 assert(!pyb_valid_cbw(c, 31));
 pyb_put32(c + 8, 36);
 c[12] = 0x81;
 assert(!pyb_valid_cbw(c, 31));
 c[12] = 0x80;
 c[13] = 5;
 assert(!pyb_valid_cbw(c, 31));
 c[13] = 0;
 c[14] = 0;
 assert(!pyb_valid_cbw(c, 31));
 c[14] = 17;
 assert(!pyb_valid_cbw(c, 31));

 pyb_make_inquiry(p, PYB_BASIC_VENDOR, PYB_BASIC_PRODUCT, PYB_BASIC_REV);
 assert(p[4] == 31);
 assert(memcmp(p + 8, "PYBRDG  ", 8) == 0);
 assert(memcmp(p + 16, "BASIC COMM      ", 16) == 0);
 assert(memcmp(p + 32, "0001", 4) == 0);

 puts("PASS test_proto");
 return 0;
}
