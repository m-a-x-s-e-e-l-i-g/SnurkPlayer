"""Generate the window and transform constants for the pinned AAC fixed decoder."""
import hashlib
import math
import struct
from pathlib import Path

SIZES = (96,120,128,480,512,768,960,1024)
# AVTX scale_d for AAC-LC and SBR in the 7.1.6 fixed decoder. Other
# sizes and scales run FFmpeg's normal calculation.
def f32(x):
    return struct.unpack('<f', struct.pack('<f', x))[0]


TRANSFORMS = ((64,1.0), (64,-1.0), *((n,f32(128/n)) for n in SIZES), (1024,-1.0))


def sine(n):
    for i in range(n):
        angle = f32((i+0.5)*(math.pi/(2*n)))
        yield math.floor(f32(math.sin(angle))*2**31+0.5)


def factors(n, scale):
    half = n//2
    theta = (half if scale<0 else 0)+0.125
    for i in range(half):
        angle = (math.pi/2)*(i+theta)/half
        for v in (math.cos(angle), math.sin(angle)):
            x = round(f32(v * math.sqrt(abs(scale)) * 2**31))
            yield min(2**31-1, max(-2**31,x))


def install(root):
    # Reproduce all 9,328 words from the unmodified MIPS initialization
    # routines. Fail the build if host math rounds differently.
    digest = hashlib.sha256()
    def array(name, values):
        data = list(values)
        digest.update(struct.pack('<%di' % len(data), *data))
        return ('static const int '+name+'[] __attribute__((aligned(32))) = {\n'
                + ''.join(','.join(map(str, data[i:i+12]))+',\n' for i in range(0,len(data),12))
                + '};\n')

    windows = ''.join(array(f'sine_{n}_fixed', sine(n)) for n in SIZES)
    tables, branches = [], []
    for i,(n,scale) in enumerate(TRANSFORMS):
        tables.append(array(f'snurk_mdct_{i}', factors(n, scale)))
        branches.append(f'if (s->len == {n} && s->scale_d == {scale.hex()}) '
                        f'__builtin_memcpy(s->exp + off, snurk_mdct_{i}, sizeof(snurk_mdct_{i}));\nelse\n')
    if digest.hexdigest() != '2d1c42c8d6024ad6bcf18103d0ac86df35f2e3f9915fb08aa1e57119f621e05c':
        raise ValueError('AAC tables differ from reference MIPS decoder')

    window = root/'libavcodec/sinewin_fixed_tablegen.h'
    tx = root/'libavutil/tx_template.c'
    before = window.read_text()
    original = tx.read_text()
    start = '#if CONFIG_HARDCODED_TABLES'
    loop = '    for (int i = 0; i < len4; i++) {\n        const double alpha ='
    if before.count(start)!=1 or original.count(loop)!=1 or 'snurk_mdct_' in original:
        raise ValueError('Expected a clean FFmpeg 7.1.6 tree')
    end = before.index('#endif /* CONFIG_HARDCODED_TABLES */') + len('#endif /* CONFIG_HARDCODED_TABLES */')
    window.write_text(before[:before.index(start)] + '#define init_sine_windows_fixed()\n'
                      + windows + before[end:])
    # Only the int32 build uses these tables. Keep all other layouts and
    # all map-dependent permutation steps on the upstream path.
    block = '#if defined(TX_INT32)\n'+''.join(branches)+'#endif\n'
    decl = 'int TX_TAB(ff_tx_mdct_gen_exp)(AVTXContext *s, int *pre_tab)'
    if original.count(decl)!=1:
        raise ValueError('Missing MDCT initializer')
    arrays = '#if defined(TX_INT32)\n'+''.join(tables)+'#endif\n'
    tx.write_text(original.replace(decl, arrays+decl).replace(loop, block+loop))


if __name__ == '__main__':
    install(Path.cwd())
