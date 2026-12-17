// 3DS frontend for the Mega Drive recompiled ports (Chase H.Q. II).
#include <3ds.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <dirent.h>
#include <sys/stat.h>
#include "md.h"
#include <opendsp.h>

#ifndef GAME_TITLE
#define GAME_TITLE "Chase H.Q. II"
#endif
#ifndef GAME_DIR
#define GAME_DIR "ChaseHQII"
#endif
#define BASE "sdmc:/3ds/" GAME_DIR
#define BASE_FS "/3ds/" GAME_DIR

extern const uint32_t g_rom_crc;
extern const uint8_t font_w, font_h;
extern const uint8_t font_a[95][9 * 16];

static int scale_mode = 0;      // 0 original (1:1), 1 wide (fills the screen)
static int sound_on = 1;
static int slot = 1;
static char status[64] = "";
static int status_timer;
static int menu_dirty = 1;
static int have_sound, g_opendsp;
static FILE *logf;

static void logmsg(const char *fmt, ...) {
    if (!logf) return;
    va_list ap; va_start(ap, fmt); vfprintf(logf, fmt, ap); va_end(ap);
    fputc('\n', logf); fflush(logf);
}

static uint32_t crc32_buf(const uint8_t *p, size_t n) {
    uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; i++) {
        c ^= p[i];
        for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1)));
    }
    return ~c;
}

// ------------------------------------------------------------------ ROM search (the ROM is never bundled)
static uint8_t *rombuf;
static size_t romlen;
static int try_rom(const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0x200 || n > 0x400000) { fclose(f); return 0; }
    uint8_t *b = malloc((size_t)n);
    if (!b) { fclose(f); return 0; }
    size_t got = fread(b, 1, (size_t)n, f);
    fclose(f);
    if (got != (size_t)n || crc32_buf(b, got) != g_rom_crc) { free(b); return 0; }
    rombuf = b; romlen = got;
    logmsg("rom: %s", path);
    return 1;
}
static int scan_dir(const char *dir) {
    DIR *d = opendir(dir);
    if (!d) return 0;
    struct dirent *e;
    char path[512];
    int ok = 0;
    while (!ok && (e = readdir(d))) {
        size_t l = strlen(e->d_name);
        if (l < 3) continue;
        const char *x = strrchr(e->d_name, '.');
        if (!x || (strcasecmp(x, ".md") && strcasecmp(x, ".bin") && strcasecmp(x, ".gen"))) continue;
        snprintf(path, sizeof path, "%s/%s", dir, e->d_name);
        ok = try_rom(path);
    }
    closedir(d);
    return ok;
}
static int find_rom(void) {
    const char *dirs[] = { BASE, "sdmc:/roms/genesis", "sdmc:/roms/megadrive", "sdmc:/roms/md", "sdmc:/roms/Genesis",
                           "sdmc:/roms/gen", "sdmc:/roms", "sdmc:/genesis", "sdmc:/3ds", "sdmc:" };
    for (unsigned i = 0; i < sizeof dirs / sizeof *dirs; i++) if (scan_dir(dirs[i])) return 1;
    return 0;
}

// ------------------------------------------------------------------ bottom screen drawing (RGB565)
static uint16_t *bfb;
static inline void bpix(int x, int y, uint16_t c) { if ((unsigned)x < 320 && (unsigned)y < 240) bfb[x * 240 + (239 - y)] = c; }
static void bfill(int x0, int y0, int w, int h, uint16_t c) {
    for (int x = x0; x < x0 + w; x++) for (int y = y0; y < y0 + h; y++) bpix(x, y, c);
}
static inline uint16_t rgb(int r, int g, int b) { return (uint16_t)(((r >> 3) << 11) | ((g >> 2) << 5) | (b >> 3)); }
static inline uint16_t blend(uint16_t bg, uint16_t fg, int a) {
    int r = ((bg >> 11) * (255 - a) + (fg >> 11) * a) / 255;
    int g = (((bg >> 5) & 63) * (255 - a) + ((fg >> 5) & 63) * a) / 255;
    int b = ((bg & 31) * (255 - a) + (fg & 31) * a) / 255;
    return (uint16_t)((r << 11) | (g << 5) | b);
}
static void btext(int x, int y, const char *s, uint16_t fg, uint16_t bg) {
    for (; *s; s++, x += font_w) {
        int c = (unsigned char)*s; if (c < 32 || c > 126) c = '?';
        const uint8_t *g = font_a[c - 32];
        for (int yy = 0; yy < font_h; yy++) for (int xx = 0; xx < font_w; xx++) {
            int a = g[yy * font_w + xx];
            if (a) bpix(x + xx, y + yy, blend(bg, fg, a));
        }
    }
}
static void btext_c(int cx, int y, const char *s, uint16_t fg, uint16_t bg) {
    btext(cx - (int)strlen(s) * font_w / 2, y, s, fg, bg);
}

