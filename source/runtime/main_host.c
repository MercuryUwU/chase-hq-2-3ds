// Host (PC) test runner: runs N frames headless, writes screenshots, audio and hashes.
// usage: host ROM frames [-i] [-shot f,f,..] [-pad frame:hex ...] [-prof out.txt] [-wav out.wav] [-save f] [-load f]
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include "md.h"

static uint32_t crc32_buf(const void *pv, size_t n) {
    const uint8_t *p = pv; uint32_t c = 0xffffffffu;
    for (size_t i = 0; i < n; i++) { c ^= p[i]; for (int k = 0; k < 8; k++) c = (c >> 1) ^ (0xedb88320u & (0u - (c & 1))); }
    return ~c;
}
void audio_kick(void) { audio_worker_run(); }
static uint8_t *seen;
static FILE *proff;
static void hook(uint32_t pc) {
    if (!seen[pc >> 1]) { seen[pc >> 1] = 1; if (proff) fprintf(proff, "%06X\n", pc); }
}
static void shot(const char *name) {
    FILE *f = fopen(name, "wb");
    fprintf(f, "P6 320 224 255\n");
    for (int y = 0; y < 224; y++) for (int x = 0; x < 320; x++) {
        uint16_t c = g_fb[y][x];
        fputc((c >> 11) << 3, f); fputc(((c >> 5) & 63) << 2, f); fputc((c & 31) << 3, f);
    }
    fclose(f);
}
int main(int argc, char **argv) {
    FILE *f = fopen(argv[1], "rb");
    if (!f) { perror("rom"); return 1; }
    static uint8_t rom[0x400000];
    size_t n = fread(rom, 1, sizeof rom, f); fclose(f);
    int frames = atoi(argv[2]);
    int shots[256], nshots = 0, padf[256], padv[256], npad = 0, savef = -1, loadf = -1;
    const char *wav = NULL;
    for (int i = 3; i < argc; i++) {
        if (!strcmp(argv[i], "-i")) g_force_interp = 1;
        else if (!strcmp(argv[i], "-shot")) { char *s = argv[++i]; while (*s) { shots[nshots++] = (int)strtol(s, &s, 10); if (*s == ',') s++; } }
        else if (!strcmp(argv[i], "-pad")) { char *s = argv[++i]; padf[npad] = (int)strtol(s, &s, 10); padv[npad++] = (int)strtol(s + 1, NULL, 16); }
        else if (!strcmp(argv[i], "-prof")) proff = fopen(argv[++i], "w");
        else if (!strcmp(argv[i], "-wav")) wav = argv[++i];
        else if (!strcmp(argv[i], "-save")) savef = atoi(argv[++i]);
        else if (!strcmp(argv[i], "-load")) loadf = atoi(argv[++i]);
    }
    seen = calloc(0x200000, 1);
    if (proff || getenv("PROF")) g_unknown_hook = hook;
    if (md_load(rom, n)) { printf("load failed\n"); return 1; }
    md_reset();
    FILE *wf = wav ? fopen(wav, "wb") : NULL;
    if (wf) fseek(wf, 44, SEEK_SET);
    long total = 0;
    uint8_t *state = NULL;
    clock_t t0 = clock();
    int pi = 0;
    for (int fr = 0; fr < frames; fr++) {
        while (pi < npad && padf[pi] <= fr) { S.pad[0] = (uint8_t)padv[pi]; pi++; }
        md_run_frame();
        int16_t buf[4096];
        int k;
        while ((k = audio_take(buf, 2048)) > 0) { if (wf) fwrite(buf, 4, (size_t)k, wf); total += k; }
        uint32_t h = 0;
        int dohash = (fr % 60) == 0 || fr == frames - 1 || fr == savef;
        if (dohash) h = crc32_buf(S.ram, sizeof S.ram) ^ crc32_buf(V.vram, sizeof V.vram) ^ crc32_buf(g_fb, sizeof g_fb);
        if (dohash) printf("frame %d hash %08X pc %06X\n", fr, h, cpu_pc());
        if (getenv("DUMPREG") && fr == atoi(getenv("DUMPREG"))) { for (int r = 0; r < 24; r++) printf("R%d=%02X ", r, V.reg[r]); printf("\nvsram:"); for (int i = 0; i < 40; i++) printf(" %X", V.vsram[i]); printf("\n"); }
        for (int s = 0; s < nshots; s++) if (shots[s] == fr) { char nm[64]; snprintf(nm, sizeof nm, "shot%05d.ppm", fr); shot(nm); }
        if (fr == savef) { state = malloc(md_state_size()); md_state_save(state); printf("saved at %d hash %08X\n", fr, h);
            FILE *sf = fopen("state.bin", "wb"); fwrite(state, 1, md_state_size(), sf); fclose(sf); }
        if (fr == 0 && getenv("LOADFILE")) { FILE *sf = fopen(getenv("LOADFILE"), "rb"); uint8_t *b = malloc(md_state_size()); fread(b, 1, md_state_size(), sf); fclose(sf); printf("loadfile: %d\n", md_state_load(b, md_state_size())); }
        if (fr == loadf && state) { printf("load: %d\n", md_state_load(state, md_state_size())); }
    }
    double secs = (double)(clock() - t0) / CLOCKS_PER_SEC;
    printf("%d frames in %.2fs (%.0f fps), audio pairs %ld\n", frames, secs, frames / secs, total);
    if (wf) {
        uint32_t data = (uint32_t)total * 4;
        uint8_t h[44]; memcpy(h, "RIFF", 4); uint32_t v = 36 + data; memcpy(h + 4, &v, 4); memcpy(h + 8, "WAVEfmt ", 8);
        v = 16; memcpy(h + 16, &v, 4); uint16_t s = 1; memcpy(h + 20, &s, 2); s = 2; memcpy(h + 22, &s, 2);
        v = YM_RATE; memcpy(h + 24, &v, 4); v = YM_RATE * 4; memcpy(h + 28, &v, 4); s = 4; memcpy(h + 32, &s, 2); s = 16; memcpy(h + 34, &s, 2);
        memcpy(h + 36, "data", 4); memcpy(h + 40, &data, 4);
        fseek(wf, 0, SEEK_SET); fwrite(h, 1, 44, wf); fclose(wf);
    }
    if (proff) fclose(proff);
    return 0;
}
