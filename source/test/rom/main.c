typedef unsigned char u8; typedef unsigned short u16; typedef unsigned int u32; typedef short s16; typedef int s32;
#define VDP_DATA (*(volatile u16*)0xC00000)
#define VDP_CTRL (*(volatile u16*)0xC00004)
#define VDP_CTRL32 (*(volatile u32*)0xC00004)
#define PSG (*(volatile u8*)0xC00011)
#define Z80RAM ((volatile u8*)0xA00000)
#define Z80BUSREQ (*(volatile u16*)0xA11100)
#define Z80RESET (*(volatile u16*)0xA11200)
#define PAD1 (*(volatile u8*)0xA10003)
#define PADC1 (*(volatile u8*)0xA10009)
void set_sr(u16); void wait_stop(void);
static void vreg(int r, int v){ VDP_CTRL = 0x8000 | (r<<8) | (v & 0xFF); }
static void vram_addr(u16 a){ VDP_CTRL32 = 0x40000000 | ((a & 0x3FFF)<<16) | (a>>14); }
static void cram_addr(u16 a){ VDP_CTRL32 = 0xC0000000 | ((a & 0x3FFF)<<16) | (a>>14); }
static void vsram_addr(u16 a){ VDP_CTRL32 = 0x40000010 | ((a & 0x3FFF)<<16) | (a>>14); }
volatile u32 frames; volatile u16 hline; volatile u8 pad;
u16 tiles[16*16];   /* 16 tiles in RAM, DMA'd */
static const s16 sintab[64] = {0,3,6,9,12,15,17,20,22,24,26,28,29,30,31,31,32,31,31,30,29,28,26,24,22,20,17,15,12,9,6,3,0,-3,-6,-9,-12,-15,-17,-20,-22,-24,-26,-28,-29,-30,-31,-31,-32,-31,-31,-30,-29,-28,-26,-24,-22,-20,-17,-15,-12,-9,-6,-3};
static const u16 pal[16] = {0x000,0x00E,0x0E0,0xE00,0x0EE,0xEE0,0xE0E,0xEEE,0x444,0x008,0x080,0x800,0x088,0x880,0x808,0x888};
static const u8 z80prog[] = {
 /* 0000: */ 0xF3,            /* di */
 0x31,0x00,0x20,                /* ld sp,2000h */
 /* ym: key on a tone on ch1 */
 0x21,0x00,0x40,                /* ld hl,4000h */
 0x11,0x40,0x00,                /* table ptr: ld de,0040h */
 /* loop: ld a,(de); cp ffh; jr z,done; ld (hl),a; inc de; wait; ld a,(de); ld (4001h),a; inc de; jr loop */
 0x1A, 0xFE,0xFF, 0x28,0x0C, 0x77, 0x13, 0x00, 0x1A, 0x32,0x01,0x40, 0x13, 0x18,0xF1,
 /* done: count up at 1FF0 forever, and poll ym status into 1FF2 */
 0x21,0xF0,0x1F, 0x34, 0x3A,0x00,0x40, 0x32,0xF2,0x1F, 0x18,0xF6
};
static const u8 ymtab[] = {
 0x22,0x00, 0x27,0x00, 0x28,0x00, 0x2B,0x00,
 0x30,0x71, 0x34,0x0D, 0x38,0x33, 0x3C,0x01,
 0x40,0x23, 0x44,0x2D, 0x48,0x26, 0x4C,0x00,
 0x50,0x5F, 0x54,0x99, 0x58,0x5F, 0x5C,0x94,
 0x60,0x05, 0x64,0x05, 0x68,0x05, 0x6C,0x07,
 0x70,0x02, 0x74,0x02, 0x78,0x02, 0x7C,0x02,
 0x80,0x11, 0x84,0x11, 0x88,0x11, 0x8C,0xA6,
 0xB0,0x32, 0xB4,0xC0, 0xA4,0x22, 0xA0,0x69,
 0x24,0x40, 0x25,0x01, 0x27,0x15,
 0x28,0xF0, 0xFF };
