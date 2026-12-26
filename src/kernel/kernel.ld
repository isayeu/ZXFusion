ENTRY(kernel_entry)
SECTIONS
{
    . = DEFINED(__kernel_base) ? __kernel_base : 0x200000;
    .text ALIGN(4096) : {
        _text_start = .;
        *(.text.entry) *(.text .text.*)
        . = ALIGN(4096);
        _text_end = .;
    }
    .rodata ALIGN(4096) : {
        _rodata_start = .;
        *(.rodata .rodata.*)
        . = ALIGN(4096);
        _rodata_end = .;
    }
    .data ALIGN(4096) : {
        _data_start = .;
        *(.data .data.*)
        . = ALIGN(4096);
        _data_end = .;
    }
    .bss ALIGN(4096) (NOLOAD) : {
        _bss_start = .;
        *(COMMON) *(.bss .bss.*)
        _bss_end = .;
    }
    /DISCARD/ : { *(.comment) *(.note*) *(.eh_frame*) }
}
ASSERT(_bss_end <= 0x7e0000, "kernel BSS overlaps fixed stacks")
