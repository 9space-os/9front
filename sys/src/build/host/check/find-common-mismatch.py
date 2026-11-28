#!/usr/bin/env python3
"""
Globals declared with different sizes in what is linked together.

Plan 9 headers define globals (`int debug;' in dat.h): tentative
definitions, common symbols with -fcommon, which the linker merges into
one object, the largest.  That is right while every file means the same
variable.  When two files give one name different types (stats' old
`Machine *mach' against libmach's `Mach *mach = &mi386'), the program
gets one object, and a file that uses it as its own type writes past it
or reads what is not there.

An array declared without its size (`char srvpipe[];' in a header, the
definition `char srvpipe[64];' in one file) is a common of one element
with -fcommon; it is the same variable and no mismatch: the objects'
DWARF says so: an array type whose subrange has no upper bound (gcc) or
one element (clang completes such a declaration as C does at the end of
the file).  One element and a larger definition elsewhere is taken for
that case.

Checks, after a build, at the tree's root:
  - each library of $objtype/lib.gcc: a common whose size differs between
    its members or from a member's definition;
  - each program of the cmds manifests whose objects and binary are
    $objtype's (the arches share the source directories' objects): the size its installed binary
    holds for a common of its objects must be the largest size its own
    objects give it (a library's definition of another size took it
    over), and its own objects must agree.

usage: find-common-mismatch.py [-v]
   env: objtype (amd64), NM, READELF, AR (the host's)
exit 1 if any is found
"""
import collections, json, os, re, subprocess, sys, tempfile

objtype = os.environ.get('objtype', 'amd64')
SUFFIX = '' if objtype == 'amd64' else '.' + objtype
LIBDIR = '%s/lib.gcc' % objtype
NM = os.environ.get('NM', 'nm')
READELF = os.environ.get('READELF', 'readelf')
AR = os.environ.get('AR', 'ar')
verbose = '-v' in sys.argv[1:]

MACHINE = {'amd64': 62, '386': 3, 'arm64': 183, 'riscv64': 243}.get(objtype)
def ourarch(path):
	"""whether an object is $objtype's: the arches share the source directories' objects,
	so a directory holds the last arch built there"""
	try:
		with open(path, 'rb') as f:
			h = f.read(20)
	except OSError:
		return False
	return h[:4] == b'\x7fELF' and int.from_bytes(h[18:20], 'little') == MACHINE

def nmsyms(path):
	"""name -> set of (kind, size, where); kind C (common) or D (a definition with a size)"""
	p = subprocess.run([NM, '-A', '-S', '-P', path], capture_output=True, text=True, errors='replace')
	r = collections.defaultdict(set)
	for l in p.stdout.splitlines():
		# nm -P -A: "file[member]: name type value size"
		m = re.match(r'(.*?): (\S+) ([A-Za-z]) \S+ (\S+)$', l)
		if not m:
			continue
		where, name, t, size = m[1], m[2], m[3], int(m[4], 16)
		if t == 'C':
			r[name].add(('C', size, where))
		elif t in 'DBRGSV':
			r[name].add(('D', size, where))
	return r

_dwarf = {}
def incomplete(where, name):
	"""whether the object (file or archive[member]) declares name as an array without its size"""
	key = (where, name)
	if key in _dwarf:
		return _dwarf[key]
	m = re.match(r'(.*)\[(.*)\]$', where)
	if m:	# an archive member, read alone (readelf's "File:" lines of an archive go to stderr or stdout, by version)
		with tempfile.NamedTemporaryFile(suffix='.o') as t:
			t.write(subprocess.run([AR, 'p', m[1], m[2]], capture_output=True).stdout)
			t.flush()
			out = subprocess.run([READELF, '--debug-dump=info', t.name], capture_output=True, text=True, errors='replace').stdout
	else:
		out = subprocess.run([READELF, '--debug-dump=info', where], capture_output=True, text=True, errors='replace').stdout
	# DIEs: offset -> (tag, {attr: value}, [child offsets]); children by nesting level
	dies, stack = {}, []
	cur = None
	for l in out.splitlines():
		d = re.match(r'\s*<(\d+)><([0-9a-f]+)>: Abbrev Number: (\d+)(?: \((DW_TAG_\w+)\))?', l)
		if d:
			lvl, off = int(d[1]), int(d[2], 16)
			if d[3] == '0':	# end of a sibling list
				stack = stack[:lvl]
				cur = None
				continue
			cur = (d[4], {}, [])
			dies[off] = cur
			stack = stack[:lvl]
			if stack:
				stack[-1][2].append(off)
			stack.append(cur)
			continue
		a = re.match(r'\s*<[0-9a-f]+>\s+(DW_AT_\w+)\s*:\s*(.*)$', l)
		if a and cur is not None:
			cur[1][a[1]] = a[2]
	res = False
	for tag, at, _ in dies.values():
		if tag != 'DW_TAG_variable' or not at.get('DW_AT_name', '').endswith(' ' + name) and at.get('DW_AT_name') != name:
			continue
		t = at.get('DW_AT_type')
		for _ in range(8):	# through typedefs and qualifiers
			if not t:
				break
			ref = re.search(r'<0x([0-9a-f]+)>', t)
			die = dies.get(int(ref[1], 16)) if ref else None
			if die is None:
				break
			if die[0] == 'DW_TAG_array_type':
				subs = [dies[c] for c in die[2] if c in dies and dies[c][0] == 'DW_TAG_subrange_type']
				if subs:
					b = subs[0][1]
					# gcc: no bound; clang completes it to one element, as C does at the end of the file
					res = ('DW_AT_upper_bound' not in b and 'DW_AT_count' not in b) or \
						b.get('DW_AT_count', '').strip() == '1' or b.get('DW_AT_upper_bound', '').strip() == '0'
				break
			if die[0] in ('DW_TAG_typedef', 'DW_TAG_const_type', 'DW_TAG_volatile_type'):
				t = die[1].get('DW_AT_type')
				continue
			break
		if res:
			break
	_dwarf[key] = res
	return res

