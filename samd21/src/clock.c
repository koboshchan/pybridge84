#include "samd21.h"
#include "pybridge_samd.h"

static void gclk_wait(void) { while (GCLK->STATUS.bit.SYNCBUSY) {} }
static void dfll_wait(void) { while (!SYSCTRL->PCLKSR.bit.DFLLRDY) {} }

void pyb_samd_clock_init(void) {
 /* Stock boot may jump to app BEFORE its clock setup (0x99c). Never inherit clocks. */
 NVMCTRL->CTRLB.reg = (NVMCTRL->CTRLB.reg & ~NVMCTRL_CTRLB_RWS_Msk) | NVMCTRL_CTRLB_RWS_HALF;
 SYSCTRL->OSC8M.reg = (SYSCTRL->OSC8M.reg & ~SYSCTRL_OSC8M_PRESC_Msk) | SYSCTRL_OSC8M_ENABLE;
 while (!SYSCTRL->PCLKSR.bit.OSC8MRDY) {}
 GCLK->GENDIV.reg = GCLK_GENDIV_ID(0) | GCLK_GENDIV_DIV(1);
 gclk_wait();
 GCLK->GENCTRL.reg = GCLK_GENCTRL_ID(0) | GCLK_GENCTRL_SRC_OSC8M | GCLK_GENCTRL_GENEN;
 gclk_wait();
 /* SAMD21 DFLL erratum: first write ENABLE before reconfiguration (open loop). */
 dfll_wait();
 SYSCTRL->DFLLCTRL.reg = SYSCTRL_DFLLCTRL_ENABLE;
 dfll_wait();
 uint32_t coarse = (*(const uint32_t*)FUSES_DFLL48M_COARSE_CAL_ADDR &
                    FUSES_DFLL48M_COARSE_CAL_Msk) >> FUSES_DFLL48M_COARSE_CAL_Pos;
 uint32_t fine = (*(const uint32_t*)FUSES_DFLL48M_FINE_CAL_ADDR &
                  FUSES_DFLL48M_FINE_CAL_Msk) >> FUSES_DFLL48M_FINE_CAL_Pos;
 if (coarse == 0x3f) coarse = 0x1f;
 if (fine == 0x3ff) fine = 0x200;
 SYSCTRL->DFLLVAL.reg = SYSCTRL_DFLLVAL_COARSE(coarse) | SYSCTRL_DFLLVAL_FINE(fine);
 dfll_wait();
 SYSCTRL->DFLLCTRL.reg = SYSCTRL_DFLLCTRL_ENABLE;
 dfll_wait();
 PM->CPUSEL.reg = PM_CPUSEL_CPUDIV_DIV1;
 PM->APBASEL.reg = PM_APBASEL_APBADIV_DIV1;
 PM->APBBSEL.reg = PM_APBBSEL_APBBDIV_DIV1;
 PM->APBCSEL.reg = PM_APBCSEL_APBCDIV_DIV1;
 GCLK->GENCTRL.reg = GCLK_GENCTRL_ID(0) | GCLK_GENCTRL_SRC_DFLL48M |
                     GCLK_GENCTRL_GENEN | GCLK_GENCTRL_IDC;
 gclk_wait();
}

void pyb_samd_mux_pin(uint32_t pinmux) {
 unsigned pin = pinmux >> 16, mux = pinmux & 15, shift = (pin & 1) * 4;
 PORT->Group[0].PMUX[pin / 2].reg =
  (PORT->Group[0].PMUX[pin / 2].reg & ~(15u << shift)) | (mux << shift);
 PORT->Group[0].PINCFG[pin].reg = PORT_PINCFG_PMUXEN;
}

void pyb_samd_sercom_clock(unsigned gclk_id) {
 GCLK->CLKCTRL.reg = GCLK_CLKCTRL_ID(gclk_id) | GCLK_CLKCTRL_GEN_GCLK0 | GCLK_CLKCTRL_CLKEN;
 gclk_wait();
}
