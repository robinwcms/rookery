SECTIONS { . = 0x40000000; .all : { *(.start) *(.text*) *(.rodata*) *(.data*) *(COMMON) *(.bss*) } /DISCARD/ : { *(.note*) *(.eh_frame*) *(.comment) } }
