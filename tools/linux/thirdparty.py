"""Locate third-party code blocks (WebRTC audio processing, libyuv, opus, ...) by the strings
their functions reference and by exported symbols, and list tick-patch sites that fall inside.
Usage: thirdparty.py linux <lib.so> | thirdparty.py win <name>   (name: engine2/server/client)"""
import sys, os, re, json, bisect, struct, collections
import capstone
from capstone import x86
sys.path.insert(0, os.path.dirname(__file__))
from xcheck import cstr

MARK = {
    'webrtc': re.compile(r'webrtc|WebRTC|Aec3|aec3|audio_processing|echo_canceller|render_delay|RenderDelay|AudioProcessing|'
                         r'Render buffer underrun|api jitter observed|render block|capture block|Applying total delay|agc2|NoiseSuppress|thirdparty.webrtc', re.I),
    'opus': re.compile(r'opus|celt|silk', re.I),
    'libyuv': re.compile(r'libyuv', re.I),
}
VERBOSE = os.environ.get('V') == '1'
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64); md.detail = True; md.skipdata = True


def scan_funcs(funcs, data, off_of, ro):
    """funcs: list of (start,end). returns {tag: [func starts]}"""
    hits = collections.defaultdict(list)
    for b, e in funcs:
        o = off_of(b)
        if o is None or e - b > 0x40000: continue
        tags = set()
        for ins in md.disasm(data[o:o + (e - b)], b):
            if 'rip' not in ins.op_str: continue
            for op in ins.operands:
                if op.type == x86.X86_OP_MEM and op.mem.base == x86.X86_REG_RIP:
                    t = ins.address + ins.size + op.mem.disp
                    if any(a <= t < z for a, z in ro):
                        s = cstr(data, off_of(t))
                        if s:
                            for k, rx in MARK.items():
                                if rx.search(s): tags.add(k)
        for k in tags: hits[k].append(b)
    return hits


def blocks(starts, gap):
    """cluster function starts into blocks; gap = max distance between members"""
    out = []
    for a in sorted(starts):
        if out and a - out[-1][1] <= gap: out[-1][1] = a; out[-1][2] += 1
        else: out.append([a, a, 1])
    return out


def main(kind, name):
    if kind == 'linux':
        from elfscan import Lib
        from elfpolicy import regions
        lib = Lib(name); st = regions(lib)
        funcs = list(zip(st, st[1:]))
        ro = [(a, a + sz) for n, a, sz, o, fl, ty in lib.secs if n.startswith('.rodata')]
        data, off_of = lib.data, lib.off
        plan = json.load(open(name + '.plan.json'))
    else:
        import pefile
        path = os.path.join(os.environ.get('CS2_WIN_DLLS', '.'), '%s.dll' % name)
        pe = pefile.PE(path, fast_load=True); data = pe.__data__
        secs = [(s.Name.rstrip(b'\0').decode(), s.VirtualAddress, s.Misc_VirtualSize, s.PointerToRawData) for s in pe.sections]
        def off_of(r):
            for n, va, vs, raw in secs:
                if va <= r < va + vs: return raw + r - va
        ro = [(va, va + vs) for n, va, vs, raw in secs if n == '.rdata']
        pd = [s for s in secs if s[0] == '.pdata'][0]
        funcs = sorted(f[:2] for f in (struct.unpack_from('<III', data, pd[3] + 12 * k) for k in range(pd[2] // 12)) if f[0])
        plan = json.load(open(path + '.plan.json'))
    hits = scan_funcs(funcs, data, off_of, ro)
    res = {}
    for k, v in hits.items():
        bl = [b for b in blocks(v, 0x20000) if b[2] >= 3]
        res[k] = bl
        for a, z, n in bl:
            inside = [s for s in plan if a - 0x8000 <= s['addr'] <= z + 0x20000]
            print('%s %s block %x-%x (%d marked functions): sites %s' % (name, k, a, z, n,
                  dict(collections.Counter((s['act'], s['const']) for s in inside))))
            for s in inside:
                if s['act'] == 'patch' and VERBOSE:
                    print('     patch %x %-5s %-8s %s' % (s['addr'], s['const'], s['mn'], s['why'][:50]))
    json.dump(res, open('thirdparty_%s_%s.json' % (kind, os.path.basename(name)), 'w'))


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
