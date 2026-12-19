/* Linked to TEXT_OFFSET, but runs at any 4K aligned address */
ENTRY(_start)
SECTIONS
{
    . = LINK_BASE;
    .text   : { *(.startup) *(.text .text.*) }
    .rodata ALIGN(64) : { *(.rodata .rodata.*) }
    .data   ALIGN(64) : { *(.data .data.*) }
    .bss    ALIGN(4096) : { __bss_start = .; *(.bss .bss.* COMMON) . = ALIGN(4096); }
    _end = .;
    ASSERT(_end - LINK_BASE < 0x400000, "larger than IMAGE_SIZE in board.h")
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
