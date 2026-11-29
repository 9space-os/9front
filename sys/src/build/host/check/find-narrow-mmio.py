#!/usr/bin/env python3
"""
Find volatile loads gcc made narrower than their type: a register of a
device read as a byte or a halfword where the source reads 32 bits (gcc 16
on x86 turns `mmio[R] & 0xFF' stored into a field into a byte load even
through a volatile pointer; xHCI wants dword access). gcc does not promise
the width of a volatile access, so device registers are read through
accessors that it cannot narrow (mmio32r and friends, port/portfns.h);
this finds the places that still are not.

Each C file of a kernel manifest (sys/src/9/*/build.json; every one of its
configurations) is compiled as build.exe compiles it -- its arch's compiler
(TOOLPREFIX: arm64 aarch64-linux-musl-, riscv64 riscv64-linux-gnu-), its
Cflags and those of its Include files -- into a temporary directory (the
tree's objects stay as they are), with -fdump-tree-optimized-lineno. The
dump gives, for each source line, its volatile loads and their types'
widths; the object's disassembly (the arch's objdump -dl) the memory reads
at that line and theirs. A line with fewer full-width reads than volatile
loads, and narrower ones, is reported.

Loads by arch: x86 by the operand size (suffix or register), arm64's
ldr/ldur/ldp/ldar/ldxr families by their suffix (b, h, sb, sh, sw) or
register (w 4, x 8), riscv64's lb/lbu, lh/lhu, lw/lwu, ld (and their
compressed c. forms).

usage: sys/src/build/host/check/find-narrow-mmio.py [-j N] [manifest ...]
	(default: every kernel manifest, sys/src/9/{pc,pc64,arm64,riscv64}/build.json
	that exists; exit 1 if anything was found or a manifest could not be
	checked (no compiler, an arch not built while others are), 2 if no kernel
	is built at all; the configurations checked are printed, each with its
	lines of volatile loads and how many the disassembly meets in full)
"""
import collections, concurrent.futures, json, os, re, shutil, subprocess, sys, tempfile

ROOT = subprocess.run(['git', '-C', os.path.dirname(os.path.abspath(__file__)), 'rev-parse', '--show-toplevel'],
	capture_output=True, text=True, check=True).stdout.strip()

# widths of the types volatile loads have in the dumps
WIDTH = {
	'unsigned char': 1, 'char': 1, 'signed char': 1, 'uchar': 1, 'u8int': 1, '_Bool': 1,
	'short unsigned int': 2, 'short int': 2, 'ushort': 2, 'u16int': 2, 'short': 2,
	'unsigned int': 4, 'int': 4, 'uint': 4, 'u32int': 4, 'ulong': 4, 's32int': 4,
	'long unsigned int': 8, 'long int': 8, 'u64int': 8, 'uvlong': 8, 'vlong': 8,
	'long long unsigned int': 8, 'long long int': 8, 'uintptr': 8, 's64int': 8,
}

DECL = re.compile(r'^\s+(?:volatile\s+)?([A-Za-z_][\w ]*?)\s+(_\d+);$')
VLOAD = re.compile(r'^\s+(?:\[[^\]]*\]\s*)?(_\d+)\s*=\{v\}\s*\[([^:\]]+):(\d+):\d+\]')
FUNC = re.compile(r'^;; Function (\S+)')

REG = {}
for r in ('ax', 'bx', 'cx', 'dx', 'si', 'di', 'bp', 'sp'):
	REG['%r' + r] = 8; REG['%e' + r] = 4; REG['%' + r] = 2
for r in ('al', 'bl', 'cl', 'dl', 'ah', 'bh', 'ch', 'dh', 'sil', 'dil', 'bpl', 'spl'):
	REG['%' + r] = 1
for n in range(8, 16):
	REG['%%r%d' % n] = 8; REG['%%r%dd' % n] = 4; REG['%%r%dw' % n] = 2; REG['%%r%db' % n] = 1
SUFFIX = {'b': 1, 'w': 2, 'l': 4, 'q': 8}
INSN = re.compile(r'^\s*[0-9a-f]+:\s+(\S+)\s+(.*)$')
LINE = re.compile(r'^(/\S+|\.\./\S+|[\w./-]+\.[ch]):(\d+)(?: \(discriminator \d+\))?$')


# -m32 (pc, 386): long and pointers have 4 bytes
WIDTH32 = dict(WIDTH, **{'long unsigned int': 4, 'long int': 4, 'uintptr': 4})