void hint(void){ hline++; cram_addr(0); VDP_DATA = (hline*0x22) & 0xEEE; }
static void (*const effects[3])(void);
static void eff0(void){ PSG = 0x80 | 0x0E; PSG = 0x10; PSG = 0x90 | 4; }
static void eff1(void){ PSG = 0x9F; }
static void eff2(void){ PSG = 0x80 | 0x05; PSG = 0x08; PSG = 0x90 | 8; }
static void (*const effects[3])(void) = { eff0, eff1, eff2 };
void vint(void){
  u32 f = ++frames; hline = 0;
  /* line scroll table at 0xDC00: wave on plane A */
  vram_addr(0xDC00);
  for (int y=0;y<224;y++){ VDP_DATA = sintab[(y+f)&63]; VDP_DATA = -(s16)(f>>1); }
  /* vscroll */
  vsram_addr(0); VDP_DATA = 0; VDP_DATA = (u16)(f>>1);
  /* sprites */
  vram_addr(0xD800);
  for (int i=0;i<8;i++){
    s16 x = 128 + 32 + i*34 + sintab[(f*2+i*8)&63];
    s16 y = 128 + 100 + sintab[(f+i*8+16)&63];
    VDP_DATA = y; VDP_DATA = (0x5<<8) | (i<7 ? i+1 : 0); VDP_DATA = 0x8000 | (i&3)<<13 | 1; VDP_DATA = x;
  }
  PADC1 = 0x40; PAD1 = 0x40; u8 a = PAD1; PAD1 = 0; u8 b = PAD1; PAD1 = 0x40;
  pad = ~((a & 0x3F) | ((b & 0x30) << 2));
  if ((f & 63) == 0) effects[((f>>6)&3)==3?1:((f>>6)&3)]();
}
static u32 divtest(u32 a, u16 b){ u32 r=a; __asm__("divu %1,%0" : "+d"(r) : "d"(b)); return (r & 0xFFFF) + (r >> 16); }
int main(void){
  vreg(0,0x14); vreg(1,0x74); vreg(2,0xC000>>10); vreg(3,0xB000>>10); vreg(4,0xE000>>13);
  vreg(5,0xD800>>9); vreg(7,0x00); vreg(10,8); vreg(11,0x03); vreg(12,0x81); vreg(13,0xDC00>>10);
  vreg(15,2); vreg(16,0x01); vreg(17,0x00); vreg(18,0x00);
  cram_addr(0); for(int p=0;p<4;p++) for(int i=0;i<16;i++) VDP_DATA = (p==0||i==0)? pal[i] : ((pal[i] + p*0x222) & 0xEEE);
  /* build 16 tiles in RAM: tile t = pattern with color t */
  for (int t=0;t<16;t++) for(int r=0;r<8;r++){
    u32 row;
    if (t==0) row = 0;
    else if (t < 8) row = (r&1) ? 0x0F0F0F0F : 0xF0F0F0F0;
    else row = 0x11111111u * (u32)((t + r) & 15);
    if (t >= 1 && t < 8) row = (row & 0xF0F0F0F0 ? (row & 0xF0F0F0F0) : 0) / 0xF * t + (row & 0x0F0F0F0F) / 0xF * ((t+3)&15);
    tiles[t*16 + r*2] = row >> 16; tiles[t*16 + r*2 + 1] = row;
  }
  /* DMA tiles to VRAM 0 */
  u32 src = (u32)tiles >> 1;
  vreg(19, 128 & 0xFF); vreg(20, 128 >> 8);
  vreg(21, src & 0xFF); vreg(22, (src>>8)&0xFF); vreg(23, (src>>16)&0x7F);
  VDP_CTRL32 = 0x40000080;   /* VRAM write 0 + DMA */
  /* plane A (64x32) at C000: checker of tiles 1..7 */
  vram_addr(0xC000);
  for (int y=0;y<32;y++) for(int x=0;x<64;x++) VDP_DATA = (((x^y)&1)? 0x8000:0) | (((x>>3)&3)<<13) | (1 + ((x+y)&7 ? ((x+y)&7)-1+1 : 1));
  /* plane B at E000: gradient tiles 8..15 */
  vram_addr(0xE000);
  for (int y=0;y<32;y++) for(int x=0;x<64;x++) VDP_DATA = (1<<13) | (8 + ((x+y)&7)) | ((y&1)<<11);
  /* VRAM fill: window plane B000 cleared via DMA fill */
  vreg(15,1); vreg(19,0x00); vreg(20,0x08); vreg(23,0x80);
  VDP_CTRL32 = 0x70000082;   /* VRAM write B000 + DMA */
  VDP_DATA = 0x0000;
  vreg(15,2);
  /* Z80 */
  Z80BUSREQ = 0x100; Z80RESET = 0x100;
  while (Z80BUSREQ & 0x100);
  for (unsigned i=0;i<sizeof z80prog;i++) Z80RAM[i] = z80prog[i];
  for (unsigned i=0;i<sizeof ymtab;i++) Z80RAM[0x40+i] = ymtab[i];
  Z80RESET = 0; for (volatile int i=0;i<10;i++); Z80RESET = 0x100; Z80BUSREQ = 0;
  volatile u32 acc = 0;
  set_sr(0x2000);
  for(;;){
    acc += divtest((frames << 10) + 7, (u16)(frames | 1));
    *(volatile u32*)0xFF8000 = acc;
    wait_stop();
  }
}
