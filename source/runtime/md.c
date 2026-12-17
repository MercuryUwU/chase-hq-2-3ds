// Mega Drive system: 68k bus, I/O, Z80 side, frame loop, save states.
#include <string.h>
#include <stdlib.h>
#include "md.h"
#include "../ext/z80/z80.h"

MdState S;
uint8_t *g_rom;
uint32_t g_rom_size, g_rom_mask;
void vdp_irq_update(void);

// ------------------------------------------------------------------ controller (3-button)
static uint8_t pad_read(int p) {
    uint8_t th = S.pad_th[p];
    uint8_t k = S.pad[p];
    uint8_t v;
    if (th) {   // TH=1: ? 1 C B R L D U
        v = 0x40 | 0x3F;
        if (k & PAD_UP) v &= ~0x01;
        if (k & PAD_DOWN) v &= ~0x02;
        if (k & PAD_LEFT) v &= ~0x04;
        if (k & PAD_RIGHT) v &= ~0x08;
        if (k & PAD_B) v &= ~0x10;
        if (k & PAD_C) v &= ~0x20;
    } else {    // TH=0: ? 0 S A 0 0 D U
        v = 0x33;
        if (k & PAD_UP) v &= ~0x01;
        if (k & PAD_DOWN) v &= ~0x02;
        if (k & PAD_A) v &= ~0x10;
        if (k & PAD_START) v &= ~0x20;
    }
    // bits set as output by ctrl reg read back the latched TH
    return (uint8_t)((v & ~S.pad_ctrl[p]) | ((th ? 0x40 : 0) & S.pad_ctrl[p]) | 0x80 * 0);
}

static uint8_t io_read(uint32_t a) {
    switch ((a >> 1) & 0x0F) {
    case 0: return 0xA0;                         // USA, NTSC, no expansion
    case 1: return pad_read(0);
    case 2: return pad_read(1);
    case 3: return 0x7F;
    case 4: return S.pad_ctrl[0];
    case 5: return S.pad_ctrl[1];
    case 6: return 0;
    default: return 0;
    }
}
static void io_write(uint32_t a, uint8_t v) {
    switch ((a >> 1) & 0x0F) {
    case 1: S.pad_th[0] = (v & 0x40) ? 1 : 0; break;
    case 2: S.pad_th[1] = (v & 0x40) ? 1 : 0; break;
    case 4: S.pad_ctrl[0] = v; break;
    case 5: S.pad_ctrl[1] = v; break;
    default: break;
    }
}

// ------------------------------------------------------------------ Z80 glue
static z80 Z;
static uint32_t z80_frame_base;   // Z.cyc at frame start

static uint8_t zbus_read(void *u, uint16_t a) {
    (void)u;
    if (a < 0x4000) return S.zram[a & 0x1FFF];
    if (a < 0x6000) { audio_sync(); return ym_read_status(); }
    if (a < 0x8000) return 0xFF;
    uint32_t addr = S.zbank | (a & 0x7FFF);
    if (addr >= 0xA00000 && addr < 0xA10000) return 0xFF;   // Z80 accessing itself: locks up on hw
    return (uint8_t)md_read8(addr);
}
static void zbus_write(void *u, uint16_t a, uint8_t v) {
    (void)u;
    if (a < 0x4000) { S.zram[a & 0x1FFF] = v; return; }
    if (a < 0x6000) { audio_sync(); ym_write(a & 3, v); return; }
    if (a < 0x6100) { S.zbank = ((S.zbank >> 1) | ((uint32_t)(v & 1) << 23)) & 0xFF8000; return; }
    if (a >= 0x7F00 && a < 0x7F20) { if (a == 0x7F11 || a == 0x7F13 || a == 0x7F15 || a == 0x7F17) { audio_sync(); psg_write(v); } return; }
    if (a < 0x8000) return;
    uint32_t addr = S.zbank | (a & 0x7FFF);
    md_write8(addr, v);
}
static uint8_t zport_in(z80 *z, uint8_t p) { (void)z; (void)p; return 0xFF; }
static void zport_out(z80 *z, uint8_t p, uint8_t v) { (void)z; (void)p; (void)v; }

