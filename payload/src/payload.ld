ENTRY(_start)
SECTIONS {
    . = 0;
    __image_start = .;
    /* GoldHEN payloads start with "jmp rel32"; some loaders check for it. */
    .text : { BYTE(0xe9) LONG(_start - 5) . = ALIGN(16); *(.text.entry) *(.text*) }
    .rodata : { *(.rodata*) }
    .data : { *(.data*) }
    .bss : { *(.bss*) *(COMMON) }
    .tail : { BYTE(0); }
    __image_end = .;
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
