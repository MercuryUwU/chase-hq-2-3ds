    .section .text.vectors
    .globl _start
    .long 0x00FFFE00, _start
    .rept 22
    .long bad
    .endr
    .long bad, bad, bad, bad, hint_isr, bad, vint_isr, bad   /* 24..31: 0x60..0x7C */
    .rept 32
    .long bad
    .endr
    /* header at 0x100 */
    .ascii "SEGA GENESIS    "
    .ascii "(C)TEST 2026.DEC"
    .ascii "RECOMP TEST ROM                                 "
    .ascii "RECOMP TEST ROM                                 "
    .ascii "GM 00000000-00"
    .word 0
    .ascii "J               "
    .long 0, 0x3FFFF, 0xFF0000, 0xFFFFFF
    .ascii "            "
    .ascii "            "
    .ascii "                                        "
    .ascii "JUE             "
_start:
    move.w #0x2700, %sr
    lea 0x00FFFE00, %sp
    /* clear RAM */
    lea 0xFF0000, %a0
    move.w #0x3F7F, %d0
1:  clr.l (%a0)+
    dbf %d0, 1b
    jsr main
2:  bra 2b
bad:
    rte
vint_isr:
    movem.l %d0-%d7/%a0-%a6, -(%sp)
    jsr vint
    movem.l (%sp)+, %d0-%d7/%a0-%a6
    rte
hint_isr:
    movem.l %d0-%d1/%a0-%a1, -(%sp)
    jsr hint
    movem.l (%sp)+, %d0-%d1/%a0-%a1
    rte
    .globl set_sr
set_sr:
    move.w 6(%sp), %sr
    rts
    .globl wait_stop
wait_stop:
    stop #0x2000
    rts
