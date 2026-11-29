"""Generate engine/sites_linux.h from the Linux plans (<lib>.plan.json).

Padding: new constants go into int3 runs between functions in .text (lld pads functions with
int3), never inside an .eh_frame function range, never under a dynamic relocation, with at least
one int3 kept on each side. Vector slots (type 3 sites) are 16-byte aligned copies of the original
packed constant with the 1/64 / 64.0 lanes marked for replacement.
"""
import sys, os, re, json, struct, bisect, hashlib
sys.path.insert(0, os.path.dirname(__file__))
from elfscan import Lib

KIND = {'f_64': 0, 'f_inv': 1, 'd_64': 2, 'd_inv': 3}
ORIG = {'f_64': struct.pack('<f', 64.0), 'f_inv': struct.pack('<f', 1 / 64)}
# reviewed raw edits: (vaddr, new bytes, why)
RAW = {'libengine2.so': [(0x4e1e06, bytes.fromhex('9090'),
                          'raw: cl_tickpacket_recvmargin_window "%s is too big" warning - keep the 256 clamp, skip the message (Windows 0x6145b)')]}
OUT = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', 'engine', 'sites_linux.h')
NAMES = ('libengine2.so', 'libserver.so', 'libclient.so')
SYM = {'libengine2.so': 'LIBENGINE2', 'libserver.so': 'LIBSERVER', 'libclient.so': 'LIBCLIENT'}


class Pads:
    def __init__(self, lib):
        t = lib.text; self.va0, self.o0 = t['sh_addr'], t['sh_offset']
        code = lib.data[self.o0:self.o0 + t['sh_size']]
        fs = lib.funcs(); self.fs = fs; self.st = [f[0] for f in fs]
        rel = []
        for sec in lib.elf.iter_sections():
            if sec['sh_type'] in ('SHT_RELA', 'SHT_REL'):
                for r in sec.iter_relocations(): rel.append(r['r_offset'])
        self.rel = sorted(rel)
        # only int3 runs that end at a 16-byte boundary = padding between functions
        self.runs = [[self.va0 + m.start(), self.va0 + m.end()] for m in re.finditer(rb'\xcc{4,}', code)
                     if (self.va0 + m.end()) % 16 == 0]
        self.used = []

    def take(self, need, align):
        for r in self.runs:
            a, b = r
            s = (a + 1 + align - 1) & ~(align - 1)              # keep >= 1 int3 before
            while s + need <= b - 1:                             # and >= 1 after
                if any(s < x + y and x < s + need for x, y in self.used): s += align; continue
                j = bisect.bisect_right(self.st, s + need - 1) - 1
                if j >= 0 and self.fs[j][1] > s: s += align; continue
                k = bisect.bisect_left(self.rel, s - 7)
                if k < len(self.rel) and self.rel[k] < s + need: s += align; continue
                self.used.append((s, need))
                return s, s - self.va0 + self.o0
        raise SystemExit('no padding for %d bytes' % need)


