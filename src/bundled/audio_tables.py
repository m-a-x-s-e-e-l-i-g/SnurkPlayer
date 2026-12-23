"""Precompute the fixed AAC decoder's dequantization and KBD window tables."""
import math
import struct
from pathlib import Path


def dequant():
    # 13-bit magnitude, fixed-point scale 8192. Round to the nearest
    # integer using an exact comparison with the half-integer boundary.
    for i in range(8192):
        n = i**4 << 39
        y = int(math.cbrt(n))
        yield y + ((2*y+1)**3 < 8*n) - ((2*y-1)**3 > 8*n)


def kbd(size, alpha):
    # Evaluate I0(2 sqrt(x)) by its positive power series.
    scale = (math.pi * alpha / size)**2
    weights = []
    for i in range(size+1):
        x = i*(size-i)*scale
        v = term = 1.0
        for k in range(1, 80):
            term *= x/(k*k)
            v += term
            if term < 1e-18*v:
                break
        weights.append(v)
    total = math.fsum(weights)
    cumulative = 0.0
    for v in weights[:-1]:
        cumulative += v
        yield round(2147483647 * math.sqrt(cumulative/total))


def generate(out):
    def array(name, values):
        return 'const unsigned '+name+'[] = {\n'+''.join(
            ','.join(map(str, values[i:i+12]))+',\n' for i in range(0,len(values),12)
        )+'};\n'
    windows = [(1024,4),(128,6),(960,4),(120,6)]
    code = [array('ff_cbrt_tab_fixed', list(dequant())),
            'void ff_cbrt_tableinit_fixed(void){}\n']
    for n, a in windows:
        code.append('static '+array('window_'+str(n), list(kbd(n,a))))
    code += ['extern void __real_ff_kbd_window_init_fixed(int *,float,int);\n',
             'void __wrap_ff_kbd_window_init_fixed(int *dst,float alpha,int n){\n']
    for n,a in windows:
        code.append(f'    if(n=={n} && alpha=={a}.0f){{__builtin_memcpy(dst,window_{n},4*{n});return;}}\n')
    code.append('    __real_ff_kbd_window_init_fixed(dst,alpha,n);\n}\n')
    Path(out).write_bytes(''.join(code).encode('ascii'))
