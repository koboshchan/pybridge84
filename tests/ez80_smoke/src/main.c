#include <fileioc.h>
#include <tice.h>
#include <string.h>
#include "pybridge.h"
#include "pybridge_flash.h"

typedef struct {
 char     magic[4];
 uint8_t  supported;
 uint8_t  uf2_ok;
 uint8_t  uf2_bad_rejected;
 uint8_t  ready1;
 uint32_t crc;
} pyb_smoke_result_t;

int main(void) {
 static uint8_t fake_uf2[512];
 memset(fake_uf2, 0, sizeof(fake_uf2));
 pyb_put32(fake_uf2 + 0, PYB_UF2_MAGIC0);
 pyb_put32(fake_uf2 + 4, PYB_UF2_MAGIC1);
 pyb_put32(fake_uf2 + 8, 0);
 pyb_put32(fake_uf2 + 12, PYB_APP_FLASH_BASE);
 pyb_put32(fake_uf2 + 16, PYB_UF2_PAYLOAD_SZ);
 pyb_put32(fake_uf2 + 20, 0);
 pyb_put32(fake_uf2 + 24, 1);
 pyb_put32(fake_uf2 + 32, PYB_RAM_STACK_TOP);
 pyb_put32(fake_uf2 + 36, PYB_APP_FLASH_BASE + 0x41u);
 pyb_put32(fake_uf2 + 508, PYB_UF2_MAGIC_END);

 uint32_t crc = pyb_crc32(fake_uf2, sizeof(fake_uf2));
 bool sup = pyb_supported();
 bool ok = pyb_uf2_validate(fake_uf2, sizeof(fake_uf2), crc);
 bool bad = pyb_uf2_validate(fake_uf2, sizeof(fake_uf2), crc ^ 1u);
 uint8_t r1 = pyb_last_ready1();

 pyb_smoke_result_t res;
 memcpy(res.magic, "PYOK", 4);
 res.supported = sup ? 1u : 0u;
 res.uf2_ok = ok ? 1u : 0u;
 res.uf2_bad_rejected = (!bad) ? 1u : 0u;
 res.ready1 = r1;
 res.crc = crc;

 ti_var_t h = ti_Open("PYBTEST", "w");
 if (h) {
  ti_Write(&res, sizeof(res), 1, h);
  ti_Close(h);
 }

 os_ClrHome();
 os_PutStrFull(sup && ok && !bad && r1 == 0 ? "PYBRIDGE LIBLOAD PASS" : "PYBRIDGE FAIL");
 while (!os_GetCSC()) {}
 return 0;
}
