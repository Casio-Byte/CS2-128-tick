"""Review dump: for every site of a given action (default: skip), the nearest string references
before/after it in the same region (cvar names, messages), the region's strings, and context.
Usage: review.py <lib> [skip|patch|all] [filter-substring-of-why]"""
import sys, os, json, bisect, struct
import capstone
from capstone import x86
sys.path.insert(0, os.path.dirname(__file__))
from elfscan import Lib
from elfpolicy import regions
from xcheck import cstr

md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64); md.detail = True; md.skipdata = True


def main(path, act='skip', filt=''):
    lib = Lib(path); d = lib.data; st = regions(lib)
    ro = [(a, a + sz) for n, a, sz, o, fl, ty in lib.secs if n.startswith('.rodata')]
    plan = json.load(open(path + '.plan.json'))
    out = []
    for s in plan:
        if act != 'all' and s['act'] != act: continue
        if filt and filt not in s['why']: continue
        i = bisect.bisect_right(st, s['addr']) - 1
        b = st[i]; e = st[i + 1] if i + 1 < len(st) else b + 0x4000
        lo, hi = max(b, s['addr'] - 0x300), min(e, s['addr'] + 0x300)
        o = lib.off(lo)
        before, after = [], []
        for ins in md.disasm(d[o:o + (hi - lo)], lo):
            if 'rip' not in ins.op_str: continue
            for op in ins.operands:
                if op.type == x86.X86_OP_MEM and op.mem.base == x86.X86_REG_RIP:
                    t = ins.address + ins.size + op.mem.disp
                    if any(a <= t < z for a, z in ro):
                        v = cstr(d, lib.off(t))
                        if v: (before if ins.address < s['addr'] else after).append(v.replace('\n', '\\n')[:70])
        val = ''
        if s['kind'] == 'rip':
            bo = lib.off(s.get('base', s['target'])); n = max(4, min(16, s.get('size', 4)))
            val = ' [%s]' % ' '.join('%g' % x for x in struct.unpack('<%df' % (n // 4), d[bo:bo + n]))
        out.append('%x  %s %-5s %-8s %s%s  (region %x size %x)' % (s['addr'], s['act'], s['const'], s['mn'], s['why'], val, b, e - b))
        out.append('    prev: ' + '; '.join('%s %s' % (m, op) for _, _, m, op in s['prev'][-5:]))
        out.append('    insn: %s %s' % (s['mn'], s['ops']))
        out.append('    next: ' + '; '.join('%s %s' % (m, op) for _, _, m, op in s['next'][:7]))
        out.append('    str<: ' + ' || '.join(before[-3:]))
        out.append('    str>: ' + ' || '.join(after[:3]))
    print('\n'.join(out))


if __name__ == '__main__':
    main(sys.argv[1], *(sys.argv[2:]))
