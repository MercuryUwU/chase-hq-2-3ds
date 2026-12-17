#include "m68k.h"
#include <string.h>
static unsigned char *buf; static unsigned len;
void dasm_set(unsigned char *b, unsigned n){buf=b;len=n;}
static unsigned rd8(unsigned a){a&=0xffffff;return a<len?buf[a]:0xff;}
unsigned int m68k_read_disassembler_8(unsigned int a){return rd8(a);}
unsigned int m68k_read_disassembler_16(unsigned int a){return (rd8(a)<<8)|rd8(a+1);}
unsigned int m68k_read_disassembler_32(unsigned int a){return (m68k_read_disassembler_16(a)<<16)|m68k_read_disassembler_16(a+2);}
int dasm(unsigned pc, char *out){ return (int)m68k_disassemble(out, pc, M68K_CPU_TYPE_68000); }
