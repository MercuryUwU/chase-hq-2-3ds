SECTIONS {
  . = 0;
  .text : { KEEP(*(.text.vectors)) *(.text*) *(.rodata*) }
  _etext = .;
  .data 0xFF0000 : AT(_etext) { *(.data*) *(.bss*) *(COMMON) }
  /DISCARD/ : { *(.comment) *(.note*) }
}
