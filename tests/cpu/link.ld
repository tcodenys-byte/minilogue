MEMORY { SRAM (rwx) : org = 0x20000000, len = 64K }
SECTIONS { .text : { KEEP(*(.text.f_*)) KEEP(*(.text.g_*)) *(.text*) *(.rodata*) *(.data*) *(.bss*) *(COMMON) } > SRAM }
