// YM2612 (ymfm) + SN76489 PSG, rendered in step with the emulated clock.
#include <vector>
#include <cstring>
#include "ymfm_opn.h"
#include "md.h"

extern "C" int g_z80_running;
extern "C" uint32_t g_frame_68k_cycles;
int g_audio_enabled = 1;

// ------------------------------------------------------------------ clock
// all audio time is in 68k clocks (= YM input clocks), absolute since power on
static uint64_t g_frame_base;     // absolute clock at the start of this frame
static uint64_t g_rendered;       // samples rendered so far (absolute)

static uint64_t now_clk(void) {
    uint64_t t;
    if (g_z80_running) t = (uint64_t)z80g_now() * 15 / 7;
    else t = md_now_68k();
    return g_frame_base + t;
}

// ------------------------------------------------------------------ YM2612
// ystat: lives on the emulation thread, gets every write, runs the timers and answers status reads.
// ygen : lives on the audio thread (2nd core on New 3DS), gets the same writes from a time-stamped
//        log and produces the samples.
class YmIf : public ymfm::ymfm_interface {
public:
    int64_t deadline[2] = { -1, -1 };   // absolute clocks
    uint64_t clk = 0;
    void ymfm_set_timer(uint32_t t, int32_t dur) override {
        deadline[t] = dur < 0 ? -1 : (int64_t)(clk + (uint64_t)dur);
    }
    void run_timers(uint64_t to) {
        for (;;) {
            int t = -1; int64_t best = 0;
            for (int i = 0; i < 2; i++)
                if (deadline[i] >= 0 && (uint64_t)deadline[i] <= to && (t < 0 || deadline[i] < best)) { t = i; best = deadline[i]; }
            if (t < 0) break;
            clk = (uint64_t)best;
            deadline[t] = -1;
            m_engine->engine_timer_expired((uint32_t)t);
        }
        if (to > clk) clk = to;
    }
};
class GenIf : public ymfm::ymfm_interface { };
static YmIf ymif;
static GenIf genif;
static ymfm::ym2612 *ystat, *ygen;

// ------------------------------------------------------------------ event log (emu thread -> audio thread)
struct Ev { uint32_t pos; uint8_t kind, val; };   // kind 0-3 ym port, 4 psg
#define EVN 65536
static Ev evq[EVN];
static volatile uint32_t ev_w, ev_commit, ev_r;
static volatile uint32_t commit_pos;              // render up to this sample (low 32 bits)
static uint32_t emu_pos(void) { return (uint32_t)(now_clk() / 144); }
static void ev_push(uint8_t kind, uint8_t val) {
    uint32_t w = ev_w;
    if (w - ev_r >= EVN - 1) return;   // audio thread far behind: drop (never on a normal run)
    evq[w % EVN].pos = emu_pos(); evq[w % EVN].kind = kind; evq[w % EVN].val = val;
    __atomic_store_n(&ev_w, w + 1, __ATOMIC_RELEASE);
}