# a kernel manifest's directory -> its arch and the prefix of its tools, as
# build.exe's arch table (sys/src/cmd/build/build.go: TOOLPREFIX)
ARCH = {
	'pc': ('386', ''),
	'pc64': ('amd64', ''),
	'arm64': ('arm64', 'aarch64-linux-musl-'),
	'riscv64': ('riscv64', 'riscv64-linux-gnu-'),
}


def vloads(dump, width=WIDTH):
	"""(file, line) -> Counter(width) of the volatile loads in a dump"""
	out = collections.defaultdict(collections.Counter)
	types = {}
	for l in open(dump, errors='replace'):
		if FUNC.match(l):
			types = {}
			continue
		m = DECL.match(l)
		if m:
			types[m.group(2)] = m.group(1).strip()
			continue
		m = VLOAD.match(l)
		if m:
			w = width.get(types.get(m.group(1), ''), 0)
			if w > 1:
				out[(os.path.basename(m.group(2)), int(m.group(3)))][w] += 1
	return out


# arm64: the loads, by suffix; the width of a plain one is its register's
A64LOAD = re.compile(r'^(ldr|ldur|ldp|ldnp|ldar|ldapr|ldxr|ldaxr|ldtr|ldapur)(b|h|sb|sh|sw)?$')
A64SUF = {'b': 1, 'sb': 1, 'h': 2, 'sh': 2, 'sw': 4}
# riscv64: the integer loads (c.lw etc. are the same loads, compressed)
RVLOAD = {'lb': 1, 'lbu': 1, 'lh': 2, 'lhu': 2, 'lw': 4, 'lwu': 4, 'ld': 8}


def width_x86(op, args):
	if '(' not in args:
		return 0
	ops = re.split(r',(?![^(]*\))', args)
	mem = [i for i, o in enumerate(ops) if '(' in o]
	if not mem:
		return 0
	if op.startswith(('lea', 'call', 'jmp', 'nop', 'prefetch', 'clflush')):
		return 0
	if op.startswith(('mov', 'cmov')) and mem[0] == len(ops) - 1 and len(ops) > 1:
		return 0	# a store
	mz = re.match(r'^mov[sz]([bw])[wlq]?$', op)
	if mz:
		return SUFFIX[mz.group(1)]
	if op[-1] in SUFFIX and op[:-1] in ('mov', 'test', 'cmp', 'and', 'or', 'add', 'sub', 'xor'):
		return SUFFIX[op[-1]]
	for o in ops:
		o = o.strip()
		if o in REG:
			return REG[o]
	return 0


def width_arm64(op, args):
	m = A64LOAD.match(op)
	if not m or '[' not in args:
		return 0
	if m.group(2):
		return A64SUF[m.group(2)]
	r = args.split(',')[0].strip()
	return {'w': 4, 'x': 8}.get(r[:1], 0)	# s/d/q: floating point, not a register's


def width_riscv64(op, args):
	if '(' not in args:
		return 0
	return RVLOAD.get(op[2:] if op.startswith('c.') else op, 0)


WIDTHOF = {'386': width_x86, 'amd64': width_x86, 'arm64': width_arm64, 'riscv64': width_riscv64}


def reads(obj, arch, prefix):
	"""(file, line) -> list of widths of the memory reads in an object"""
	dis = subprocess.run([prefix + 'objdump', '-dl', '--no-show-raw-insn', obj], capture_output=True, text=True).stdout
	widthof = WIDTHOF[arch]
	out = collections.defaultdict(list)
	where = None
	for l in dis.splitlines():
		m = LINE.match(l.strip())
		if m:
			where = (os.path.basename(m.group(1)), int(m.group(2)))
			continue
		m = INSN.match(l)
		if not m or where is None:
			continue
		w = widthof(m.group(1), m.group(2).split('#')[0].strip() if arch in ('386', 'amd64') else m.group(2).split('//')[0].strip())
		if w:
			out[where].append(w)
	return out


def included(arch, inc):
	"""the Cflags of a manifest's Include files ($ARCH, $TOOLSET gcc), as build.exe adds them"""
	out = []
	for f in inc:
		f = ROOT + f.replace('$ARCH', arch).replace('$TOOLSET', 'gcc')
		if not os.path.exists(f):
			continue
		d = json.load(open(f))
		for b in (d if isinstance(d, list) else [d]):
			out += included(arch, b.get('Include', [])) + b.get('Cflags', [])
	return out


def manifest(path):
	"""the manifest's directory, its arch and tool prefix, and each kernel configuration"""
	dir = os.path.dirname(os.path.abspath(path))
	if os.path.basename(dir) not in ARCH:
		sys.exit('%s: no arch for %s' % (path, os.path.basename(dir)))
	arch, prefix = ARCH[os.path.basename(dir)]
	d = json.load(open(path))
	confs = [b for b in (d if isinstance(d, list) else [d]) if 'SourceFiles' in b and 'Cflags' in b]
	if not confs:
		sys.exit('%s: no kernel manifest' % path)
	for b in confs:
		b['Cflags'] = included(arch, b.get('Include', [])) + b['Cflags']
	return dir, arch, prefix, confs


