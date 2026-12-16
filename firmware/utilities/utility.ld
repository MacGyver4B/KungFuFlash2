/* Linker script for a utility (utility_api.h) - linked to UTIL_SRD_BASE
 * (UTIL_ADDR, see Makefile) and relocated by the loader. The image is
 * header, code, rodata, data and bss in one block; the bss is part of the
 * size in the header (the loader clears it). */
MEMORY
{
    UTIL (rwx) : ORIGIN = UTIL_ADDR, LENGTH = UTIL_SIZE
}

SECTIONS
{
    .image :
    {
        KEEP(*(.util_header))
        *(.text*)
        *(.rodata*)
        *(.data*)
        . = ALIGN(4);
        __util_bss = .;
        *(.bss*)
        *(COMMON)
        . = ALIGN(4);
        __util_end = .;
    } > UTIL

    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.attributes) *(.comment) }
}
