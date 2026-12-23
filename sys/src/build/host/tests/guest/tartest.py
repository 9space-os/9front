#!/usr/bin/env python3
# the archives of tartest.rc: tartest.py DIR
import bz2, gzip, io, os, sys, tarfile

def archive(full):
    f = io.BytesIO()
    with tarfile.open(fileobj=f, mode='w', format=tarfile.USTAR_FORMAT) as t:
        i = tarfile.TarInfo('dir/hello')
        i.size, i.mode, i.mtime = 10, 0o755, 1700000000
        t.addfile(i, io.BytesIO(b'hello tar\n'))
    b = bytearray(f.getvalue())
    if full:    # as ocaml-tar: 8 digits, and linkflag '0' right after them
        b[148:156] = b'%08o' % int(bytes(b[148:154]), 8)
    return bytes(b)

d = sys.argv[1]
os.makedirs(d, exist_ok=True)
plain = archive(False)
for name, data in {
    'plain': plain, 'full': archive(True),
    'gz.tgz': gzip.compress(plain), 'gzhash': gzip.compress(plain),
    'bz.tbz': bz2.compress(plain), 'bzhash': bz2.compress(plain),
}.items():
    with open(os.path.join(d, name), 'wb') as f:
        f.write(data)
