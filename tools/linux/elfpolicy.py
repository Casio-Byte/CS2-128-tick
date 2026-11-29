"""ELF version of policy.py + helpers.py: decide which Linux sites to patch.

Same rules as Windows (tools/windows/policy.py), with ELF function regions:
  region = .eh_frame FDE ranges, otherwise code between int3 padding runs (lld pads functions
           with int3 to 16 bytes), so "same function" means the same compiled function.
Helpers: a 64.0 product that flows into a call of a function converting float->int (or a libm
         rounding function through the PLT: floorf/ceilf/roundf/lrintf/modff/...) is time->ticks.
Writes <lib>.plan.json. Reviewed per-site overrides: tools/elf/overrides_linux.json.
"""
import sys, os, re, json, bisect, collections
import capstone
from capstone import x86
sys.path.insert(0, os.path.dirname(__file__))
from elfscan import Lib, CVT_TO_INT
from strict import is_factor

THIRD = {'libengine2.so': [(0x6b5980, 0x733a30 + 0x2000)]}   # WebRTC block, see thirdparty.py
CONF = {'time2tick', 'tick2time', 'time2tick_div', 'tick2time_div'}
LIBM_ROUND = ('floor', 'ceil', 'round', 'lrint', 'llrint', 'lround', 'llround', 'modf', 'trunc', 'rint', 'nearbyint')
VEC_MN = ('movdqa', 'movaps', 'movups', 'movdqu', 'movapd', 'movupd', 'lea', 'mulps', 'mulpd', 'divps', 'divpd',
          'addps', 'subps', 'minps', 'maxps', 'andps', 'shufps', 'unpcklps', 'cmpps', 'cmpltps', 'cmpleps', 'blendps')


# scalar SSE instructions read only lane 0, whatever operand size capstone reports
SCALAR_MN = ('movss', 'movsd', 'mulss', 'mulsd', 'divss', 'divsd', 'addss', 'addsd', 'subss', 'subsd', 'minss', 'minsd',
             'maxss', 'maxsd', 'comiss', 'comisd', 'ucomiss', 'ucomisd', 'cvtss2sd', 'cvtsd2ss', 'sqrtss', 'sqrtsd',
             'cmpss', 'cmpsd', 'cmpltss', 'cmpless', 'cmpnless', 'cmpnltss', 'cmpltsd', 'cmplesd', 'cmpnlesd', 'cmpnltsd',
             'cvttss2si', 'cvttsd2si', 'roundss', 'roundsd', 'vmulss', 'vmulsd', 'vmovss', 'vmovsd', 'vdivss', 'vdivsd',
             'vaddss', 'vaddsd', 'vfmadd213ss', 'vfmadd231ss', 'vfmadd132ss')


def regions(lib):
    t = lib.text; va0, o0, sz = t['sh_addr'], t['sh_offset'], t['sh_size']
    code = lib.data[o0:o0 + sz]
    st = {va0}
    for m in re.finditer(rb'\xcc+', code):
        a = va0 + m.end()
        if a % 16 == 0: st.add(a)
    for b, e in lib.funcs(): st.add(b); st.add(e)
    return sorted(st)


def plt_names(lib):
    """vaddr of each .plt / .plt.sec stub -> imported symbol name"""
    out = {}
    rp = lib.elf.get_section_by_name('.rela.plt')
    plt = lib.elf.get_section_by_name('.plt')
    if not rp or not plt: return out
    syms = lib.elf.get_section(rp['sh_link'])
    got2name = {}
    for r in rp.iter_relocations():
        s = syms.get_symbol(r['r_info_sym']); got2name[r['r_offset']] = s.name
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64); md.detail = True
    for sec in ('.plt', '.plt.sec', '.plt.got'):
        s = lib.elf.get_section_by_name(sec)
        if not s: continue
        b = lib.data[s['sh_offset']:s['sh_offset'] + s['sh_size']]
        for i in md.disasm(b, s['sh_addr']):
            if i.mnemonic == 'jmp' and 'rip' in i.op_str:
                for op in i.operands:
                    if op.type == x86.X86_OP_MEM and op.mem.base == x86.X86_REG_RIP:
                        g = i.address + i.size + op.mem.disp
                        if g in got2name: out[i.address - (i.address % 16)] = got2name[g]
    return out


def make_helper_check(lib, plt):
    md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64); md.detail = True
    cache = {}

    def conv(fn, depth=0):
        if fn in cache: return cache[fn]
        p = fn - (fn % 16)
        if p in plt:
            n = plt[p]; r = any(n.startswith(x) for x in LIBM_ROUND); cache[fn] = r; return r
        cache[fn] = False
        o = lib.off(fn)
        if o is None: return False
        n = 0; res = False
        for i in md.disasm(lib.data[o:o + 600], fn):
            n += 1
            if i.mnemonic in CVT_TO_INT: res = True; break
            if i.mnemonic == 'jmp' and depth < 2 and i.op_str.startswith('0x'):
                res = conv(int(i.op_str, 16), depth + 1); break
            if i.mnemonic == 'call' and depth < 1 and i.op_str.startswith('0x') and n < 12:
                if conv(int(i.op_str, 16), depth + 1): res = True; break
            if i.mnemonic in ('ret', 'int3') or n > 80: break
        cache[fn] = res
        return res
    return conv


