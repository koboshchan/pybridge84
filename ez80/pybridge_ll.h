#pragma once
/* Internal low-level TI-84 Plus CE Python ROM bindings (or host test mocks). */
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifndef PYB_HOST_MOCK
#include <tice.h>
#include <compression.h>
#include <string.h>

typedef uint8_t (*pyb_fn8_t)(void);
typedef void    (*pyb_fnv_t)(void);
typedef void    (*pyb_fn1_t)(uint8_t);
typedef uint8_t (*pyb_fnx_t)(const void*, void*, uint24_t);
typedef uint8_t (*pyb_fninq_t)(uint8_t, void*);
typedef uint8_t (*pyb_fnmsc_t)(uint8_t, uint24_t, uint32_t, uint24_t, void*);

static inline bool pyb_ll_supported(void) {
 static const uint8_t sig[9] = {0xFD, 0x21, 0x80, 0x00, 0xD0, 0xFD, 0xCB, 0x42, 0x7E};
 if (((*(const volatile uint8_t*)0xD000C2) & 0x80u) == 0) return false;
 return memcmp((const void*)0x04C052, sig, sizeof(sig)) == 0;
}
static inline void pyb_ll_configure_spi(void) {
 ((pyb_fnv_t)0x4C33B)();
 ((pyb_fn1_t)0x4C159)(1);
 ((pyb_fn1_t)0x4C4BC)(1);
}
static inline void pyb_ll_power_on(void) {
 (void)((pyb_fn8_t)0x4C539)();
 ((pyb_fnv_t)0x4C052)();
}
static inline void pyb_ll_power_off(void) { ((pyb_fnv_t)0x4C37D)(); }
static inline uint8_t pyb_ll_sync(void) { return ((pyb_fn8_t)0x4C3EE)(); }
static inline uint8_t pyb_ll_spi_frame(const void* tx, void* rx, size_t len) {
 return ((pyb_fnx_t)0x4C20A)(tx, rx, (uint24_t)len);
}
static inline uint8_t pyb_ll_poll_ready(void) { return ((pyb_fn8_t)0x4C50D)(); }
static inline uint8_t pyb_ll_inquiry(uint8_t lun, void* out) {
 return ((pyb_fninq_t)0x22288)(lun, out);
}
static inline uint8_t pyb_ll_msc_read(uint8_t lun, size_t count, uint32_t lba,
                                      size_t bytes, void* buf) {
 return ((pyb_fnmsc_t)0x22294)(lun, (uint24_t)count, lba, (uint24_t)bytes, buf);
}
static inline uint8_t pyb_ll_msc_write(uint8_t lun, size_t count, uint32_t lba,
                                       size_t bytes, void* buf) {
 return ((pyb_fnmsc_t)0x22298)(lun, (uint24_t)count, lba, (uint24_t)bytes, buf);
}
static inline void pyb_ll_delay_ms(unsigned ms) {
 uint16_t saved = timer_Control;
 bool started = (saved & TIMER1_ENABLE) == 0;
 if (started) timer_Enable(1, TIMER_32K, TIMER_NOINT, TIMER_UP);
 delay((uint16_t)ms);
 if (started) timer_Control = saved;
}
static inline void pyb_ll_zx0_decompress(void* dst, const void* src) {
 zx0_Decompress(dst, src);
}
#else
/* Host test hooks implemented by the test harness. */
bool    pyb_ll_supported(void);
void    pyb_ll_configure_spi(void);
void    pyb_ll_power_on(void);
void    pyb_ll_power_off(void);
uint8_t pyb_ll_sync(void);
uint8_t pyb_ll_spi_frame(const void* tx, void* rx, size_t len);
uint8_t pyb_ll_poll_ready(void);
uint8_t pyb_ll_inquiry(uint8_t lun, void* out);
uint8_t pyb_ll_msc_read(uint8_t lun, size_t count, uint32_t lba, size_t bytes, void* buf);
uint8_t pyb_ll_msc_write(uint8_t lun, size_t count, uint32_t lba, size_t bytes, void* buf);
void    pyb_ll_delay_ms(unsigned ms);
void    pyb_ll_zx0_decompress(void* dst, const void* src);
#endif
