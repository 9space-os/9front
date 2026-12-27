#!/usr/bin/env python3
"""writes flatevec.h: zlib streams of Python's zlib for t_flate.c"""
import zlib
def data(n, mod):
    return b'x'*n if mod == 0 else bytes((i*i//7) % mod for i in range(n))
out = ['/* written by flatevec.py */', 'typedef struct Vec Vec;', 'struct Vec\n{\n\tchar\t*name;\n\tint\tn;\n\tint\tmod;\n\tuchar\t*z;\n\tint\tnz;\n};']
tab = []
for name, n, mod, level, strategy in (
    ('empty', 0, 0, 6, zlib.Z_DEFAULT_STRATEGY), ('one', 1, 0, 6, zlib.Z_DEFAULT_STRATEGY),
    ('stored', 300, 251, 0, zlib.Z_DEFAULT_STRATEGY), ('fixed', 1000, 200, 9, zlib.Z_FIXED),
    ('dynamic', 1500, 90, 9, zlib.Z_DEFAULT_STRATEGY), ('huffman', 1000, 40, 6, zlib.Z_HUFFMAN_ONLY),
    ('rle', 90000, 0, 6, zlib.Z_RLE), ('long', 70000, 3, 9, zlib.Z_DEFAULT_STRATEGY)):
    c = zlib.compressobj(level, zlib.DEFLATED, 15, 9, strategy)
    z = c.compress(data(n, mod)) + c.flush()
    out.append(f'static uchar z{name}[] = {{')
    out += ['\t' + ' '.join(f'0x{b:02x},' for b in z[i:i+16]) for i in range(0, len(z), 16)] + ['};']
    tab.append(f'\t{{"{name}", {n}, {mod}, z{name}, sizeof z{name}}},')
out += ['static Vec vecs[] = {'] + tab + ['\t{nil},', '};', f'#define ADLERFF 0x{zlib.adler32(b"\xff"*100000):x}']
open('flatevec.h', 'w').write('\n'.join(out) + '\n')
