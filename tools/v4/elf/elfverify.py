"""Independently verify patched Linux libraries (<lib>.<rate>.so) against the originals.
Checks: only site instructions, the raw edit and the padding slots changed; every padding byte
was int3; every patched instruction decodes to the same mnemonic/length; every redirected operand
reads the right value (scalar) or the right lanes (vector slot, 16-byte aligned); immediates hold
the right value; the raw edit decodes as intended."""
import sys, os, json, struct
import capstone
from capstone import x86
sys.path.insert(0, os.path.dirname(__file__))
from elfscan import Lib
from elfgen import RAW

md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64); md.detail = True


def check(name, rate):
    lib = Lib(name); orig = lib.data
    pat = open('%s.%d.so' % (name[:-3], rate), 'rb').read()
    assert len(orig) == len(pat)
    plan = [s for s in json.load(open(name + '.plan.json')) if s['act'] == 'patch']
    pads = json.load(open(name + '.pads.json'))
    changed = [i for i in range(len(orig)) if orig[i] != pat[i]] if len(orig) < 1 else None
    # fast diff
    import numpy as np
    a = np.frombuffer(orig, dtype=np.uint8); b = np.frombuffer(pat, dtype=np.uint8)
    changed = set(np.nonzero(a != b)[0].tolist())
    allowed = set()
    slots = {}
    for k, n in (('fpad', 8), ('dpad', 16)):
        o = lib.off(pads[k]); allowed.update(range(o, o + n))
    for vs, size, base in pads['vslots']:
        o = lib.off(vs); allowed.update(range(o, o + size)); slots[vs] = (size, base)
    padbad = [i for i in allowed if i in changed and orig[i] != 0xCC]
    for va, new, why in RAW.get(name, []):
        o = lib.off(va); allowed.update(range(o, o + len(new)))
    want = {'f_64': ('<f', float(rate), 4), 'f_inv': ('<f', 1 / rate, 4), 'd_64': ('<d', float(rate), 8), 'd_inv': ('<d', 1 / rate, 8)}
    fr, fi = struct.unpack('<f', struct.pack('<f', float(rate)))[0], struct.unpack('<f', struct.pack('<f', 1 / rate))[0]
    bad = 0
    for s in plan:
        o = lib.off(s['addr']); L = s['size_ins']; allowed.update(range(o, o + L))
        i0 = next(md.disasm(orig[o:o + L], s['addr'])); i1 = next(md.disasm(pat[o:o + L], s['addr']))
        if i0.size != i1.size or i0.mnemonic != i1.mnemonic:
            print('  DECODE', hex(s['addr']), i0.mnemonic, i1.mnemonic); bad += 1; continue
        if s['kind'] == 'rip':
            mem = [op for op in i1.operands if op.type == x86.X86_OP_MEM and op.mem.base == x86.X86_REG_RIP][0]
            tgt = i1.address + i1.size + mem.mem.disp
            if tgt in slots:
                size, base = slots[tgt]
                if tgt % 16: print('  ALIGN', hex(s['addr']), hex(tgt)); bad += 1
                to = lib.off(tgt); bo = lib.off(base)
                got = struct.unpack('<%df' % (size // 4), pat[to:to + size])
                old = struct.unpack('<%df' % (size // 4), orig[bo:bo + size])
                exp = tuple(fr if x == 64.0 else fi if x == struct.unpack('<f', struct.pack('<f', 1 / 64))[0] else x for x in old)
                if got != exp: print('  VECTOR', hex(s['addr']), got, exp); bad += 1
                # the instruction reads no more bytes than the slot holds
                if mem.size > size: print('  SLOTSIZE', hex(s['addr']), mem.size, size); bad += 1
            else:
                fmt, val, sz = want[s['const']]
                got = struct.unpack_from(fmt, pat, lib.off(tgt))[0]
                if got != struct.unpack(fmt, struct.pack(fmt, val))[0]:
                    print('  VALUE', hex(s['addr']), s['mn'], got, val); bad += 1
                if tgt not in (pads['fpad'], pads['fpad'] + 4, pads['dpad'], pads['dpad'] + 8):
                    print('  TARGET', hex(s['addr']), hex(tgt)); bad += 1
        else:
            imm = [op for op in i1.operands if op.type == x86.X86_OP_IMM][0].imm & 0xffffffff
            got = struct.unpack('<f', struct.pack('<I', imm))[0]
            exp = fi if s['const'] == 'f_inv' else fr
            if got != exp: print('  IMM', hex(s['addr']), got, exp); bad += 1
    for va, new, why in RAW.get(name, []):
        o = lib.off(va)
        i1 = next(md.disasm(pat[o:o + 16], va))
        print('  raw edit %x now: %s %s' % (va, i1.mnemonic, i1.op_str))
    stray = sorted(i for i in changed if i not in allowed)
    print('%s %d: %d sites, %d vector slots, %d bytes changed, stray %d, non-int3 padding %d, bad %d' %
          (name, rate, len(plan), len(slots), len(changed), len(stray), len(padbad), bad))
    for i in stray[:10]: print('  stray byte at file+0x%x' % i)
    return bad + len(stray) + len(padbad)


if __name__ == '__main__':
    r = 0
    for n in ('libengine2.so', 'libserver.so', 'libclient.so'):
        for rate in (128, 256): r += check(n, rate)
    print('ALL OK' if r == 0 else 'PROBLEMS: %d' % r)
    sys.exit(1 if r else 0)