void z80g_init(void) {
    z80_init(&Z);
    Z.read_byte = zbus_read; Z.write_byte = zbus_write;
    Z.port_in = zport_in; Z.port_out = zport_out;
}
void z80g_reset(void) {
    unsigned long c = Z.cyc;
    z80_init(&Z);
    Z.read_byte = zbus_read; Z.write_byte = zbus_write;
    Z.port_in = zport_in; Z.port_out = zport_out;
    Z.cyc = c;
}
static int32_t z80_target;   // frame-relative z80 cycle target
int g_z80_running;
void z80g_run(int cycles) {
    z80_target += cycles;
    if (S.z80_reset || S.z80_busreq) {
        Z.cyc = z80_frame_base + (uint32_t)z80_target;
        return;
    }
    g_z80_running = 1;
    while ((int32_t)(Z.cyc - z80_frame_base) < z80_target) z80_step(&Z);
    g_z80_running = 0;
}
void z80g_irq(int on) {
    if (on && !S.z80_reset) z80_gen_int(&Z, 0xFF);
    else Z.int_pending = 0;
}
uint32_t z80g_now(void) { return (uint32_t)(Z.cyc - z80_frame_base); }
size_t z80g_state_size(void) { return sizeof(z80); }
void z80g_state_save(uint8_t *b) { memcpy(b, &Z, sizeof Z); }
void z80g_state_load(const uint8_t *b) {
    memcpy(&Z, b, sizeof Z);
    Z.read_byte = zbus_read; Z.write_byte = zbus_write;
    Z.port_in = zport_in; Z.port_out = zport_out;
    Z.userdata = NULL;
}

// ------------------------------------------------------------------ 68k bus
unsigned int md_read8(unsigned int a) {
    a &= 0xFFFFFF;
    if (a < 0x400000) return a < g_rom_size ? g_rom[a] : 0xFF;
    if (a >= 0xE00000) return S.ram[a & 0xFFFF];
    if (a >= 0xC00000 && a < 0xC00020) {
        uint16_t w = md_read16(a & ~1u);
        return (a & 1) ? (w & 0xFF) : (w >> 8);
    }
    if (a >= 0xA00000 && a < 0xA10000) {
        if (!S.z80_busreq && !S.z80_reset) return 0xFF;
        uint16_t za = a & 0xFFFF;
        if (za < 0x4000) return S.zram[za & 0x1FFF];
        if (za < 0x6000) { audio_sync(); return ym_read_status(); }
        return 0xFF;
    }
    if (a >= 0xA10000 && a < 0xA10020) return io_read(a);
    if ((a & 0xFFFF00) == 0xA11100) return S.z80_busreq && !S.z80_reset ? 0x00 : 0x01;   // bit0: 0 = granted
    return 0xFF;
}

unsigned int md_read16(unsigned int a) {
    a &= 0xFFFFFE;
    if (a < 0x400000) return a < g_rom_size ? (unsigned)((g_rom[a] << 8) | g_rom[a + 1]) : 0xFFFF;
    if (a >= 0xE00000) { a &= 0xFFFF; return (unsigned)((S.ram[a] << 8) | S.ram[a + 1]); }
    if (a >= 0xC00000 && a < 0xC00020) {
        switch (a & 0x1F) {
        case 0x00: case 0x02: return vdp_read_data();
        case 0x04: case 0x06: return vdp_read_status();
        case 0x08: case 0x0A: case 0x0C: case 0x0E: return vdp_read_hv();
        default: return 0xFFFF;
        }
    }
    if (a >= 0xA00000 && a < 0xA10000) { unsigned b = md_read8(a); return (b << 8) | b; }
    if (a >= 0xA10000 && a < 0xA10020) { unsigned b = io_read(a); return (b << 8) | b; }
    if ((a & 0xFFFF00) == 0xA11100) return (S.z80_busreq && !S.z80_reset ? 0x0000 : 0x0100) | 0xFEFE;
    return 0xFFFF;
}

