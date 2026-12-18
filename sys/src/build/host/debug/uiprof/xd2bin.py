#!/usr/bin/env python3
"""uiprof's /tmp/ui.prof.xd (xd -4x lines without the all-zero ones) back to
the profile's bytes: each line's words at its offset, the rest zero.
Usage: xd2bin.py ui.prof.xd ui.prof.bin"""
import re
import sys

out = bytearray()
for line in open(sys.argv[1]):
    f = line.split()
    if not f or not re.fullmatch(r'[0-9a-f]{7}', f[0]):
        continue
    off = int(f[0], 16)
    b = b''.join(bytes.fromhex(w) for w in f[1:] if re.fullmatch(r'(?:[0-9a-f]{2})+', w))
    if len(out) < off + len(b):
        out += bytes(off + len(b) - len(out))
    out[off:off + len(b)] = b
open(sys.argv[2], 'wb').write(out)
