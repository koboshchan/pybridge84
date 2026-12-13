#pragma once
/* pybridge84 wire protocol shared by eZ80 (TI-84 Plus CE Python) and SAMD21E18A.
 *
 * Transport: SCSI-over-SPI (USB Mass Storage CBW/CSW framing) over the stock TI
 * eZ80 <-> SAMD21 SERCOM0 SPI link.
 *
 * Built-in opcodes (handled by pybridge84 runtime):
 *   0x00  Test Unit Ready
 *   0x12  INQUIRY (36 bytes: vendor[8], product[16], rev[4])
 *   0x32  STATUS (32 bytes: magic[4], proto_ver, reserved, app payload[26])
 *   0x33  FLASH READ (CDB[2..5] = BE32 address in 0x2000..0x3FFFF)
 *
 * Default basic_comm opcodes:
 *   0x20  PING / ECHO (OUT writes echo buffer, IN reads it back)
 *   0x21  MSG_TX (OUT: eZ80 -> SAMD21 message/bytes, up to 512 B)
 *   0x22  MSG_RX (IN:  SAMD21 -> eZ80, LE16 count + data, zero-padded)
 *
 * App-defined opcodes: 0x30..0x3F (excluding 0x32/0x33), e.g. Uplink84 UART TX/RX.
 */
#include <stddef.h>
#include <stdint.h>

#define PYB_MAX_TRANSFER    512u
#define PYB_CBW_SIG         0x43425355u /* "USBC" */
#define PYB_CSW_SIG         0x53425355u /* "USBS" */
#define PYB_BOOT_MAGIC      0xF01669EFu
#define PYB_BOOT_MAGIC_ADDR 0x20007FFCu

#define PYB_APP_FLASH_BASE  0x00002000u
#define PYB_APP_FLASH_END   0x00040000u
#define PYB_RAM_BASE        0x20000000u
#define PYB_RAM_STACK_TOP   0x20007FF8u

/* Standard sync replies */
#define PYB_SYNC_APP        0xC3u
#define PYB_SYNC_BOOT       0x5Au

/* Built-in opcodes */
#define PYB_OP_TUR          0x00u
#define PYB_OP_INQUIRY      0x12u
#define PYB_OP_STATUS       0x32u
#define PYB_OP_FLASH_READ   0x33u

/* Basic CPU <-> Python chip comm opcodes */
#define PYB_OP_PING         0x20u
#define PYB_OP_MSG_TX       0x21u
#define PYB_OP_MSG_RX       0x22u

/* Default basic_comm firmware identity */
#define PYB_BASIC_VENDOR    "PYBRDG  "
#define PYB_BASIC_PRODUCT   "BASIC COMM      "
#define PYB_BASIC_REV       "0001"
#define PYB_BASIC_MAGIC     "PYBC"
#define PYB_BASIC_VERSION   1u

/* UF2 constants */
#define PYB_UF2_MAGIC0      0x0A324655u
#define PYB_UF2_MAGIC1      0x9E5D5157u
#define PYB_UF2_MAGIC_END   0x0AB16F30u
#define PYB_UF2_BLOCK_SIZE  512u
#define PYB_UF2_PAYLOAD_SZ  256u

static inline uint32_t pyb_le32(const uint8_t* p) {
 return (uint32_t)p[0] | ((uint32_t)p[1] << 8) |
        ((uint32_t)p[2] << 16) | ((uint32_t)p[3] << 24);
}

static inline void pyb_put32(uint8_t* p, uint32_t v) {
 p[0] = (uint8_t)v;
 p[1] = (uint8_t)(v >> 8);
 p[2] = (uint8_t)(v >> 16);
 p[3] = (uint8_t)(v >> 24);
}

static inline uint16_t pyb_le16(const uint8_t* p) {
 return (uint16_t)p[0] | ((uint16_t)p[1] << 8);
}

static inline void pyb_put16(uint8_t* p, uint16_t v) {
 p[0] = (uint8_t)v;
 p[1] = (uint8_t)(v >> 8);
}

static inline int pyb_is_boot_request(const uint8_t* p, size_t n) {
 static const uint8_t req[8] = {0xA1, 0xFF, 0x55, 0xAA, 0, 0, 0, 0};
 if (n != 8) return 0;
 for (unsigned i = 0; i < 8; i++) {
  if (p[i] != req[i]) return 0;
 }
 return 1;
}

static inline int pyb_valid_cbw(const uint8_t* p, size_t n) {
 return n == 31 && pyb_le32(p) == PYB_CBW_SIG && pyb_le32(p + 8) <= PYB_MAX_TRANSFER &&
        (p[12] == 0 || p[12] == 0x80) && p[13] < 5 && p[14] >= 1 && p[14] <= 16;
}

static inline void pyb_make_inquiry(uint8_t out[36], const char vendor[8],
                                    const char product[16], const char rev[4]) {
 for (unsigned i = 0; i < 36; i++) out[i] = 0;
 out[1] = 0x80;
 out[2] = 3;
 out[3] = 2;
 out[4] = 31;
 for (unsigned i = 0; i < 8; i++) out[8 + i] = (uint8_t)vendor[i];
 for (unsigned i = 0; i < 16; i++) out[16 + i] = (uint8_t)product[i];
 for (unsigned i = 0; i < 4; i++) out[32 + i] = (uint8_t)rev[i];
}