def gen(name, out):
    lib = Lib(name); blob = lib.data
    sha = hashlib.sha256(blob).hexdigest()
    P = Pads(lib)
    fpad, fpad_off = P.take(8, 8)
    dpad, dpad_off = P.take(16, 16)
    newc = {'f_64': fpad, 'f_inv': fpad + 4, 'd_64': dpad, 'd_inv': dpad + 8}
    plan = json.load(open(name + '.plan.json'))
    rows, vslots, vkey = [], [], {}
    for s in plan:
        if s['act'] != 'patch': continue
        ib = bytes.fromhex(s['bytes']); a = s['addr']; L = len(ib)
        if s['kind'] == 'rip':
            base = s.get('base', s['target'])
            want = struct.pack('<i', base - (a + L))
            pos = [i for i in range(L - 3) if ib[i:i + 4] == want]
            assert len(pos) == 1, (name, hex(a), s['ops'])
            p = pos[0]
            lanes = s.get('lanes')
            vec = lanes and (s.get('size', 4) > 8 or len(lanes) > 1 or s.get('lane', 0)) and s['mn'] not in ('movss', 'movsd', 'mulss', 'mulsd', 'divss', 'divsd', 'comisd', 'comiss', 'ucomiss', 'ucomisd', 'addss', 'subss')
            if vec:
                size = 16 if s.get('size', 16) > 8 else 8
                if base not in vkey:
                    vs, vo = P.take(size, 16)
                    tmpl = blob[lib.off(base):lib.off(base) + size]
                    lane = [0xFF] * 4
                    for d, k in lanes:
                        if d // 4 < size // 4: lane[d // 4] = {'f_64': 0, 'f_inv': 1}[k]
                    vkey[base] = len(vslots)
                    vslots.append((vo, size, lane, tmpl, vs, base))
                idx = vkey[base]; vs = vslots[idx][4]
                rows.append((lib.off(a) + p, 3, idx, ib[p:p + 4], vs - (a + L), hex(a), s['mn'] + ' ' + s['ops'] + ' [vector slot %d]' % idx))
            else:
                newdisp = newc[s['const']] - (a + L)
                rows.append((lib.off(a) + p, 0, KIND[s['const']], ib[p:p + 4], newdisp, hex(a), s['mn'] + ' ' + s['ops']))
        elif s['kind'] == 'imm':
            pat = ORIG[s['const']]
            pos = [i for i in range(L - 3) if ib[i:i + 4] == pat]
            assert len(pos) == 1, (name, hex(a), s['ops'])
            rows.append((lib.off(a) + pos[0], 1, KIND[s['const']], pat, 0, hex(a), s['mn'] + ' ' + s['ops']))
        else:
            raise SystemExit('unsupported site kind %s at %x' % (s['kind'], a))
    for va, new, why in RAW.get(name, []):
        o = lib.off(va); ob = blob[o:o + 4]; nb = new + ob[len(new):]
        rows.append((o, 2, 0, ob, struct.unpack('<i', nb)[0], hex(va), why))
    rows.sort()
    offs = [r[0] for r in rows]
    assert len(set(offs)) == len(offs), 'duplicate site offsets'
    for i in range(1, len(offs)): assert offs[i] - offs[i - 1] >= 4, 'overlapping sites %x %x' % (offs[i - 1], offs[i])
    sym = SYM[name]
    out.append('/* %s  CS2 1.42.0.1 (Linux)  sha256 %s  size %d */' % (name, sha, len(blob)))
    if vslots:
        out.append('static const tp_vslot %s_VSLOTS[] = {' % sym)
        for vo, size, lane, tmpl, vs, base in vslots:
            out.append('  {0x%08x, %d, {%s}, {%s}}, /* vaddr %x, copy of %x */' % (vo, size, ','.join('0x%02x' % x for x in lane),
                       ','.join('0x%02x' % x for x in (tmpl + b'\0' * 16)[:16]), vs, base))
        out.append('};')
    out.append('static const tp_site %s_SITES[] = {' % sym)
    for o, typ, k, ob, nd, va, txt in rows:
        out.append('  {0x%08x, %d, %d, {0x%02x,0x%02x,0x%02x,0x%02x}, %d}, /* %s %s */' %
                   (o, typ, k, ob[0], ob[1], ob[2], ob[3], nd, va, txt.replace('*/', '* /')))
    out.append('};')
    rel = {'libengine2.so': 'game/bin/linuxsteamrt64/libengine2.so', 'libserver.so': 'game/csgo/bin/linuxsteamrt64/libserver.so',
           'libclient.so': 'game/csgo/bin/linuxsteamrt64/libclient.so'}[name]
    out.append('static const tp_dll %s_SO = { L"%s", %d, "%s", 0x%08x, 0x%08x, %s_SITES, %d, %s, %d };' %
               (sym, rel, len(blob), sha, fpad_off, dpad_off, sym, len(rows), (sym + '_VSLOTS') if vslots else 'NULL', len(vslots)))
    print(name, 'sites', len(rows), 'vector slots', len(vslots), 'fpad %x dpad %x' % (fpad, dpad))
    json.dump({'fpad': fpad, 'dpad': dpad, 'vslots': [(v[4], v[1], v[5]) for v in vslots]}, open(name + '.pads.json', 'w'))
    return len(rows)


if __name__ == '__main__':
    out = ['/*',
           ' * sites_linux.h - patch tables for the Linux CS2 dedicated server, CS2 1.42.0.1 (Nov 23 2026).',
           ' * Generated by tools/elf/elfgen.py from the Linux plans (tools/elf: elfscan, elfpolicy, overrides_linux.json).',
           ' * Do not edit. Same tp_site / tp_dll types as the Windows tables, plus vector slots (type 3).',
           ' */',
           '#pragma once',
           '#ifndef TPL_CUSTOM_TABLES']
    tot = 0
    for n in NAMES: tot += gen(n, out)
    out.append('static const tp_dll *const TPL_BUILD_1420[3] = { &LIBENGINE2_SO, &LIBSERVER_SO, &LIBCLIENT_SO };')
    out.append('#define TPL_NBUILDS 1')
    out.append('static const tp_dll *const *tpl_builds[1] = { TPL_BUILD_1420 };')
    out.append('static const char *tpl_build_names[1] = { "1.42.0.1 (Nov 23 2026)" };')
    out.append('#endif')
    open(OUT, 'w').write('\n'.join(out) + '\n')
    print('total', tot, '->', OUT)
