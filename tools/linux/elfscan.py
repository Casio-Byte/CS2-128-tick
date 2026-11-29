"""ELF (Linux .so) version of scan.py + ctx.py: every use of 1/64 or 64.0 with context.

Sites:
  rip   RIP-relative memory operand pointing at a 1/64 / 64.0 constant (scalar, or a lane of a
        vector constant: 'lane' gives the byte offset inside the 16/32-byte constant)
  imm   mov with a 32-bit immediate 0x3C800000 / 0x42800000
  imm64 movabs with 0x3F90000000000000 / 0x4050000000000000 (double 1/64 / 64.0)
Writes <lib>.sites.json.  Addresses are virtual addresses (vaddr).
"""
import sys, struct, json, collections, bisect
from elftools.elf.elffile import ELFFile
import capstone
from capstone import x86

PAT = {
    'f_inv': struct.pack('<f', 1 / 64), 'f_64': struct.pack('<f', 64.0),
    'd_inv': struct.pack('<d', 1 / 64), 'd_64': struct.pack('<d', 64.0),
}
IMM32 = {0x3C800000: 'f_inv', 0x42800000: 'f_64'}
IMM64 = {0x3F90000000000000: 'd_inv', 0x4050000000000000: 'd_64'}
W = 14


class Lib:
    def __init__(self, path):
        self.path = path
        self.data = open(path, 'rb').read()
        self.elf = ELFFile(open(path, 'rb'))
        self.secs = [(s.name, s['sh_addr'], s['sh_size'], s['sh_offset'], s['sh_flags'], s['sh_type'])
                     for s in self.elf.iter_sections() if s['sh_addr']]
        self.text = self.elf.get_section_by_name('.text')
        self.segs = [(p['p_vaddr'], p['p_memsz'], p['p_offset'], p['p_filesz']) for p in self.elf.iter_segments() if p['p_type'] == 'PT_LOAD']

    def off(self, va):
        for v, ms, o, fs in self.segs:
            if v <= va < v + fs: return o + va - v
        return None

    def sec_of(self, va):
        for n, a, sz, o, fl, ty in self.secs:
            if a <= va < a + sz: return n
        return None

    def funcs(self):
        """(start, end) from .eh_frame FDEs, sorted"""
        if hasattr(self, '_f'): return self._f
        out = []
        if self.elf.has_dwarf_info():
            dw = self.elf.get_dwarf_info()
            if dw.has_EH_CFI():
                for e in dw.EH_CFI_entries():
                    if type(e).__name__ == 'FDE':
                        b = e.header['initial_location']; out.append((b, b + e.header['address_range']))
        out.sort(); self._f = out; self._fs = [f[0] for f in out]
        return out

    def func_of(self, va):
        fs = self.funcs(); i = bisect.bisect_right(self._fs, va) - 1
        return fs[i] if i >= 0 and fs[i][0] <= va < fs[i][1] else None


def consts(lib):
    const = {}   # vaddr -> kind
    for n, a, sz, o, fl, ty in lib.secs:
        if fl & 0x4 or ty == 'SHT_NOBITS': continue          # skip exec sections and .bss
        if not n.startswith('.rodata') and n not in ('.data.rel.ro', '.data'): continue
        blob = lib.data[o:o + sz]
        for k, p in PAT.items():
            i = blob.find(p)
            while i != -1:
                if (a + i) % len(p) == 0: const[a + i] = k
                i = blob.find(p, i + 1)
    return const


def chunked(md, code, va, step=1 << 16):
    off = 0; n = len(code)
    while off < n:
        end = min(n, off + step + 32); last = off
        for ins in md.disasm(code[off:end], va + off):
            if ins.address - va >= off + step: break
            last = ins.address - va + ins.size
            yield ins
        off = max(last, off + 1)