// ------------------------------------------------------------------ PSG (audio thread)
static const int16_t psg_vol[16] = { 2800, 2224, 1767, 1403, 1115, 885, 703, 559, 444, 352, 280, 222, 177, 140, 111, 0 };
static PsgState P;
static void psg_reset_gen(void) {
    memset(&P, 0, sizeof P);
    for (int i = 0; i < 4; i++) P.vol[i] = 15;
    P.lfsr = 0x8000;
}
void psg_reset(void) { ev_push(5, 0); }
void psg_write(uint8_t v) { ev_push(4, v); }
static void psg_write_gen(uint8_t v) {
    if (v & 0x80) {
        P.latch = (v >> 4) & 7;
        int ch = P.latch >> 1;
        if (P.latch & 1) P.vol[ch] = v & 15;
        else if (ch < 3) P.tone[ch] = (uint16_t)((P.tone[ch] & 0x3F0) | (v & 15));
        else { P.noise = v & 7; P.lfsr = 0x8000; }
    } else {
        int ch = P.latch >> 1;
        if (P.latch & 1) P.vol[ch] = v & 15;
        else if (ch < 3) P.tone[ch] = (uint16_t)((P.tone[ch] & 15) | ((v & 0x3F) << 4));
        else { P.noise = v & 7; P.lfsr = 0x8000; }
    }
}
static inline int psg_sample(void) {
    P.frac += 42;                       // 223721.6 / 53267 = 4.2 PSG ticks per sample
    int ticks = (int)(P.frac / 10);
    P.frac %= 10;
    for (int t = 0; t < ticks; t++) {
        for (int c = 0; c < 3; c++) {
            if (P.cnt[c]) P.cnt[c]--;
            if (!P.cnt[c]) { P.cnt[c] = P.tone[c] ? P.tone[c] : 1; P.out[c] ^= 1; }
        }
        if (P.cnt[3]) P.cnt[3]--;
        if (!P.cnt[3]) {
            int r = P.noise & 3;
            P.cnt[3] = r == 0 ? 0x10 : r == 1 ? 0x20 : r == 2 ? 0x40 : (P.tone[2] ? P.tone[2] : 1);
            P.out[3] ^= 1;
            if (P.out[3]) {
                int fb = (P.noise & 4) ? (((P.lfsr) ^ (P.lfsr >> 3)) & 1) : (P.lfsr & 1);
                P.lfsr = (uint16_t)((P.lfsr >> 1) | (fb << 15));
            }
        }
    }
    int s = 0;
    for (int c = 0; c < 3; c++) if (P.out[c] || P.tone[c] < 2) s += psg_vol[P.vol[c]];
    if (P.lfsr & 1) s += psg_vol[P.vol[3]];
    return s;
}

// ------------------------------------------------------------------ output ring (audio thread -> frontend)
#define RING 16384
static int16_t ring[RING * 2];
static volatile uint32_t ring_w, ring_r;
static uint32_t gen_pos;   // next sample to generate (low 32 bits)

// audio thread: consume committed events and render up to commit_pos
extern "C" void audio_worker_run(void) {
    uint32_t target = __atomic_load_n(&commit_pos, __ATOMIC_ACQUIRE);
    uint32_t evend = __atomic_load_n(&ev_commit, __ATOMIC_ACQUIRE);
    ymfm::ym2612::output_data out;
    while ((int32_t)(target - gen_pos) > 0) {
        while (ev_r != evend && (int32_t)(evq[ev_r % EVN].pos - gen_pos) <= 0) {
            const Ev &e = evq[ev_r % EVN];
            if (e.kind < 4) ygen->write(e.kind, e.val);
            else if (e.kind == 4) psg_write_gen(e.val);
            else if (e.kind == 5) psg_reset_gen();
            else if (e.kind == 6) ygen->reset();
            __atomic_store_n(&ev_r, ev_r + 1, __ATOMIC_RELEASE);
        }
        ygen->generate(&out, 1);
        int p = g_audio_enabled ? psg_sample() : (psg_sample(), 0);
        int l = out.data[0] + p, r = out.data[1] + p;
        if (!g_audio_enabled) l = r = 0;
        if (l > 32767) l = 32767; if (l < -32768) l = -32768;
        if (r > 32767) r = 32767; if (r < -32768) r = -32768;
        uint32_t w = ring_w;
        if (w - ring_r < RING) {
            ring[(w % RING) * 2] = (int16_t)l;
            ring[(w % RING) * 2 + 1] = (int16_t)r;
            __atomic_store_n(&ring_w, w + 1, __ATOMIC_RELEASE);
        }
        gen_pos++;
    }
    // any events left at/before target are applied now
    while (ev_r != evend && (int32_t)(evq[ev_r % EVN].pos - gen_pos) <= 0) {
        const Ev &e = evq[ev_r % EVN];
        if (e.kind < 4) ygen->write(e.kind, e.val);
        else if (e.kind == 4) psg_write_gen(e.val);
        else if (e.kind == 5) psg_reset_gen();
        else if (e.kind == 6) ygen->reset();
        __atomic_store_n(&ev_r, ev_r + 1, __ATOMIC_RELEASE);
    }
}

extern "C" void audio_kick(void);   // platform: run audio_worker_run (now or on the audio thread)
extern "C" int audio_busy(void) {
    return __atomic_load_n(&ev_r, __ATOMIC_ACQUIRE) != __atomic_load_n(&ev_commit, __ATOMIC_ACQUIRE) ||
           (int32_t)(__atomic_load_n(&commit_pos, __ATOMIC_ACQUIRE) - gen_pos) > 0;
}