// ------------------------------------------------------------------ menu
#define NBTN 6
static const int BX = 12, BW = 296, BH = 26, BY0 = 34, BSTEP = 30;
static const char *scale_names[2] = { "Original", "Wide" };
static int pressed_btn = -1;

static void draw_button(int i, const char *label, int hl) {
    int y = BY0 + i * BSTEP;
    uint16_t bg = hl ? rgb(150, 40, 40) : rgb(70, 22, 26);
    bfill(BX, y, BW, BH, bg);
    bfill(BX, y, BW, 1, rgb(230, 120, 110));
    bfill(BX, y + BH - 1, BW, 1, rgb(30, 8, 10));
    btext_c(BX + BW / 2, y + 5, label, rgb(255, 255, 255), bg);
}
static void draw_menu(void) {
    bfb = (uint16_t *)gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL);
    for (int y = 0; y < 240; y++) { uint16_t c = rgb(24 + y / 12, 10, 14 + y / 10); for (int x = 0; x < 320; x++) bpix(x, y, c); }
    btext_c(160, 8, GAME_TITLE, rgb(255, 214, 90), rgb(24, 10, 14));
    char buf[64];
    snprintf(buf, sizeof buf, "<   State slot %d   >", slot);
    draw_button(0, buf, pressed_btn == 0);
    draw_button(1, "Save state", pressed_btn == 1);
    draw_button(2, "Load state", pressed_btn == 2);
    snprintf(buf, sizeof buf, "Screen: %s", scale_names[scale_mode]);
    draw_button(3, buf, pressed_btn == 3);
    snprintf(buf, sizeof buf, "Sound: %s", have_sound ? (sound_on ? "On" : "Off") : "Unavailable");
    draw_button(4, buf, pressed_btn == 4);
    draw_button(5, "Reset game", pressed_btn == 5);
    uint16_t sb = rgb(24 + 218 / 12, 10, 14 + 218 / 10);
    if (status[0]) btext_c(160, 218, status, rgb(140, 255, 160), sb);
    else btext_c(160, 218, "B gas  A/R turbo  Y/L brake", rgb(200, 180, 190), sb);
    menu_dirty = 0;
}
static void set_status(const char *s) {
    snprintf(status, sizeof status, "%s", s);
    status_timer = 180; menu_dirty = 1;
    logmsg("status: %s", s);
}

// ------------------------------------------------------------------ settings
static void save_settings(void) {
    FILE *f = fopen(BASE "/settings.ini", "w");
    if (!f) return;
    fprintf(f, "scale=%d\nsound=%d\nslot=%d\n", scale_mode, sound_on, slot);
    fclose(f);
}
static void load_settings(void) {
    FILE *f = fopen(BASE "/settings.ini", "r");
    if (!f) return;
    char line[64];
    while (fgets(line, sizeof line, f)) {
        int v;
        if (sscanf(line, "scale=%d", &v) == 1 && v >= 0 && v < 2) scale_mode = v;
        if (sscanf(line, "sound=%d", &v) == 1) sound_on = !!v;
        if (sscanf(line, "slot=%d", &v) == 1 && v >= 1 && v <= 3) slot = v;
    }
    fclose(f);
}

// ------------------------------------------------------------------ save states
// Written through the FS service directly with FS_WRITE_FLUSH, to a temp file that is
// then renamed over the slot, so a state survives power-off and a half-written file
// never replaces a good one.
static void audio_wait_idle(void);

