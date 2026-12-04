"""
The kernel configurations of sys/src/9/*/build.json and whether the build
has made each one's generated files, for the checks that compile the
kernels' sources themselves (find-dropped-volatile.py, find-narrow-mmio.py).

A configuration's sources include files only a build of its arch makes:
build.exe's <conf>.c and errstr.h (from Config), kernelgen's .i and .h
(its Clean list: rebootcode.i, apbootstrap.i, radeon.h, ...). A tree built
for amd64 alone has none of them for pc, arm64 or riscv64: those
configurations are not built, not broken.
"""
import json, os, subprocess

def confs(kdir):
	"""the configurations of a kernel directory's build.json (riscv64: one per board)"""
	m = json.load(open(os.path.join(kdir, 'build.json')))
	return [b for b in (m if isinstance(m, list) else [m]) if 'SourceFiles' in b]


def precopy(kdir, b):
	"""pc64's copies of pc's sources, as the build makes them (its Pre steps cp)"""
	for c in b.get('Pre', []):
		if c.startswith('cp '):
			subprocess.run(c.split(), cwd=kdir)


def missing(kdir, b, srcs=None):
	"""the first file a build of the configuration makes or needs that is not there, or None"""
	gen = [b.get('Name', '') + '.c', 'errstr.h'] + [f for f in b.get('Clean', []) if f.endswith(('.i', '.h'))]
	srcs = [s for s in b['SourceFiles'] if s.endswith('.c')] if srcs is None else srcs
	for f in gen + srcs:
		if f and not os.path.exists(os.path.join(kdir, f)):
			return f
	return None