extern "C" void audio_sync(void) {
    uint64_t t = now_clk();
    ymif.run_timers(t > ymif.clk ? t : ymif.clk);
}

extern "C" void audio_frame_end(void) {
    g_frame_base += g_frame_68k_cycles;
    ymif.run_timers(g_frame_base);
    __atomic_store_n(&ev_commit, ev_w, __ATOMIC_RELEASE);
    __atomic_store_n(&commit_pos, (uint32_t)(g_frame_base / 144), __ATOMIC_RELEASE);
    audio_kick();
}

extern "C" int audio_take(int16_t *o, int max) {
    int n = 0;
    uint32_t w = __atomic_load_n(&ring_w, __ATOMIC_ACQUIRE);
    while (n < max && ring_r != w) {
        o[n * 2] = ring[(ring_r % RING) * 2];
        o[n * 2 + 1] = ring[(ring_r % RING) * 2 + 1];
        ring_r++; n++;
    }
    return n;
}
extern "C" int audio_queued(void) { return (int)(ring_w - ring_r); }

extern "C" void ym_init(void) {
    if (!ystat) { ystat = new ymfm::ym2612(ymif); ygen = new ymfm::ym2612(genif); }
    ystat->reset(); ygen->reset();
    psg_reset_gen();
}
extern "C" void ym_reset(void) { if (ystat) { ystat->reset(); ev_push(6, 0); } }
extern "C" void ym_write(int port, uint8_t v) {
    ystat->write((uint32_t)port, v);
    ev_push((uint8_t)port, v);
}
extern "C" uint8_t ym_read_status(void) {
    uint64_t t = now_clk();
    ymif.run_timers(t > ymif.clk ? t : ymif.clk);
    return ystat->read_status();
}

// ------------------------------------------------------------------ state (call only between frames, audio idle)
static std::vector<uint8_t> ymbuf;
#define YM_STATE_MAX 4096
extern "C" size_t ym_state_size(void) { return 2 * (YM_STATE_MAX + 4) + 64 + sizeof(PsgState); }
static void put_ym(uint8_t *b, ymfm::ym2612 *y) {
    ymfm::ymfm_saved_state st(ymbuf, true);
    y->save_restore(st);
    uint32_t n = (uint32_t)ymbuf.size();
    if (n > YM_STATE_MAX) n = 0;
    memcpy(b, &n, 4); memcpy(b + 4, ymbuf.data(), n);
}
static int get_ym(const uint8_t *b, ymfm::ym2612 *y) {
    uint32_t n; memcpy(&n, b, 4);
    if (n == 0 || n > YM_STATE_MAX) return -1;
    ymbuf.assign(b + 4, b + 4 + n);
    ymfm::ymfm_saved_state st(ymbuf, false);
    y->save_restore(st);
    return 0;
}
extern "C" void ym_state_save(uint8_t *b) {
    memset(b, 0, ym_state_size());
    put_ym(b, ystat);
    put_ym(b + YM_STATE_MAX + 4, ygen);
    uint8_t *e = b + 2 * (YM_STATE_MAX + 4);
    memcpy(e, &ymif.deadline[0], 8); memcpy(e + 8, &ymif.deadline[1], 8);
    memcpy(e + 16, &ymif.clk, 8); memcpy(e + 24, &g_frame_base, 8);
    memcpy(e + 64, &P, sizeof P);
}
extern "C" int ym_state_load(const uint8_t *b, size_t len) {
    if (len != ym_state_size()) return -1;
    if (get_ym(b, ystat) || get_ym(b + YM_STATE_MAX + 4, ygen)) return -1;
    const uint8_t *e = b + 2 * (YM_STATE_MAX + 4);
    memcpy(&ymif.deadline[0], e, 8); memcpy(&ymif.deadline[1], e + 8, 8);
    memcpy(&ymif.clk, e + 16, 8); memcpy(&g_frame_base, e + 24, 8);
    memcpy(&P, e + 64, sizeof P);
    // restart the streams at the loaded time
    ev_r = ev_w = ev_commit = 0;
    gen_pos = commit_pos = (uint32_t)(g_frame_base / 144);
    return 0;
}