void md_write8(unsigned int a, unsigned int v) {
    a &= 0xFFFFFF; v &= 0xFF;
    if (a >= 0xE00000) { S.ram[a & 0xFFFF] = (uint8_t)v; return; }
    if (a >= 0xC00000 && a < 0xC00020) {
        if (a >= 0xC00010 && a < 0xC00018) { if (a & 1) { audio_sync(); psg_write((uint8_t)v); } return; }
        md_write16(a & ~1u, (v << 8) | v);
        return;
    }
    if (a >= 0xA00000 && a < 0xA10000) {
        if (!S.z80_busreq && !S.z80_reset) return;
        uint16_t za = a & 0xFFFF;
        if (za < 0x4000) { S.zram[za & 0x1FFF] = (uint8_t)v; return; }
        if (za < 0x6000) { audio_sync(); ym_write(za & 3, (uint8_t)v); return; }
        if (za < 0x6100) { S.zbank = ((S.zbank >> 1) | ((uint32_t)(v & 1) << 23)) & 0xFF8000; return; }
        if (za >= 0x7F00) { if (za & 1) { audio_sync(); psg_write((uint8_t)v); } }
        return;
    }
    if (a >= 0xA10000 && a < 0xA10020) { io_write(a, (uint8_t)v); return; }
    if ((a & 0xFFFF00) == 0xA11100) {
        if (!(a & 1)) {
            int req = v & 1;
            if (req != S.z80_busreq) {
                if (!req) { /* release: Z80 resumes */ }
                S.z80_busreq = (uint8_t)req;
            }
        }
        return;
    }
    if ((a & 0xFFFF00) == 0xA11200) {
        if (!(a & 1)) {
            int rst = !(v & 1);
            if (rst && !S.z80_reset) { audio_sync(); z80g_reset(); ym_reset(); }
            S.z80_reset = (uint8_t)rst;
        }
        return;
    }
}

void md_write16(unsigned int a, unsigned int v) {
    a &= 0xFFFFFE; v &= 0xFFFF;
    if (a >= 0xE00000) { a &= 0xFFFF; S.ram[a] = (uint8_t)(v >> 8); S.ram[a + 1] = (uint8_t)v; return; }
    if (a >= 0xC00000 && a < 0xC00020) {
        switch (a & 0x1F) {
        case 0x00: case 0x02: vdp_write_data((uint16_t)v); break;
        case 0x04: case 0x06: {
            uint8_t ie_before = V.reg[1] & 0x20, hie_before = V.reg[0] & 0x10;
            vdp_write_ctrl((uint16_t)v);
            if ((V.reg[1] & 0x20) != ie_before || (V.reg[0] & 0x10) != hie_before) cpu_break();
            if (V.dma_cycles) cpu_break();
            break; }
        case 0x10: case 0x12: case 0x14: case 0x16: audio_sync(); psg_write((uint8_t)v); break;
        default: break;
        }
        return;
    }
    if (a >= 0xA00000 && a < 0xA10000) { md_write8(a, v >> 8); return; }
    if (a >= 0xA10000 && a < 0xA10020) { io_write(a, (uint8_t)v); return; }
    if ((a & 0xFFFF00) == 0xA11100 || (a & 0xFFFF00) == 0xA11200) { md_write8(a, v >> 8); return; }
}

// ------------------------------------------------------------------ frame
int md_load(const uint8_t *rom, size_t len) {
    if (len < 0x200 || len > 0x400000) return -1;
    uint32_t sz = 1; while (sz < len) sz <<= 1;
    g_rom = (uint8_t *)malloc(sz);
    if (!g_rom) return -1;
    memset(g_rom, 0xFF, sz);
    memcpy(g_rom, rom, len);
    g_rom_size = (uint32_t)len;
    g_rom_mask = sz - 1;
    cpu_init();
    z80g_init();
    ym_init();
    return 0;
}

void md_reset(void) {
    memset(S.ram, 0, sizeof S.ram);
    memset(S.zram, 0, sizeof S.zram);
    S.zbank = 0; S.z80_busreq = 0; S.z80_reset = 1;
    S.pad_th[0] = S.pad_th[1] = 1;
    S.pad_ctrl[0] = S.pad_ctrl[1] = 0;
    S.frame = 0;
    vdp_reset();
    psg_reset();
    ym_reset();
    z80g_reset();
    cpu_reset();
}

