/* The payload's layout in main RAM: the shared state first, then the hook, then the rest. No .bss: the image is
   copied as is, so everything must be initialized data (build with -fno-zero-initialized-in-bss) */
ENTRY(vw_hook)
SECTIONS
{
    . = 0x023C0000;
    .vwstate : { KEEP(*(.vwstate)) }
    . = 0x023C0100;
    .text : { KEEP(*(.text.vw_hook)) *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    .bss : { *(.bss*) *(COMMON) }
    /DISCARD/ : { *(.ARM.exidx*) *(.ARM.extab*) *(.comment) *(.note*) }
}
