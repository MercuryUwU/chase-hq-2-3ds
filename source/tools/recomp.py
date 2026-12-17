#!/usr/bin/env python3
"""Static recompiler: Mega Drive 68000 ROM -> C.

Every reachable instruction becomes straight-line C that calls the matching
(pre-decoded) Musashi opcode handler with its opcode constant-folded, and the
control flow between instructions becomes C gotos.  Code that static analysis
did not find (jump tables, RAM code) runs in the Musashi interpreter, and the
PCs it visits can be fed back as extra entries (profile-guided).

usage: recomp.py ROM OUTDIR [extra_entries.txt ...]
"""
import sys, os, re, ctypes, struct, zlib

HERE = os.path.dirname(os.path.abspath(__file__))
CHUNK_SHIFT = 12
FILES = 16  # chunk functions are split across this many .c files

# ---------------------------------------------------------------- opcode table
def load_optable():
    src = open(os.path.join(HERE, '..', 'musashi', 'm68kops.c')).read()
    i = src.index('m68k_opcode_handler_table[] =')
    names = re.findall(r'\{(m68k_op_\w+)\s*,', src[i:])
    tab = [None] * 65536
    for line in open(os.path.join(HERE, 'optable_raw.txt')):
        op, idx, cyc = line.split()
        tab[int(op, 16)] = (names[int(idx)], int(cyc))
    return tab

OPT = load_optable()

lib = ctypes.CDLL(os.path.join(HERE, 'libdasm.so'))
lib.dasm.restype = ctypes.c_int
lib.dasm.argtypes = [ctypes.c_uint, ctypes.c_char_p]
lib.dasm_set.argtypes = [ctypes.c_char_p, ctypes.c_uint]

COND = ['hi', 'ls', 'cc', 'cs', 'ne', 'eq', 'vc', 'vs', 'pl', 'mi', 'ge', 'lt', 'gt', 'le']
RE_BCC = re.compile(r'^m68k_op_b(%s)_(8|16|32)$' % '|'.join(COND))
RE_DBCC = re.compile(r'^m68k_op_db(t|f|%s)_16$' % '|'.join(COND))

def s8(v): return v - 256 if v & 0x80 else v
def s16(v): return v - 65536 if v & 0x8000 else v

class Rom:
    def __init__(self, data):
        self.d = data
        self.buf = ctypes.create_string_buffer(bytes(data), len(data))
        lib.dasm_set(self.buf, len(data))
    def w(self, a): return (self.d[a] << 8) | self.d[a + 1] if a + 1 < len(self.d) else 0xFFFF
    def l(self, a): return (self.w(a) << 16) | self.w(a + 2)

def classify(rom, a):
    """returns (size, kind, target) or None if not decodable.
    kinds: seq, cond, jump, call, icall, ijump, ret, stop, trap"""
    op = rom.w(a)
    name, cyc = OPT[op]
    out = ctypes.create_string_buffer(256)
    size = lib.dasm(a, out)
    text = out.value.decode('latin1')
    if text.startswith('dc.w') or 'ILLEGAL' in text.upper() and name != 'm68k_op_illegal':
        return None
    if name in ('m68k_op_illegal', 'm68k_op_1010', 'm68k_op_1111'):
        return None
    if size <= 0 or a + size > len(rom.d):
        return None
    m = RE_BCC.match(name)
    if name.startswith('m68k_op_bra_') or name.startswith('m68k_op_bsr_') or m:
        d8 = op & 0xFF
        if d8 == 0: t = a + 2 + s16(rom.w(a + 2))
        elif d8 == 0xFF: return None
        else: t = a + 2 + s8(d8)
        k = 'jump' if name.startswith('m68k_op_bra') else 'call' if name.startswith('m68k_op_bsr') else 'cond'
        return size, k, t & 0xFFFFFF, name, cyc, text
    if RE_DBCC.match(name):
        return size, 'cond', (a + 2 + s16(rom.w(a + 2))) & 0xFFFFFF, name, cyc, text
    for pre, k_static, k_ind in (('m68k_op_jmp_32_', 'jump', 'ijump'), ('m68k_op_jsr_32_', 'call', 'icall')):
        if name.startswith(pre):
            mode = name[len(pre):]
            if mode == 'aw': t = s16(rom.w(a + 2)) & 0xFFFFFF
            elif mode == 'al': t = rom.l(a + 2) & 0xFFFFFF
            elif mode == 'pcdi': t = (a + 2 + s16(rom.w(a + 2))) & 0xFFFFFF
            else: return size, k_ind, None, name, cyc, text
            return size, k_static, t, name, cyc, text
    if name in ('m68k_op_rts_32', 'm68k_op_rte_32', 'm68k_op_rtr_32'):
        return size, 'ret', None, name, cyc, text
    if name == 'm68k_op_stop':
        return size, 'stop', None, name, cyc, text
    if name.startswith('m68k_op_trap') and not name.startswith('m68k_op_trapv') and not name.startswith('m68k_op_trapt') and not name.startswith('m68k_op_trapf'):
        return size, 'trap', None, name, cyc, text
    return size, 'seq', None, name, cyc, text