static int32_t m68k_line_debt;
uint32_t g_frame_68k_cycles;
uint32_t md_now_68k(void) { return g_frame_68k_cycles + (uint32_t)(S.line_cyc > 0 ? S.line_cyc : 0); }

static void run_68k(int cycles) {
    // stall for DMA first
    while (cycles > 0 && V.dma_cycles > 0) {
        int s = V.dma_cycles < cycles ? V.dma_cycles : cycles;
        V.dma_cycles -= s; cycles -= s; S.line_cyc += s;
    }
    if (cycles <= 0) return;
    int before = S.line_cyc;
    int target = before + cycles + m68k_line_debt;
    while (S.line_cyc < target) {
        int want = target - S.line_cyc;
        cpu_run(want);
        S.line_cyc += cpu_cycles_run();
        if (V.dma_cycles > 0) {
            int s = V.dma_cycles;
            V.dma_cycles = 0;
            S.line_cyc += s;
        }
    }
    m68k_line_debt = target - S.line_cyc;
}

void md_run_frame(void) {
    g_frame_68k_cycles = 0;
    z80_frame_base = (uint32_t)Z.cyc;
    z80_target = 0;
    S.z80_cyc_debt = 0;
    for (int line = 0; line < LINES_PER_FRAME; line++) {
        V.line = (uint16_t)line;
        S.line_cyc = 0;
        // H interrupt counter (counts on lines 0..224, reloads elsewhere)
        if (line <= 224) {
            if (--V.hint_counter < 0) {
                V.hint_counter = V.reg[10];
                V.hint_pending = 1;
                vdp_irq_update();
            }
        } else {
            V.hint_counter = V.reg[10];
        }
        if (line == 224) {
            V.vint_pending = 1;
            run_68k(20);            // V-int fires a little into the line
            vdp_irq_update();
            z80g_irq(1);
            run_68k(M68K_PER_LINE - 20);
        } else if (line < 224) {
            run_68k(100);           // hblank: H-int handler changes land on this line
            vdp_render_line(line);
            run_68k(M68K_PER_LINE - 100);
        } else {
            run_68k(M68K_PER_LINE);
        }
        g_frame_68k_cycles += (uint32_t)S.line_cyc;
        S.line_cyc = 0;
        z80g_run(Z80_PER_LINE);
        if (line == 224) z80g_irq(0);
    }
    V.odd ^= 1;
    S.frame++;
    audio_frame_end();
}

// ------------------------------------------------------------------ states
#define STATE_MAGIC 0x4D445331u   // "MDS1"
size_t md_state_size(void) {
    return 8 + sizeof S + sizeof V + cpu_state_size() + z80g_state_size() + ym_state_size() + 8;
}
void md_state_save(uint8_t *b) {
    uint32_t m = STATE_MAGIC;
    memcpy(b, &m, 4); b += 4;
    uint32_t sz = (uint32_t)md_state_size();
    memcpy(b, &sz, 4); b += 4;
    memcpy(b, &S, sizeof S); b += sizeof S;
    memcpy(b, &V, sizeof V); b += sizeof V;
    cpu_state_save(b); b += cpu_state_size();
    z80g_state_save(b); b += z80g_state_size();
    ym_state_save(b); b += ym_state_size();
    memcpy(b, &m68k_line_debt, 4); b += 4;
    memcpy(b, &z80_frame_base, 4);
}
int md_state_load(const uint8_t *b, size_t len) {
    uint32_t m, sz;
    if (len != md_state_size()) return -1;
    memcpy(&m, b, 4); memcpy(&sz, b + 4, 4);
    if (m != STATE_MAGIC || sz != len) return -1;
    b += 8;
    memcpy(&S, b, sizeof S); b += sizeof S;
    memcpy(&V, b, sizeof V); b += sizeof V;
    cpu_state_load(b); b += cpu_state_size();
    z80g_state_load(b); b += z80g_state_size();
    if (ym_state_load(b, ym_state_size())) return -1;
    b += ym_state_size();
    memcpy(&m68k_line_debt, b, 4); b += 4;
    memcpy(&z80_frame_base, b, 4);
    vdp_cram_refresh();
    vdp_irq_update();
    return 0;
}
