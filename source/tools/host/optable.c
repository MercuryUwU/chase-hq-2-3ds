// dumps: opcode handler-index cycles(68000)
#include "m68kops.c"
#include <stdio.h>
unsigned int m68k_read_memory_8(unsigned int a){return 0;}
unsigned int m68k_read_memory_16(unsigned int a){return 0;}
unsigned int m68k_read_memory_32(unsigned int a){return 0;}
void m68k_write_memory_8(unsigned int a, unsigned int v){}
void m68k_write_memory_16(unsigned int a, unsigned int v){}
void m68k_write_memory_32(unsigned int a, unsigned int v){}
unsigned int m68k_read_immediate_16(unsigned int a){return 0;}
unsigned int m68k_read_immediate_32(unsigned int a){return 0;}
unsigned int m68k_read_pcrelative_8(unsigned int a){return 0;}
unsigned int m68k_read_pcrelative_16(unsigned int a){return 0;}
unsigned int m68k_read_pcrelative_32(unsigned int a){return 0;}
unsigned int m68k_read_disassembler_8(unsigned int a){return 0;}
unsigned int m68k_read_disassembler_16(unsigned int a){return 0;}
unsigned int m68k_read_disassembler_32(unsigned int a){return 0;}
int md_int_ack(int l){return M68K_INT_ACK_AUTOVECTOR;}
int main(void){
  m68k_init(); m68k_set_cpu_type(M68K_CPU_TYPE_68000);
  int n=0; while(m68k_opcode_handler_table[n].mask) n++;
  for(int op=0;op<0x10000;op++){
    void (*h)(void)=m68ki_instruction_jump_table[op];
    int idx=-1; for(int i=0;i<n;i++) if(m68k_opcode_handler_table[i].opcode_handler==h){idx=i;break;}
    printf("%04x %d %d\n", op, idx, m68ki_cycles[0][op]);
  }
  return 0;
}