def analyse(rom, roots):
    insns = {}
    entries = set()
    work = []
    def add(a, entry):
        if a & 1 or a >= len(rom.d): return
        if entry: entries.add(a)
        if a not in insns: work.append(a)
    for r in roots: add(r, True)
    while work:
        a = work.pop()
        if a in insns: continue
        c = classify(rom, a)
        if c is None:
            insns[a] = None
            continue
        insns[a] = c
        size, k, t, name, cyc, text = c
        nxt = a + size
        if k == 'seq': add(nxt, False)
        elif k == 'cond': add(t, False); add(nxt, False)
        elif k == 'jump': add(t, False)
        elif k == 'call': add(t, True); add(nxt, True)
        elif k == 'icall': add(nxt, True)
        elif k in ('trap', 'stop'): add(nxt, True)
    good = {a: c for a, c in insns.items() if c is not None}
    # drop instructions that fall into undecodable bytes: keep them, they end with a return
    return good, entries

def gen(rom, good, outdir, romcrc):
    os.makedirs(outdir, exist_ok=True)
    chunks = {}
    for a in sorted(good):
        chunks.setdefault(a >> CHUNK_SHIFT, []).append(a)
    keys = sorted(chunks)
    files = [[] for _ in range(FILES)]
    for i, k in enumerate(keys): files[i % FILES].append(k)
    hdr = ['// generated by recomp.py -- do not edit',
           '#include "m68kcpu.h"', '#include "m68kops_inl.h"',
           '#define CK(a) if (m68ki_remaining_cycles <= 0) { REG_PC = (a); return; }',
           '#define I(a, op, h, c) REG_PPC = (a); REG_PC = (a) + 2; REG_IR = (op); h(); m68ki_remaining_cycles -= (c);', '']
    for fi, ks in enumerate(files):
        L = list(hdr)
        for k in ks:
            L += gen_chunk(rom, good, k, chunks[k])
        open(os.path.join(outdir, 'rc_%02d.c' % fi), 'w').write('\n'.join(L) + '\n')
    # dispatcher
    L = ['// generated by recomp.py -- do not edit', '#include "m68kcpu.h"', '#include <stdint.h>']
    for k in keys: L.append('void rc_chunk_%04x(void);' % k)
    nch = (len(rom.d) + (1 << CHUNK_SHIFT) - 1) >> CHUNK_SHIFT
    L.append('static void (*const chunk_tab[%d])(void) = {' % nch)
    for k in range(nch):
        L.append('  %s,' % ('rc_chunk_%04x' % k if k in chunks else '0'))
    L.append('};')
    # known bitmap (one bit per halfword)
    nbits = (len(rom.d) + 1) // 2
    bm = bytearray((nbits + 7) // 8)
    for a in good:
        h = a >> 1
        bm[h >> 3] |= 1 << (h & 7)
    L.append('static const uint8_t known_bm[%d] = {' % len(bm))
    for i in range(0, len(bm), 32):
        L.append('  ' + ','.join(str(x) for x in bm[i:i + 32]) + ',')
    L.append('};')
    L.append('const uint32_t g_rom_crc = 0x%08Xu;' % romcrc)
    L.append('const int g_recomp_insns = %d;' % len(good))
    L.append('''int recomp_known(uint32_t pc) {
  uint32_t h = pc >> 1;
  if (pc & 1 || (h >> 3) >= sizeof known_bm) return 0;
  return (known_bm[h >> 3] >> (h & 7)) & 1;
}
int recomp_run(void) {
  int progressed = 0;
  for (;;) {
    uint32_t pc = REG_PC & 0xFFFFFF;
    if ((pc >> %d) >= %d || !chunk_tab[pc >> %d] || !recomp_known(pc)) return progressed;
    sint before = m68ki_remaining_cycles;
    chunk_tab[pc >> %d]();
    if (REG_PC == pc && m68ki_remaining_cycles == before) return progressed;
    progressed = 1;
    if (m68ki_remaining_cycles <= 0 || CPU_STOPPED) return 1;
  }
}''' % (CHUNK_SHIFT, nch, CHUNK_SHIFT, CHUNK_SHIFT))
    open(os.path.join(outdir, 'rc_dispatch.c'), 'w').write('\n'.join(L) + '\n')

def gen_chunk(rom, good, k, addrs):
    L = ['void rc_chunk_%04x(void) {' % k]
    inchunk = set(addrs)
    def lbl(a): return 'L_%06X' % a
    L.append(' D: switch (REG_PC & 0xFFFFFF) {')
    for a in addrs: L.append('  case 0x%X: goto %s;' % (a, lbl(a)))
    L.append('  default: return;')
    L.append(' }')
    def go(t):
        return ('goto %s;' % lbl(t)) if t in inchunk else 'return;'
    for i, a in enumerate(addrs):
        size, kind, t, name, cyc, text = good[a]
        nxt = a + size
        follows = i + 1 < len(addrs) and addrs[i + 1] == nxt
        L.append('%s: /* %s */' % (lbl(a), text.replace('*/', '* /')))
        L.append(' CK(0x%X) I(0x%X, 0x%04X, %s, %d)' % (a, a, rom.w(a), name, cyc))
        if kind == 'seq':
            L.append(' if (REG_PC != 0x%X) goto D;' % nxt)
            if not follows: L.append(' ' + go(nxt))
        elif kind == 'cond':
            L.append(' if (REG_PC == 0x%X) %s' % (t, go(t)))
            L.append(' if (REG_PC != 0x%X) goto D;' % nxt)
            if not follows: L.append(' ' + go(nxt))
        elif kind in ('jump', 'call'):
            L.append(' if (REG_PC == 0x%X) %s' % (t, go(t)))
            L.append(' goto D;')
        elif kind == 'stop':
            L.append(' return;')
        else:
            L.append(' goto D;')
    L.append('}')
    L.append('')
    return L

def main():
    rom_path, outdir = sys.argv[1], sys.argv[2]
    data = open(rom_path, 'rb').read()
    rom = Rom(data)
    roots = set()
    roots.add(rom.l(4) & 0xFFFFFF)
    for v in range(2, 64):
        a = rom.l(v * 4) & 0xFFFFFF
        if a < len(data) and not a & 1: roots.add(a)
    for f in sys.argv[3:]:
        for line in open(f):
            line = line.split('#')[0].strip()
            if line: roots.add(int(line, 16))
    good, entries = analyse(rom, roots)
    crc = zlib.crc32(data) & 0xFFFFFFFF
    gen(rom, good, outdir, crc)
    nbytes = sum(c[0] for c in good.values())
    print('roots %d, instructions %d (%d bytes of code), rom crc %08X' % (len(roots), len(good), nbytes, crc))

if __name__ == '__main__':
    main()
