ENTRY(Reset_Handler)
MEMORY {
 FLASH (rx) : ORIGIN = 0x00002000, LENGTH = 0x0003e000
 RAM (rwx) : ORIGIN = 0x20000000, LENGTH = 0x00007ff8
}
PHDRS {
 text PT_LOAD FLAGS(5);
 ram PT_LOAD FLAGS(6);
}
_estack = ORIGIN(RAM) + LENGTH(RAM);
SECTIONS {
 .vectors : { KEEP(*(.vectors)) } > FLASH :text
 .text : { *(.text*) *(.rodata*) . = ALIGN(4); } > FLASH :text
 .ARM.exidx : { *(.ARM.exidx*) } > FLASH :text
 _sidata = LOADADDR(.data);
 .data : { . = ALIGN(4); _sdata = .; *(.data*) . = ALIGN(4); _edata = .; } > RAM AT> FLASH :ram
 .bss (NOLOAD) : { . = ALIGN(4); _sbss = .; *(.bss*) *(COMMON) . = ALIGN(4); _ebss = .; } > RAM :ram
 /DISCARD/ : { *(.comment*) *(.note*) }
 ASSERT(ADDR(.vectors) == 0x2000, "vectors not at app base")
 ASSERT(_estack <= 0x20007ff8, "reserved boot SRAM overlapped")
 ASSERT(_ebss + 2048 <= _estack, "less than 2KB stack")
 ASSERT(Reset_Handler >= 0x2000, "reset below app")
}
