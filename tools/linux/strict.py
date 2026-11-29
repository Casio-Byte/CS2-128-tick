"""Stricter time2tick check, usable on both Windows and Linux site lists.
A 64.0 site counts as time*rate only if 64.0 is a factor: the instruction itself is mulss/mulsd
with the constant, or it loads the constant into a register whose next use is a multiply.
If the loaded 64.0 is first added/subtracted/compared, it is an offset or a range bound."""
import re

MUL = ('mulss', 'mulsd', 'vmulss', 'vmulsd')
ADD = ('addss', 'addsd', 'subss', 'subsd', 'comiss', 'comisd', 'ucomiss', 'ucomisd', 'minss', 'maxss', 'minsd', 'maxsd',
       'cmpltss', 'cmpless', 'cmpnltss', 'cmpnless')


def first_use(reg, nxt):
    """mnemonic of the first instruction among nxt that reads reg; 'call' if a call comes first;
    None if reg is overwritten or not used"""
    for _, _, m, o in nxt:
        if m in ('call', 'jmp', 'ret'): return m
        parts = [p.strip() for p in o.split(',')]
        if not parts or not parts[0]: continue
        dst, srcs = parts[0], parts[1:]
        if reg in srcs or (dst == reg and m not in ('movss', 'movsd', 'movaps', 'movd', 'movq', 'xorps', 'pxor', 'cvtsi2ss', 'cvtsi2sd')):
            return m
        if dst == reg: return None      # overwritten before use
    return None


def is_factor(s):
    """False only when 64.0 is clearly not a factor: added/compared, or passed straight into a call"""
    m = s['mn']
    if m in MUL: return True
    if m in ADD: return False
    if m in ('movss', 'movsd'):
        reg = s['ops'].split(',')[0].strip()
        u = first_use(reg, s['next'][:10])
        if u in ADD or u == 'call': return False
        return True
    return True    # unknown shape: keep previous decision
