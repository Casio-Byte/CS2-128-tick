"""Cross-check Linux decisions against the reviewed Windows decisions using string anchors.

For every site: the set of C strings referenced by its enclosing function (Windows: .pdata
function; Linux: region). Functions are matched across platforms when they share strings that
are rare (used by few functions). Prints every Linux site whose decision disagrees with the
Windows decisions of the matched function, plus Linux sites in functions with no match.
Usage: xcheck.py <winname> <linuxlib>     e.g. xcheck.py engine2 libengine2.so
"""
import sys, os, re, json, bisect, struct, collections
import pefile, capstone
from capstone import x86
sys.path.insert(0, os.path.dirname(__file__))
from elfscan import Lib
from elfpolicy import regions

WIN = os.environ.get('CS2_WIN_DLLS', '.')   # folder with engine2.dll/server.dll/client.dll + their .plan.json
md = capstone.Cs(capstone.CS_ARCH_X86, capstone.CS_MODE_64); md.detail = True; md.skipdata = True
RX = re.compile(rb'[\x20-\x7e\t\n]{4,200}')


def cstr(d, o):
    if o is None or o < 0 or o >= len(d): return None
    m = RX.match(d, o)
    if m and o + len(m.group()) < len(d) and d[o + len(m.group())] == 0: return m.group().decode()
    return None


def strings_in(code, va, off_of, d, lo_hi):
    out = set()
    for ins in md.disasm(code, va):
        if 'rip' not in ins.op_str: continue
        for op in ins.operands:
            if op.type == x86.X86_OP_MEM and op.mem.base == x86.X86_REG_RIP:
                t = ins.address + ins.size + op.mem.disp
                if any(a <= t < b for a, b in lo_hi):
                    s = cstr(d, off_of(t))
                    if s: out.add(s)
    return out


def win_sites(name):
    path = os.path.join(WIN, name + '.dll')
    pe = pefile.PE(path, fast_load=True); d = pe.__data__
    secs = [(s.Name.rstrip(b'\0').decode(), s.VirtualAddress, s.Misc_VirtualSize, s.PointerToRawData) for s in pe.sections]
    def off(r):
        for n, va, vs, raw in secs:
            if va <= r < va + vs: return raw + r - va
    rd = [(va, va + vs) for n, va, vs, raw in secs if n == '.rdata']
    pd = [s for s in secs if s[0] == '.pdata'][0]
    fs = sorted(f for f in (struct.unpack_from('<III', d, pd[3] + 12 * k) for k in range(pd[2] // 12)) if f[0])
    st = [f[0] for f in fs]
    plan = json.load(open(path + '.plan.json'))
    cache = {}
    for s in plan:
        i = bisect.bisect_right(st, s['addr']) - 1
        b, e = fs[i][0], fs[i][1]
        if b not in cache:
            # MSVC splits functions into chunks: include neighbouring chunks like skipctx.py
            S = set()
            for k in range(max(0, i - 2), min(len(fs), i + 3)):
                fb, fe = fs[k][0], fs[k][1]; o = off(fb)
                S |= strings_in(d[o:o + (fe - fb)], fb, off, d, rd)
            cache[b] = S
        s['strings'] = cache[b]; s['fn'] = b
    return plan


def lin_sites(path):
    lib = Lib(path); d = lib.data
    st = regions(lib)
    ro = [(a, a + sz) for n, a, sz, o, fl, ty in lib.secs if n.startswith('.rodata.str') or n == '.rodata']
    plan = json.load(open(path + '.plan.json'))
    cache = {}
    for s in plan:
        i = bisect.bisect_right(st, s['addr']) - 1
        b, e = st[i], st[i + 1] if i + 1 < len(st) else st[i] + 0x4000
        if b not in cache:
            o = lib.off(b); cache[b] = strings_in(d[o:o + (e - b)], b, lib.off, d, ro)
        s['strings'] = cache[b]; s['fn'] = b
    return plan


def main(wname, lpath):
    W = win_sites(wname); L = lin_sites(lpath)
    # string rarity across all site functions of both platforms
    freq = collections.Counter()
    for P in (W, L):
        seen = {}
        for s in P: seen[s['fn']] = s['strings']
        for S in seen.values(): freq.update(S)
    wf = collections.defaultdict(list)
    for s in W: wf[s['fn']].append(s)
    wfs = {fn: v[0]['strings'] for fn, v in wf.items()}
    lf = collections.defaultdict(list)
    for s in L: lf[s['fn']].append(s)
    report = []; stats = collections.Counter()
    for fn, sl in sorted(lf.items()):
        S = lf[fn][0]['strings']
        rare = {x for x in S if freq[x] <= 4}
        best, score = None, 0
        for wfn, WS in wfs.items():
            sc = len(rare & WS)
            if sc > score: best, score = wfn, sc
        lacts = collections.Counter(s['act'] for s in sl)
        if not best or score < 1:
            stats['no match'] += len(sl)
            report.append(('NOMATCH', fn, sl, None, sorted(S, key=lambda x: freq[x])[:4]))
            continue
        wacts = collections.Counter(s['act'] for s in wf[best])
        ok = (set(lacts) == set(wacts))
        stats['agree' if ok else 'differ'] += len(sl)
        if not ok:
            report.append(('DIFF', fn, sl, (best, wf[best]), sorted(rare & wfs[best], key=lambda x: freq[x])[:3]))
    print('%s vs %s: Linux sites %d, Windows sites %d, %s' % (lpath, wname, len(L), len(W), dict(stats)))
    out = []
    for kind, fn, sl, w, strs in report:
        out.append('== %s linux fn %x  strings: %s' % (kind, fn, ' || '.join(x[:60] for x in strs)))
        for s in sl:
            out.append('   L %x %-5s %-5s %-9s %s | %s' % (s['addr'], s['act'], s['const'], s['mn'], s['why'][:40],
                       '; '.join('%s %s' % (m, o) for _, _, m, o in s['next'][:4])))
        if w:
            for s in w[1]:
                out.append('   W %x %-5s %-5s %-9s %s | %s' % (s['addr'], s['act'], s['const'], s['mn'], s['why'][:40],
                           '; '.join('%s %s' % (m, o) for _, _, m, o in s['next'][:4])))
    open(lpath + '.xcheck.txt', 'w').write('\n'.join(out) + '\n')
    print('   report:', lpath + '.xcheck.txt', len(report), 'functions')


if __name__ == '__main__':
    main(sys.argv[1], sys.argv[2])