static int fs_write_file(const char *path, const char *tmp, const void *data, u32 size) {
    FS_Archive sd;
    if (R_FAILED(FSUSER_OpenArchive(&sd, ARCHIVE_SDMC, fsMakePath(PATH_EMPTY, "")))) return -1;
    FSUSER_CreateDirectory(sd, fsMakePath(PATH_ASCII, BASE_FS), 0);
    FSUSER_CreateDirectory(sd, fsMakePath(PATH_ASCII, BASE_FS "/states"), 0);
    FSUSER_DeleteFile(sd, fsMakePath(PATH_ASCII, tmp));
    Handle fh;
    int ok = 0;
    if (R_SUCCEEDED(FSUSER_OpenFile(&fh, sd, fsMakePath(PATH_ASCII, tmp), FS_OPEN_WRITE | FS_OPEN_CREATE, 0))) {
        u32 wrote = 0;
        FSFILE_SetSize(fh, size);
        if (R_SUCCEEDED(FSFILE_Write(fh, &wrote, 0, data, size, FS_WRITE_FLUSH)) && wrote == size &&
            R_SUCCEEDED(FSFILE_Flush(fh))) ok = 1;
        FSFILE_Close(fh);
    }
    if (ok) {
        FSUSER_DeleteFile(sd, fsMakePath(PATH_ASCII, path));
        ok = R_SUCCEEDED(FSUSER_RenameFile(sd, fsMakePath(PATH_ASCII, tmp), sd, fsMakePath(PATH_ASCII, path)));
    }
    FSUSER_CloseArchive(sd);
    return ok ? 0 : -1;
}

static void do_save(void) {
    audio_wait_idle();
    size_t n = md_state_size();
    uint8_t *b = malloc(n + 4);
    if (!b) { set_status("Save failed (memory)"); return; }
    memcpy(b, &g_rom_crc, 4);
    md_state_save(b + 4);
    char p[96], t[96];
    snprintf(p, sizeof p, BASE_FS "/states/slot%d.state", slot);
    snprintf(t, sizeof t, BASE_FS "/states/slot%d.tmp", slot);
    int ok = fs_write_file(p, t, b, (u32)(n + 4)) == 0;
    free(b);
    char m[64]; snprintf(m, sizeof m, ok ? "Saved slot %d" : "Save failed (slot %d)", slot);
    set_status(m);
}
static void do_load(void) {
    char p[128]; snprintf(p, sizeof p, BASE "/states/slot%d.state", slot);
    FILE *f = fopen(p, "rb");
    char m[64];
    if (!f) { snprintf(m, sizeof m, "Slot %d is empty", slot); set_status(m); return; }
    size_t n = md_state_size();
    uint8_t *b = malloc(n + 4);
    size_t got = b ? fread(b, 1, n + 4, f) : 0;
    fclose(f);
    uint32_t crc = 0; if (b && got >= 4) memcpy(&crc, b, 4);
    audio_wait_idle();
    int ok = b && got == n + 4 && crc == g_rom_crc && md_state_load(b + 4, n) == 0;
    free(b);
    snprintf(m, sizeof m, ok ? "Loaded slot %d" : "Slot %d is from another build", slot);
    set_status(m);
}

// ------------------------------------------------------------------ top screen
static int xsrc[400], ysrc[240];
static int cur_w = -1, cur_mode = -1;
static void setup_scale(int w) {
    cur_w = w; cur_mode = scale_mode;
    int x0 = (320 - w) / 2;
    if (scale_mode == 0) {
        int xoff = (400 - w) / 2;
        for (int x = 0; x < 400; x++) xsrc[x] = (x >= xoff && x < xoff + w) ? x0 + (x - xoff) : -1;
        for (int y = 0; y < 240; y++) ysrc[y] = (y >= 8 && y < 232) ? y - 8 : -1;
    } else {
        for (int x = 0; x < 400; x++) xsrc[x] = x0 + x * w / 400;
        for (int y = 0; y < 240; y++) ysrc[y] = y * 224 / 240;
    }
}
static void blit_top(void) {
    if (g_fb_width != cur_w || scale_mode != cur_mode) setup_scale(g_fb_width);
    uint16_t *fb = (uint16_t *)gfxGetFramebuffer(GFX_TOP, GFX_LEFT, NULL, NULL);
    if (scale_mode == 0) {
        // 1:1: each screen column is a source column, rows 8..231 hold source rows 0..223
        for (int x = 0; x < 400; x++) {
            uint16_t *col = fb + x * 240;
            int sx = xsrc[x];
            if (sx < 0) { memset(col, 0, 480); continue; }
            memset(col, 0, 16);                    // bottom 8 rows (y 232..239)
            memset(col + 232, 0, 16);              // top 8 rows (y 0..7)
            const uint16_t *src = &g_fb[223][sx];
            uint16_t *d = col + 8;                 // fb row 8 from the bottom = source row 223
            for (int i = 0; i < 224; i++) { d[i] = *src; src -= 320; }
        }
        return;
    }
    for (int x = 0; x < 400; x++) {
        uint16_t *col = fb + x * 240 + 239;
        int sx = xsrc[x];
        for (int y = 0; y < 240; y++) col[-y] = g_fb[ysrc[y]][sx];
    }
}

