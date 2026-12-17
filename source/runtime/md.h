// Mega Drive / Genesis runtime for statically recompiled 68000 games.
#pragma once
#include <stdint.h>
#include <stddef.h>
#ifdef __cplusplus
extern "C" {
#endif

// NTSC timing
#define MCLK            53693175
#define M68K_PER_LINE   488      // 3420 / 7 = 488.57
#define Z80_PER_LINE    228      // 3420 / 15
#define LINES_PER_FRAME 262
#define YM_RATE         53267    // MCLK / 7 / 144
#define PSG_RATE        YM_RATE

// ------------------------------------------------------------------ VDP
typedef struct {
    uint8_t  reg[32];
    uint8_t  vram[0x10000];
    uint16_t cram[64];
    uint16_t vsram[40];
    uint16_t addr;
    uint8_t  code;
    uint8_t  pending;         // first half of a command written
    uint8_t  fill_pending;    // DMA fill armed, waits for data write
    uint8_t  vint_pending, hint_pending;
    uint8_t  sprite_ovf, sprite_col;
    uint8_t  odd;
    int16_t  hint_counter;
    uint16_t line;            // current scanline 0..261
    uint16_t read_buf;
    uint8_t  hv_latched;
    uint16_t hv_latch;
    int32_t  dma_cycles;      // 68k cycles to stall
} VdpState;

extern VdpState V;
extern uint16_t g_fb[224][320];      // RGB565 output, H32 is centred
extern int g_fb_width;               // 256 or 320 (last frame)

void vdp_reset(void);
void vdp_write_data(uint16_t v);
void vdp_write_ctrl(uint16_t v);
uint16_t vdp_read_data(void);
uint16_t vdp_read_status(void);
uint16_t vdp_read_hv(void);
void vdp_render_line(int line);
void vdp_cram_refresh(void);

// ------------------------------------------------------------------ PSG
typedef struct {
    uint16_t tone[3];
    uint8_t  vol[4];
    uint8_t  noise;
    uint8_t  latch;
    uint16_t cnt[4];
    uint8_t  out[4];
    uint16_t lfsr;
    uint32_t frac;
} PsgState;
void psg_reset(void);
void psg_write(uint8_t v);

// ------------------------------------------------------------------ YM2612 (ymfm wrapper, C++ side)
void ym_init(void);
void ym_reset(void);
void ym_write(int port, uint8_t v);      // port 0..3, at current time
uint8_t ym_read_status(void);
size_t ym_state_size(void);
void ym_state_save(uint8_t *buf);
int ym_state_load(const uint8_t *buf, size_t n);
// audio production: called by the core
void audio_sync(void);                   // render audio up to "now"
int  audio_take(int16_t *out, int max);  // stereo interleaved sample pairs, returns pairs
void audio_frame_end(void);
extern int g_audio_enabled;
void audio_worker_run(void);   // audio thread body: render committed frames
void audio_kick(void);         // platform hook, called at frame end
int  audio_busy(void);
int  audio_queued(void);
extern int g_skip_render;

// ------------------------------------------------------------------ system
typedef struct {
    uint8_t  ram[0x10000];
    uint8_t  zram[0x2000];
    uint32_t zbank;           // 9-bit bank << 15
    uint8_t  z80_busreq;      // 1 = 68k owns the Z80 bus
    uint8_t  z80_reset;       // 1 = Z80 held in reset
    uint8_t  pad_th[2];
    uint8_t  pad_ctrl[2];
    uint8_t  pad[2];          // active-high: U D L R B C A S
    uint32_t frame;
    int32_t  line_cyc;        // 68k cycles executed in the current line
    int32_t  z80_cyc_debt;
    PsgState psg;
} MdState;

extern MdState S;
extern uint8_t *g_rom;
extern uint32_t g_rom_size;
extern uint32_t g_rom_mask;

int  md_load(const uint8_t *rom, size_t len);
void md_reset(void);
void md_run_frame(void);
uint32_t md_now_68k(void);   // 68k cycles since frame start

// pad bits
#define PAD_UP 0x01
#define PAD_DOWN 0x02
#define PAD_LEFT 0x04
#define PAD_RIGHT 0x08
#define PAD_B 0x10
#define PAD_C 0x20
#define PAD_A 0x40
#define PAD_START 0x80

// 68k bus (also used by the recompiled code via Musashi callbacks)
unsigned int md_read8(unsigned int a);
unsigned int md_read16(unsigned int a);
void md_write8(unsigned int a, unsigned int v);
void md_write16(unsigned int a, unsigned int v);

// cpu glue (cpu.c)
void cpu_init(void);
void cpu_reset(void);
void cpu_run(int cycles);            // run the 68k for about this many cycles
void cpu_set_irq(int level);
void cpu_break(void);                // make the running code return to the dispatcher soon
int  cpu_cycles_run(void);           // cycles executed in the current cpu_run call
extern int g_force_interp;
extern void (*g_unknown_hook)(uint32_t pc);
size_t cpu_state_size(void);
void cpu_state_save(uint8_t *b);
void cpu_state_load(const uint8_t *b);
uint32_t cpu_pc(void);

// z80
void z80g_init(void);
void z80g_reset(void);
void z80g_run(int cycles);
void z80g_irq(int on);
size_t z80g_state_size(void);
void z80g_state_save(uint8_t *b);
void z80g_state_load(const uint8_t *b);
uint32_t z80g_now(void);   // z80 cycles since frame start

// states
size_t md_state_size(void);
void md_state_save(uint8_t *buf);
int  md_state_load(const uint8_t *buf, size_t len);

#ifdef __cplusplus
}
#endif
