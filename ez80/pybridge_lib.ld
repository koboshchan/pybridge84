MEMORY
{
    lib : ORIGIN = 0x000000, LENGTH = 0x010000
}

SECTIONS
{
    . = 0x000000;

    .text :
    {
        *(.text .text.* .gnu.linkonce.t.*)
    } >lib

    .rodata :
    {
        *(.rodata .rodata.* .gnu.linkonce.r.*)
    } >lib

    .data :
    {
        *(.data .data.* .gnu.linkonce.d.*)
    } >lib

    .bss :
    {
        *(.bss .bss.* .gnu.linkonce.b.*)
        *(COMMON)
    } >lib

    ___lib_end = .;

    /DISCARD/ :
    {
        *(.comment)
        *(.note*)
        *(.eh_frame*)
        *(.debug*)
    }
}