def real(entries, name):
	"""the entries without the declarations of an array without its size"""
	return {e for e in entries if not (e[0] == 'C' and incomplete(e[2], name))}

def mismatch(entries, name):
	"""commons of differing sizes, or a common of another size than the definition"""
	if not any(k == 'C' for k, _, _ in entries) or len({s for _, s, _ in entries}) < 2:
		return False
	r = real(entries, name)
	return len({s for _, s, _ in r}) > 1

def show(what, name, entries):
	return '%s: %s: %s' % (what, name, ', '.join(sorted('%s %s %d' % (os.path.basename(w), k, s) for k, s, w in entries)))

bad = []
libs = sorted(os.path.join(LIBDIR, f) for f in os.listdir(LIBDIR) if f.endswith('.a')) if os.path.isdir(LIBDIR) else []
for l in libs:
	for name, e in nmsyms(l).items():
		if mismatch(e, name):
			bad.append(show(l, name, e))

manifest = 'cmds%s.json' % SUFFIX
nprog = nother = 0
for top in ('sys/src/cmd', 'sys/src/games'):
	for dp, _, fs in os.walk(top):
		if manifest not in fs:
			continue
		for e in json.load(open(os.path.join(dp, manifest))):
			if 'Library' in e or not e.get('Install'):
				continue
			inst = e['Install'].replace('$ARCH', objtype).lstrip('/')
			shared = [os.path.splitext(f)[0] + '.o' for f in e.get('SourceFiles', [])]
			cmds = [os.path.splitext(f)[0] for f in e.get('SourceFilesCmd', [])]
			units = [(c, [c + '.o'] + shared) for c in cmds] or [(e.get('Program'), shared)]
			for prog, objs in units:
				objs = [os.path.join(dp, o) for o in objs]
				binary = os.path.join(inst, prog or '')
				if not prog or not objs or not all(ourarch(o) for o in objs) or not ourarch(binary):
					nother += 1
					continue
				nprog += 1
				own = collections.defaultdict(set)
				for o in objs:
					for name, s in nmsyms(o).items():
						own[name] |= s
				commons = {n: s for n, s in own.items() if any(k == 'C' for k, _, _ in s)}
				if not commons:
					continue
				final = {n: s for n, s in nmsyms(binary).items() if n in commons}
				for name, s in commons.items():
					if mismatch(s, name):
						bad.append(show(binary + ' (its objects)', name, s))
						continue
					r = real(s, name)
					if not r:	# only declarations: the definition is a library's
						continue
					want = max(sz for _, sz, _ in r)
					got = {sz for _, sz, _ in final.get(name, set())}
					if got and got != {want}:
						bad.append('%s: %s: %d bytes in the binary, %d in its objects (%s)' % (binary, name, max(got), want,
							', '.join(sorted('%s %s %d' % (os.path.basename(w), k, sz) for k, sz, w in s))))
for b in bad:
	print(b)
print('%d libraries, %d programs (%d skipped: not built, or objects of another arch): %d mismatches' % (len(libs), nprog, nother, len(bad)), file=sys.stderr)
sys.exit(1 if bad else 0)