// ------------------------------------------------------------------ audio (2nd core on New 3DS)
#define NBUF 6
#define BUFSMP 1024
static ndspWaveBuf wbuf[NBUF];
static int16_t *abuf;
static int wnext;
static Thread athread;
static LightEvent aev, aidle;
static volatile int athread_quit, athread_busy;
static int threaded_audio;

static void audio_feed(void) {
    if (!have_sound) { int16_t tmp[BUFSMP * 2]; while (audio_take(tmp, BUFSMP) > 0) {} return; }
    for (;;) {
        int queued = 0;
        for (int i = 0; i < NBUF; i++) if (wbuf[i].status == NDSP_WBUF_QUEUED || wbuf[i].status == NDSP_WBUF_PLAYING) queued++;
        ndspWaveBuf *w = &wbuf[wnext];
        if (w->status != NDSP_WBUF_DONE && w->status != NDSP_WBUF_FREE) return;
        if (audio_queued() < 256) return;
        if (queued >= NBUF - 1) { int16_t tmp[BUFSMP * 2]; audio_take(tmp, audio_queued() - BUFSMP > 0 ? audio_queued() - BUFSMP : 0); return; }
        int16_t *d = abuf + wnext * BUFSMP * 2;
        int n = audio_take(d, BUFSMP);
        for (int i = 0; i < n * 2; i++) { int v = d[i] * 3 / 2; d[i] = (int16_t)(v > 32767 ? 32767 : v < -32768 ? -32768 : v); }
        if (!sound_on) memset(d, 0, (size_t)n * 4);
        w->nsamples = (u32)n;
        DSP_FlushDataCache(d, (u32)n * 4);
        ndspChnWaveBufAdd(0, w);
        wnext = (wnext + 1) % NBUF;
    }
}
static void audio_thread_fn(void *arg) {
    (void)arg;
    while (!athread_quit) {
        LightEvent_Wait(&aev);
        if (athread_quit) break;
        audio_worker_run();
        audio_feed();
        __atomic_store_n(&athread_busy, 0, __ATOMIC_RELEASE);
        LightEvent_Signal(&aidle);
    }
}
void audio_kick(void) {
    if (threaded_audio) {
        while (__atomic_load_n(&athread_busy, __ATOMIC_ACQUIRE)) LightEvent_Wait(&aidle);   // previous frame still rendering
        __atomic_store_n(&athread_busy, 1, __ATOMIC_RELEASE);
        LightEvent_Signal(&aev);
    } else {
        audio_worker_run();
        audio_feed();
    }
}
static void audio_wait_idle(void) {
    if (threaded_audio) while (__atomic_load_n(&athread_busy, __ATOMIC_ACQUIRE)) LightEvent_Wait(&aidle);
}
static void audio_init(void) {
    Result rc = opendspInit();
    if (R_SUCCEEDED(rc)) { g_opendsp = 1; logmsg("audio: OpenDSP"); }
    else {
        logmsg("opendspInit failed %08lX, trying dspfirm.cdc", (unsigned long)rc);
        ndspUseComponent(NULL, 0, 0xFF, 0xFF);
        rc = ndspInit();
        if (R_FAILED(rc)) { logmsg("ndspInit failed %08lX", (unsigned long)rc); have_sound = 0; }
        else logmsg("audio: dspfirm.cdc");
    }
    have_sound = R_SUCCEEDED(rc);
    if (have_sound) {
        ndspSetOutputMode(NDSP_OUTPUT_STEREO);
        ndspChnReset(0);
        ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
        ndspChnSetRate(0, (float)YM_RATE * 59.83f / 59.92f);
        ndspChnSetFormat(0, NDSP_FORMAT_STEREO_PCM16);
        float mix[12] = { 1.0f, 1.0f };
        ndspChnSetMix(0, mix);
        abuf = linearAlloc(NBUF * BUFSMP * 4);
        memset(wbuf, 0, sizeof wbuf);
        for (int i = 0; i < NBUF; i++) { wbuf[i].data_vaddr = abuf + i * BUFSMP * 2; wbuf[i].status = NDSP_WBUF_DONE; }
    }
    // FM synthesis runs on core 2 (New 3DS). If that fails, it runs inline.
    LightEvent_Init(&aev, RESET_ONESHOT);
    LightEvent_Init(&aidle, RESET_ONESHOT);
    s32 prio = 0x30;
    svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
    athread = threadCreate(audio_thread_fn, NULL, 64 * 1024, prio - 1, 2, false);
    threaded_audio = athread != NULL;
    logmsg("audio thread on core 2: %d", threaded_audio);
}

