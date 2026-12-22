.section .rodata
.balign 4
.global font_coverage
font_coverage:
.incbin "assets/font/coverage.bin"
.balign 4
.global font_base
font_base:
.incbin "assets/font/base.mjf"
#ifdef __ELF__
#ifndef __mips__
.section .note.GNU-stack,"",@progbits
#endif
#endif
