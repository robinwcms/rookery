ENTRY(_start)
SECTIONS { . = 1M;
 .text : { KEEP(*(.multiboot)) *(.text*) _etext = .; } .rodata : { *(.rodata*) } .data : { *(.data*) } .bss : { *(COMMON) *(.bss*) } _end = .;
 /DISCARD/ : { *(.note*) *(.eh_frame*) *(.comment) } }