// ------------------------------------------------------------------ autotest (PC/emulator rig only; inert without AUTOTEST.TXT)
static int at_n, at_i, at_frame[256], at_val[256];
static char at_cmd[256][16];
static void autotest_load(void) {
    FILE *f = fopen(BASE "/AUTOTEST.TXT", "r");
    if (!f) return;
    char cmd[16]; int fr, v;
    while (at_n < 256 && fscanf(f, "%d %15s %x", &fr, cmd, &v) == 3) {
        at_frame[at_n] = fr; at_val[at_n] = v; snprintf(at_cmd[at_n], 16, "%s", cmd); at_n++;
    }
    fclose(f);
    logmsg("autotest: %d steps", at_n);
}

static void error_screen(const char *l1, const char *l2, const char *l3) {
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & (KEY_START | KEY_B)) break;
        bfb = (uint16_t *)gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, NULL, NULL);
        bfill(0, 0, 320, 240, rgb(24, 10, 14));
        btext_c(160, 20, GAME_TITLE, rgb(255, 214, 90), rgb(24, 10, 14));
        btext(8, 70, l1, rgb(255, 255, 255), rgb(24, 10, 14));
        btext(8, 92, l2, rgb(255, 255, 255), rgb(24, 10, 14));
        btext(8, 114, l3, rgb(255, 255, 255), rgb(24, 10, 14));
        btext(8, 200, "Press START to exit.", rgb(200, 180, 190), rgb(24, 10, 14));
        gfxFlushBuffers(); gfxSwapBuffers(); gspWaitForVBlank();
    }
}