def collect(lib):
    const = consts(lib)
    # vector constants: any 16/32-byte aligned block in .rodata.cst16/cst32 containing a pattern lane
    vec = {}
    for n, a, sz, o, fl, ty in lib.secs:
        if n in ('.rodata.cst16', '.rodata.cst32', '.rodata.cst8'):
            unit = {'.rodata.cst16': 16, '.rodata.cst32': 32, '.rodata.cst8': 8}[n]
            for va, k in const.items():
                if a <= va < a + sz:
                    vec[va - (va - a) % unit] = unit
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64); md.detail = True; md.skipdata = True
    t = lib.text; va0, o0, sz = t['sh_addr'], t['sh_offset'], t['sh_size']
    code = lib.data[o0:o0 + sz]
    sites, pending = [], []
    prev = collections.deque(maxlen=W)
    for ins in chunked(md, code, va0):
        tt = (ins.address, ins.size, ins.mnemonic, ins.op_str)
        for p in pending:
            if len(p['next']) < W: p['next'].append(tt)
        pending = [p for p in pending if len(p['next']) < W]
        hit = None
        if ins.mnemonic in ('int3', 'nop', '.byte'):
            prev.append(tt); continue
        if 'rip' in ins.op_str:
            for op in ins.operands:
                if op.type == x86.X86_OP_MEM and op.mem.base == x86.X86_REG_RIP:
                    tgt = ins.address + ins.size + op.mem.disp
                    base = tgt
                    if tgt in const:
                        hit = dict(kind='rip', const=const[tgt], target=tgt, size=op.size, lane=0)
                    # memory operand covering several lanes of a constant that has a pattern somewhere
                    if op.size > 4 or tgt in vec:
                        lanes = [(d, const[tgt + d]) for d in range(0, max(op.size, 4), 4) if tgt + d in const]
                        if lanes:
                            hit = dict(kind='rip', const=lanes[0][1], target=tgt + lanes[0][0], size=op.size,
                                       lane=lanes[0][0], lanes=[[d, k] for d, k in lanes], base=base)
        if ins.mnemonic.startswith('mov') and not hit:
            for op in ins.operands:
                if op.type == x86.X86_OP_IMM:
                    v = op.imm & 0xffffffffffffffff
                    if op.size <= 4 and (v & 0xffffffff) in IMM32 and v <= 0xffffffff:
                        hit = dict(kind='imm', const=IMM32[v & 0xffffffff], size=op.size)
                    elif v in IMM64:
                        hit = dict(kind='imm64', const=IMM64[v], size=8)
        if hit:
            hit.update(addr=ins.address, size_ins=ins.size, mn=ins.mnemonic, ops=ins.op_str,
                       bytes=ins.bytes.hex(), prev=list(prev), next=[])
            sites.append(hit); pending.append(hit)
        prev.append(tt)
    return sites, const


CVT_TO_INT = ('cvttss2si', 'cvtss2si', 'cvttsd2si', 'cvtsd2si', 'roundss', 'roundsd', 'cvttps2dq', 'cvtps2dq')
CVT_TO_FLT = ('cvtsi2ss', 'cvtsi2sd', 'cvtdq2ps', 'cvtdq2pd')


def classify(s):
    nx = [m for _, _, m, _ in s['next'][:8]]
    pv = [m for _, _, m, _ in s['prev'][-8:]]
    c = s['const']
    if s['kind'] in ('imm', 'imm64'): return s['kind']
    if c in ('f_64', 'd_64'):
        if any(m in CVT_TO_INT for m in nx): return 'time2tick'
        if s['mn'] in ('divss', 'divsd') and any(m in CVT_TO_FLT for m in pv): return 'tick2time_div'
    if c in ('f_inv', 'd_inv'):
        if any(m in CVT_TO_FLT for m in pv) and s['mn'] in ('mulss', 'mulsd'): return 'tick2time'
        if any(m in CVT_TO_INT for m in nx) and s['mn'] in ('divss', 'divsd'): return 'time2tick_div'
    return 'other'


if __name__ == '__main__':
    for path in sys.argv[1:]:
        lib = Lib(path)
        sites, const = collect(lib)
        for s in sites:
            s['cls'] = classify(s)
            f = lib.func_of(s['addr']); s['func'] = f[0] if f else None
            if s['kind'] == 'rip': s['tsec'] = lib.sec_of(s['target'])
        json.dump(sites, open(path + '.sites.json', 'w'))
        print(path, 'funcs', len(lib.funcs()), 'consts', dict(collections.Counter(const.values())), 'sites', len(sites))
        print('  ', dict(collections.Counter(s['cls'] for s in sites)))
        print('  ', collections.Counter((s['kind'], s['const'], s['mn'], s.get('size'), s.get('lane', 0)) for s in sites).most_common(30))