def reaches_helper(s, conv):
    ops = [p.strip() for p in s['ops'].split(',')]
    reg = ops[0] if ops else ''
    if not reg.startswith('xmm'): return None
    live = {reg}
    for a, sz, m, o in s['next'][:12]:
        parts = [p.strip() for p in o.split(',')]
        if m in ('movaps', 'movss', 'movsd', 'movapd') and len(parts) == 2 and parts[1] in live and parts[0].startswith('xmm'): live.add(parts[0])
        if m in ('call', 'jmp') and o.startswith('0x'):
            if (live & {'xmm0', 'xmm1'}) and conv(int(o, 16)): return int(o, 16)
            if m == 'jmp': return None
        if m in CVT_TO_INT and len(parts) == 2 and parts[1] in live: return 0
        if m == 'ret': return None
    return None


def decide(path, quiet=False):
    lib = Lib(path)
    sites = json.load(open(path + '.sites.json'))
    st = regions(lib)
    def rid(a): return st[bisect.bisect_right(st, a) - 1]
    plt = plt_names(lib); conv = make_helper_check(lib, plt)
    conf = set()
    for s in sites:
        s['region'] = rid(s['addr'])
        if s['cls'] in CONF: conf.add(s['region'])
    for s in sites:
        m, c, nx = s['mn'], s['const'], s['next']
        scalar_mn = m in SCALAR_MN
        vec = s['kind'] == 'rip' and not (scalar_mn and s.get('lane', 0) == 0) and \
            (s.get('size', 4) > 8 or s.get('lane', 0) or len(s.get('lanes', [])) > 1)
        if s['kind'] == 'rip' and (vec or m in VEC_MN):
            s['act'], s['why'] = 'skip', 'vector/address use'
        elif s['kind'] == 'rip' and s.get('size') == 8 and c in ('f_inv', 'f_64'):
            s['act'], s['why'] = 'skip', '8-byte load of a float pair'
        elif s['kind'] == 'imm':
            if c == 'f_inv' and m == 'mov' and s['ops'].startswith('dword ptr'):
                s['act'], s['why'] = 'patch', 'interval store'
            elif s['region'] in conf:
                s['act'], s['why'] = 'patch', 'imm in tick function'
            else:
                s['act'], s['why'] = 'skip', 'imm, no tick context'
        elif s['kind'] == 'imm64':
            s['act'], s['why'] = ('patch', 'imm64 in tick function') if s['region'] in conf else ('skip', 'imm64, no tick context')
        elif s['cls'] in CONF:
            s['act'], s['why'] = 'patch', s['cls']
        elif c in ('f_inv', 'd_inv') and m in ('movss', 'movsd') and nx and nx[0][2] == 'ret':
            s['act'], s['why'] = 'patch', 'getter returns interval'
        elif s['region'] in conf:
            s['act'], s['why'] = 'patch', 'same function as tick math'
        elif c in ('f_inv', 'd_inv'):
            s['act'], s['why'] = 'patch', '1/64 scalar (interval)'
        else:
            h = reaches_helper(s, conv) if c in ('f_64', 'd_64') else None
            if h is not None:
                s['act'], s['why'] = 'patch', 'time*rate -> float->int helper' + (' %s' % plt.get(h - h % 16, hex(h)) if h else '')
            else:
                s['act'], s['why'] = 'skip', '64.0 without tick context'
    # 64.0 pulled in by context but used as an offset / range bound / call argument (netvar
    # quantisation ranges): not time*rate
    for s in sites:
        if s['act'] == 'patch' and s['const'] in ('f_64', 'd_64') and s['kind'] == 'rip' and \
                s['why'] in ('time2tick', 'same function as tick math') and not is_factor(s):
            s['act'], s['why'] = 'skip', '64.0 is an offset/bound/argument, not a factor'
    # third-party code (tools/elf/thirdparty.py): WebRTC audio processing uses 64-sample blocks
    for a, z in THIRD.get(os.path.basename(path), []):
        for s in sites:
            if a <= s['addr'] < z and s['act'] == 'patch':
                s['act'], s['why'] = 'skip', 'third-party: WebRTC audio processing (64-sample blocks)'
    ovp = os.path.join(os.path.dirname(__file__), 'overrides_linux.json')
    ov = json.load(open(ovp)).get(os.path.basename(path), {}) if os.path.exists(ovp) else {}
    for s in sites:
        k = '%x' % s['addr']
        if k in ov.get('patch', {}): s['act'], s['why'] = 'patch', 'reviewed: ' + ov['patch'][k]
        if k in ov.get('skip', {}): s['act'], s['why'] = 'skip', 'reviewed: ' + ov['skip'][k]
    json.dump(sites, open(path + '.plan.json', 'w'))
    if not quiet:
        print(path, dict(collections.Counter(s['act'] for s in sites)))
        for k, v in collections.Counter((s['act'], s['why'].split(':')[0]) for s in sites).most_common(): print('   ', k, v)
    return sites


if __name__ == '__main__':
    for p in sys.argv[1:]: decide(p)