int main(void) {
    osSetSpeedupEnable(true);
    gfxInit(GSP_RGB565_OES, GSP_RGB565_OES, false);
    gfxSetDoubleBuffering(GFX_BOTTOM, false);
    mkdir("sdmc:/3ds", 0777); mkdir(BASE, 0777); mkdir(BASE "/states", 0777);
    logf = fopen(BASE "/log.txt", "w");
    logmsg("%s start", GAME_TITLE);
    if (!find_rom()) {
        logmsg("rom not found");
        error_screen("Game ROM not found. Put your", "Chase H.Q. II (USA) .md/.bin in", "sdmc:/3ds/" GAME_DIR "/");
        gfxExit(); return 0;
    }
    if (md_load(rombuf, romlen)) { error_screen("ROM could not be loaded.", "", ""); gfxExit(); return 0; }
    free(rombuf);
    load_settings();
    audio_init();
    autotest_load();
    md_reset();
    int frame = 0, touch_down = 0, skip_next = 0, at_pad = 0;
    u64 tprev = svcGetSystemTick();
    while (aptMainLoop()) {
        hidScanInput();
        u32 kh = hidKeysHeld();
        uint8_t pad = 0;
        if (kh & (KEY_UP | KEY_CPAD_UP)) pad |= PAD_UP;
        if (kh & (KEY_DOWN | KEY_CPAD_DOWN)) pad |= PAD_DOWN;
        if (kh & (KEY_LEFT | KEY_CPAD_LEFT)) pad |= PAD_LEFT;
        if (kh & (KEY_RIGHT | KEY_CPAD_RIGHT)) pad |= PAD_RIGHT;
        if (kh & KEY_B) pad |= PAD_B;             // gas
        if (kh & (KEY_A | KEY_R)) pad |= PAD_C;
        if (kh & (KEY_Y | KEY_L)) pad |= PAD_A;
        if (kh & KEY_X) pad |= PAD_C;
        if (kh & KEY_START) pad |= PAD_START;
        if ((pad & 3) == 3) pad &= ~3;
        if ((pad & 12) == 12) pad &= ~12;
        int action = -1;
        while (at_i < at_n && at_frame[at_i] <= frame) {
            const char *c = at_cmd[at_i];
            if (!strcmp(c, "PAD")) at_pad = at_val[at_i];
            else if (!strcmp(c, "SAVE")) { slot = at_val[at_i]; action = 1; }
            else if (!strcmp(c, "LOAD")) { slot = at_val[at_i]; action = 2; }
            else if (!strcmp(c, "SCALE")) { scale_mode = at_val[at_i] & 1; menu_dirty = 1; }
            else if (!strcmp(c, "QUIT")) goto quit;
            at_i++;
        }
        if (at_n) pad |= (uint8_t)at_pad;
        S.pad[0] = pad;
        if (kh & KEY_TOUCH) {
            touchPosition t; hidTouchRead(&t);
            if (!touch_down) {
                touch_down = 1;
                for (int i = 0; i < NBTN; i++) {
                    int y = BY0 + i * BSTEP;
                    if (t.px >= BX && t.px < BX + BW && t.py >= y && t.py < y + BH) {
                        pressed_btn = i; menu_dirty = 1;
                        if (i == 0) { slot = (t.px < BX + BW / 2) ? (slot == 1 ? 3 : slot - 1) : (slot == 3 ? 1 : slot + 1); save_settings(); }
                        else action = i;
                    }
                }
            }
        } else if (touch_down) { touch_down = 0; pressed_btn = -1; menu_dirty = 1; }
        switch (action) {
        case 1: do_save(); break;
        case 2: do_load(); break;
        case 3: scale_mode ^= 1; save_settings(); menu_dirty = 1; break;
        case 4: if (have_sound) { sound_on = !sound_on; save_settings(); } menu_dirty = 1; break;
        case 5: audio_wait_idle(); md_reset(); set_status("Game reset"); break;
        }
        // automatic frameskip: never two skipped frames in a row
        g_skip_render = skip_next;
        md_run_frame();
        u64 tnow = svcGetSystemTick();
        double ms = (double)(tnow - tprev) / (SYSCLOCK_ARM11 / 1000.0);
        if (!g_skip_render) blit_top();
        skip_next = !g_skip_render && ms > 15.5;
        if (status_timer && --status_timer == 0) { status[0] = 0; menu_dirty = 1; }
        if (menu_dirty) draw_menu();
        gfxFlushBuffers();
        // A skipped frame keeps showing the last drawn picture: do not swap, or the older
        // back buffer (two frames old) would flash up and the picture would jump back.
        if (!g_skip_render) gfxSwapBuffers();
        gspWaitForVBlank();
        tprev = svcGetSystemTick();
        if ((frame % 600) == 0) { static u64 t0; u64 t = osGetTime(); logmsg("frame %d pc=%06lX emu %.1f ms, fps %.1f", frame, (unsigned long)cpu_pc(), ms, t0 ? 600000.0 / (double)(t - t0) : 0.0); t0 = t; }
        frame++;
    }
quit:
    logmsg("exit");
    if (threaded_audio) { athread_quit = 1; LightEvent_Signal(&aev); threadJoin(athread, U64_MAX); threadFree(athread); }
    if (have_sound) { if (g_opendsp) opendspExit(); else ndspExit(); }
    if (logf) fclose(logf);
    gfxExit();
    return 0;
}
