#!/usr/bin/env python3
"""A clock profile of the kernel (/proc/N/profile, as bytes: xd2bin.py) by
function and by crate. Usage: binprof.py ui.prof.bin <unstripped ui> [N]
The binary: the build's amd64/bin/ui, the same build as the machine's (a
stripped copy has the same text). Words of 32 bits, one per 8 bytes of text
from 0x400000 (amd64), the first the total; 10 ms ticks: 60 s give a usable
sample. Prints the top N functions (default 20) and a sum per crate."""
import collections
import os
import re
import struct
import subprocess
import sys

sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../../lib'))
import paths  # noqa: E402

A = os.path.join(paths.get('GCC_DIR'), 'build/amd64/cross/bin/x86_64-pc-plan9-addr2line')
F, B = sys.argv[1], sys.argv[2]
N = int(sys.argv[3]) if len(sys.argv) > 3 else 20
d = open(F, 'rb').read()
n = len(d) // 4
v = struct.unpack('<%dI' % n, d[:n * 4])
total = v[0]
pcs = [i for i in range(1, n) if v[i]]
out = []
for i in range(0, len(pcs), 400):
    args = ['0x%x' % (0x400000 + p * 8) for p in pcs[i:i + 400]]
    out += subprocess.run([A, '-f', '-C', '-e', B] + args, capture_output=True, text=True, check=True).stdout.split('\n')[:-1]
fn = collections.Counter()
for j, p in enumerate(pcs):
    fn[out[2 * j]] += v[p]
s = sum(v[p] for p in pcs) or 1
print('total ms', total, 'attributed', s)
for k, c in fn.most_common(N):
    print('%6d %5.1f%% %s' % (c, 100 * c / s, k[:110]))
# by crate: the first path component of each function (Rust's paths;
# <impl ...> and C functions as they come)
cr = collections.Counter()
for k, c in fn.items():
    m = re.match(r'^(?:<(?:dyn )?)?&?(?:mut )?([A-Za-z_][A-Za-z0-9_]*)::', k)
    cr[m.group(1) if m else ('?' if k.startswith('??') else 'C/' + k.split('(')[0][:30])] += c
print('by crate:')
for k, c in cr.most_common(25):
    print('%6d %5.1f%% %s' % (c, 100 * c / s, k))
