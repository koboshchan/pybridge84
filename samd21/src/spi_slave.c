#include "samd21.h"
#include "pybridge_samd.h"

#define PYB_SPI (&SERCOM0->SPI)

_Static_assert((SERCOM_SPI_CTRLA_MODE_SPI_SLAVE | SERCOM_SPI_CTRLA_DOPO(1) |
                SERCOM_SPI_CTRLA_DIPO(0)) == 0x10008,
               "stock TI-84 CE Python SPI slave configuration");

static void spi_sync(void) { while (PYB_SPI->SYNCBUSY.reg) {} }

void pyb_samd_spi_init(void) {
 PM->APBCMASK.reg |= PM_APBCMASK_SERCOM0;
 pyb_samd_sercom_clock(SERCOM0_GCLK_ID_CORE);
 pyb_samd_mux_pin(PINMUX_PA06D_SERCOM0_PAD2); /* MISO */
 pyb_samd_mux_pin(PINMUX_PA07D_SERCOM0_PAD3); /* SCK  */
 pyb_samd_mux_pin(PINMUX_PA08C_SERCOM0_PAD0); /* MOSI */
 pyb_samd_mux_pin(PINMUX_PA09C_SERCOM0_PAD1); /* SS   */
 PYB_SPI->CTRLA.reg = 0;
 spi_sync();
 PYB_SPI->CTRLA.reg = SERCOM_SPI_CTRLA_SWRST;
 while (PYB_SPI->CTRLA.bit.SWRST || PYB_SPI->SYNCBUSY.reg) {}
 PYB_SPI->CTRLA.reg = SERCOM_SPI_CTRLA_MODE_SPI_SLAVE | SERCOM_SPI_CTRLA_DOPO(1);
 PYB_SPI->CTRLB.reg = SERCOM_SPI_CTRLB_SSDE | SERCOM_SPI_CTRLB_PLOADEN;
 spi_sync();
 PYB_SPI->CTRLA.reg |= SERCOM_SPI_CTRLA_ENABLE;
 spi_sync();
}

/* Match stock frame boundaries: RXEN, wait SSL, transfer, wait TXC, RXEN off. */
static void frame_begin(void) {
 PYB_SPI->CTRLB.reg |= SERCOM_SPI_CTRLB_RXEN;
 spi_sync();
 while (!(PYB_SPI->INTFLAG.reg & SERCOM_SPI_INTFLAG_SSL)) {}
 PYB_SPI->INTFLAG.reg = SERCOM_SPI_INTFLAG_SSL;
}

static void frame_end(void) {
 /* Stock boot 0x10ac drains RX before waiting TXC, then disables RXEN. */
 while (PYB_SPI->INTFLAG.reg & SERCOM_SPI_INTFLAG_RXC) { (void)PYB_SPI->DATA.reg; }
 while (!(PYB_SPI->INTFLAG.reg & SERCOM_SPI_INTFLAG_TXC)) {}
 PYB_SPI->CTRLB.reg &= ~SERCOM_SPI_CTRLB_RXEN;
 spi_sync();
 PYB_SPI->INTFLAG.reg = SERCOM_SPI_INTFLAG_TXC;
}

unsigned pyb_samd_spi_recv(uint8_t* p, unsigned cap) {
 unsigned n = 0;
 frame_begin();
 for (;;) {
  uint8_t flags = PYB_SPI->INTFLAG.reg;
  if (flags & SERCOM_SPI_INTFLAG_RXC) {
   uint8_t v = (uint8_t)PYB_SPI->DATA.reg;
   if (n < cap) p[n] = v;
   n++;
  }
  if (flags & SERCOM_SPI_INTFLAG_TXC) break;
 }
 frame_end();
 return n;
}

void pyb_samd_spi_send(const uint8_t* p, unsigned n) {
 /* Stock boot 0x11b8 queues ALL requested bytes before observing TXC.
  * Mask interrupts ONLY during the short active SPI frame (never while waiting for CS),
  * preventing app ISRs (such as UART RX) from starving the 2-byte SPI TX pipeline. */
 unsigned i = 0;
 frame_begin();
 uint32_t irq = __get_PRIMASK();
 __disable_irq();
 while (i < n) {
  if (PYB_SPI->INTFLAG.reg & SERCOM_SPI_INTFLAG_DRE) PYB_SPI->DATA.reg = p[i++];
 }
 frame_end();
 __set_PRIMASK(irq);
}

void pyb_samd_spi_send_byte(uint8_t value) {
 pyb_samd_spi_send(&value, 1);
}

void pyb_samd_spi_prefix(uint8_t status) {
 pyb_samd_spi_send_byte(0);
 pyb_samd_spi_send_byte(status);
}

void pyb_samd_spi_phase_prefix(uint8_t status) {
 /* Stock app 0x13f20 barrier: discard stale TXC and wait for a new poll boundary
  * after busy work. Interrupts stay enabled while waiting. */
 PYB_SPI->INTFLAG.reg = SERCOM_SPI_INTFLAG_TXC;
 while (!(PYB_SPI->INTFLAG.reg & SERCOM_SPI_INTFLAG_TXC)) {}
 PYB_SPI->INTFLAG.reg = SERCOM_SPI_INTFLAG_TXC;
 pyb_samd_spi_prefix(status);
}