def check(dir, arch, prefix, cflags, src, tmp):
	base = os.path.join(tmp, os.path.basename(src)[:-2])
	cmd = [prefix + 'gcc', '-std=c11', '-c', '-I', ROOT + '/' + arch + '/include', '-I', ROOT + '/sys/include', '-I', '.'] + \
		cflags + ['-fdump-tree-optimized-lineno', '-dumpdir', base + '-', '-o', base + '.o', src]
	r = subprocess.run(cmd, cwd=dir, capture_output=True, text=True)
	if r.returncode != 0:
		return src, None, r.stderr.strip().splitlines()[-1:], (0, 0)
	dumps = [f for f in os.listdir(tmp) if f.startswith(os.path.basename(base) + '-') and f.endswith('.optimized')]
	if not dumps:
		return src, None, ['no dump'], (0, 0)
	vl = vloads(os.path.join(tmp, dumps[0]), WIDTH32 if arch == '386' else WIDTH)
	rd = reads(base + '.o', arch, prefix)
	bad = []
	met = 0
	for (f, line), want in sorted(vl.items()):
		got = rd.get((f, line), [])
		ok = True
		for w, n in sorted(want.items()):
			full = sum(1 for x in got if x >= w)
			narrow = sorted(x for x in got if x < w)
			if full < n:
				ok = False
			if full < n and narrow:
				bad.append('%s:%d: %d volatile %d-byte load(s), %d read(s) that wide, narrower: %s' %
					(f, line, n, w, full, ' '.join(map(str, narrow))))
		met += ok
	return src, bad, None, (len(vl), met)


def main():
	args = sys.argv[1:]
	jobs = os.cpu_count() or 4
	if args[:1] == ['-j']:
		jobs = int(args[1]); args = args[2:]
	paths = args or [ROOT + '/sys/src/9/%s/build.json' % k for k in ARCH
		if os.path.exists(ROOT + '/sys/src/9/%s/build.json' % k)]
	found = 0
	checked, unbuilt = [], []
	for p in paths:
		dir, arch, prefix, confs = manifest(p)
		tools = [t for t in (prefix + 'gcc', prefix + 'objdump') if shutil.which(t) is None]
		if tools:
			print('%s: not checked: no %s' % (p, ' '.join(tools)))
			found = 1
			continue
		seen = set()
		for b in confs:
			for c in b.get('Pre', []):	# pc64's copies of pc's sources, as the build makes them
				if c.startswith('cp '):
					subprocess.run(c.split(), cwd=dir)
			srcs = [s for s in b['SourceFiles'] if s.endswith('.c') and (s, tuple(b['Cflags'])) not in seen]
			seen.update((s, tuple(b['Cflags'])) for s in srcs)
			missing = [s for s in srcs if not os.path.exists(os.path.join(dir, s))]
			if missing:
				unbuilt.append('%s (%s: %s missing)' % (p, b.get('Name', '?'), missing[0]))
				continue
			tmp = tempfile.mkdtemp(prefix='narrow-')
			try:
				nv = nmet = 0
				with concurrent.futures.ThreadPoolExecutor(jobs) as ex:
					for src, bad, err, (v, mt) in ex.map(lambda s: check(dir, arch, prefix, b['Cflags'], s, tmp), srcs):
						nv += v; nmet += mt
						if err:
							print('%s: not compiled: %s' % (src, ' '.join(err)))
							found = 1
						for l in bad or []:
							print('%s/%s' % (b.get('Name', arch), l))
							found = 1
			finally:
				shutil.rmtree(tmp)
			# the lines with volatile loads, and those its reads meet in full: a
			# parser that sees no loads would meet none and find nothing
			checked.append('%s/%s (%d of %d)' % (arch, b.get('Name', '?'), nmet, nv))
			if nv and nmet * 2 < nv:
				print('%s/%s: the disassembly meets only %d of %d volatile-load lines: its loads not parsed?' %
					(arch, b.get('Name', '?'), nmet, nv))
				found = 1
	if unbuilt and not checked:
		print('no build yet: %s' % '; '.join(unbuilt))
		sys.exit(2)
	for u in unbuilt:	# configured, not checked: no silent pass
		print('not checked, no build: %s' % u)
		found = 1
	print('checked (volatile-load lines met in full, of all): %s' % ', '.join(checked))
	sys.exit(found)


if __name__ == '__main__':
	main()
