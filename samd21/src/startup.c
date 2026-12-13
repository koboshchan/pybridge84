#include "samd21.h"

extern uint32_t _estack, _sidata, _sdata, _edata, _sbss, _ebss;
void app_main(void);

void Default_Handler(void) {
 for (;;) __NOP();
}

void SERCOM1_Handler(void) __attribute__((weak, alias("Default_Handler")));
void SERCOM2_Handler(void) __attribute__((weak, alias("Default_Handler")));
void SERCOM3_Handler(void) __attribute__((weak, alias("Default_Handler")));
void TC3_Handler(void)     __attribute__((weak, alias("Default_Handler")));

void Reset_Handler(void) {
 __disable_irq();
 SysTick->CTRL = 0;
 NVIC->ICER[0] = 0xffffffffu;
 NVIC->ICPR[0] = 0xffffffffu;
 SCB->VTOR = 0x2000;
 __DSB();
 __ISB();
 uint32_t* src = &_sidata;
 for (uint32_t* p = &_sdata; p < &_edata;) *p++ = *src++;
 for (uint32_t* p = &_sbss; p < &_ebss;) *p++ = 0;
 app_main();
 for (;;) {}
}

__attribute__((section(".vectors"), used, aligned(256)))
void (*const vectors[44])(void) = {
 [0] = (void (*)(void))&_estack,
 [1] = Reset_Handler,
 [2 ... 43] = Default_Handler,
 [16 + SERCOM1_IRQn] = SERCOM1_Handler,
 [16 + SERCOM2_IRQn] = SERCOM2_Handler,
 [16 + SERCOM3_IRQn] = SERCOM3_Handler,
 [16 + TC3_IRQn]     = TC3_Handler,
};
