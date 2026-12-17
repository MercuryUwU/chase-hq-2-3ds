// 68000 glue: Musashi interpreter fallback + dispatcher into the recompiled code.
#include <string.h>
#include "m68kcpu.h"
#include "md.h"
#include "m68kops.h"

int g_force_interp;
void (*g_unknown_hook)(uint32_t pc);
extern uint32_t g_rom_size;

// provided by the generated recompiled code
int recomp_run(void);              // runs recompiled code from REG_PC; 0 = PC is not a known entry
int recomp_known(uint32_t pc);

static int run_start, break_saved;

// ------------------------------------------------------------------ Musashi memory callbacks
unsigned int m68k_read_memory_8(unsigned int a) { return md_read8(a); }
unsigned int m68k_read_memory_16(unsigned int a) { return md_read16(a); }
unsigned int m68k_read_memory_32(unsigned int a) { return (md_read16(a) << 16) | md_read16(a + 2); }
void m68k_write_memory_8(unsigned int a, unsigned int v) { md_write8(a, v); }
void m68k_write_memory_16(unsigned int a, unsigned int v) { md_write16(a, v); }
void m68k_write_memory_32(unsigned int a, unsigned int v) { md_write16(a, v >> 16); md_write16(a + 2, v & 0xFFFF); }
unsigned int m68k_read_immediate_16(unsigned int a) {
    a &= 0xFFFFFF;
    if (a < g_rom_size) return (unsigned)((g_rom[a] << 8) | g_rom[a + 1]);
    return md_read16(a);
}
unsigned int m68k_read_immediate_32(unsigned int a) { return (m68k_read_immediate_16(a) << 16) | m68k_read_immediate_16(a + 2); }
unsigned int m68k_read_pcrelative_8(unsigned int a) { return md_read8(a); }
unsigned int m68k_read_pcrelative_16(unsigned int a) { return md_read16(a); }
unsigned int m68k_read_pcrelative_32(unsigned int a) { return m68k_read_memory_32(a); }
unsigned int m68k_read_disassembler_8(unsigned int a) { return md_read8(a); }
unsigned int m68k_read_disassembler_16(unsigned int a) { return md_read16(a); }
unsigned int m68k_read_disassembler_32(unsigned int a) { return m68k_read_memory_32(a); }

void vdp_irq_update(void);
int md_int_ack(int level) {
    if (level == 6) V.vint_pending = 0;
    else if (level == 4) V.hint_pending = 0;
    vdp_irq_update();
    return M68K_INT_ACK_AUTOVECTOR;
}

void cpu_init(void) {
    m68k_init();
    m68k_set_cpu_type(M68K_CPU_TYPE_68000);
}
void cpu_reset(void) {
    m68k_pulse_reset();
    RESET_CYCLES = 0;
}

void cpu_set_irq(int level) {
    uint old = CPU_INT_LEVEL;
    m68k_set_irq((unsigned)level);
    if ((uint)(level << 8) != old && (uint)(level << 8) > FLAG_INT_MASK) cpu_break();
}

void cpu_break(void) {
    if (m68ki_remaining_cycles > 0) { break_saved += m68ki_remaining_cycles; m68ki_remaining_cycles = 0; }
}

static inline void interp_step(void) {
    REG_PPC = REG_PC;
    REG_IR = m68ki_read_imm_16();
    m68ki_instruction_jump_table[REG_IR]();
    USE_CYCLES(CYC_INSTRUCTION[REG_IR]);
}

void cpu_run(int cycles) {
    run_start = cycles;
    break_saved = 0;
    SET_CYCLES(cycles);
    m68ki_check_interrupts();
    if (CPU_STOPPED) { SET_CYCLES(0); return; }
    while (GET_CYCLES() > 0) {
        if (!g_force_interp && recomp_run()) {
            if (CPU_STOPPED) SET_CYCLES(0);
            continue;
        }
        // interpreter: run until we reach a recompiled entry
        do {
            uint32_t pc = REG_PC & 0xFFFFFF;
            if (g_unknown_hook && pc < g_rom_size) g_unknown_hook(pc);
            interp_step();
            if (CPU_STOPPED) { SET_CYCLES(0); break; }
        } while (GET_CYCLES() > 0 && (g_force_interp || !recomp_known(REG_PC & 0xFFFFFF)));
    }
}

int cpu_cycles_run(void) {
    // cycles used = start - remaining(+saved) ; remaining <= 0 means overshoot
    int rem = GET_CYCLES() + break_saved;
    if (CPU_STOPPED && break_saved == 0) rem = 0;
    int used = run_start - rem;
    if (used < 1) used = 1;
    return used;
}

uint32_t cpu_pc(void) { return REG_PC; }

size_t cpu_state_size(void) { return sizeof(m68ki_cpu); }
void cpu_state_save(uint8_t *b) { memcpy(b, &m68ki_cpu, sizeof m68ki_cpu); }
void cpu_state_load(const uint8_t *b) {
    // keep host pointers (callbacks, tables) from the live context
    m68ki_cpu_core tmp;
    memcpy(&tmp, b, sizeof tmp);
    m68ki_cpu_core live = m68ki_cpu;
    m68ki_cpu = tmp;
    m68ki_cpu.int_ack_callback = live.int_ack_callback;
    m68ki_cpu.bkpt_ack_callback = live.bkpt_ack_callback;
    m68ki_cpu.reset_instr_callback = live.reset_instr_callback;
    m68ki_cpu.cmpild_instr_callback = live.cmpild_instr_callback;
    m68ki_cpu.rte_instr_callback = live.rte_instr_callback;
    m68ki_cpu.tas_instr_callback = live.tas_instr_callback;
    m68ki_cpu.illg_instr_callback = live.illg_instr_callback;
    m68ki_cpu.trap_instr_callback = live.trap_instr_callback;
    m68ki_cpu.pc_changed_callback = live.pc_changed_callback;
    m68ki_cpu.set_fc_callback = live.set_fc_callback;
    m68ki_cpu.instr_hook_callback = live.instr_hook_callback;
    m68ki_cpu.cyc_instruction = live.cyc_instruction;
    m68ki_cpu.cyc_exception = live.cyc_exception;
}
