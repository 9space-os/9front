#!/usr/bin/env python3
"""apeheaders.py: what of APE's headers a toolchain was compiled over.

  apeheaders.py sum TREE ARCH          a line "sha256 path" for each of ARCH's APE headers
  apeheaders.py check TREE ARCH FILE   FILE (sum's output of an earlier build) against the
                                       headers as they are: prints each that differs,
                                       status 1 when one does

The sums are of the text without comments and with white space collapsed (strings as they
are): a new comment or a new file time makes no program stale, a changed structure,
macro or declaration does.  toolchain/gcc's and toolchain/clang's build.sh keep sum's
output, taken before they compile, beside what they built (out/ARCH/apeheaders.STAGE);
guest/stage-dist.sh checks it.

APE's headers are its own, as branch gcc has them (9front's and the port's): not what
other parts install beside them on main (Mesa's vulkan, EGL, GL; SDL3, GLFW, freetype2,
Wayland's, libffi's, libui's ui.hh), which gcc, binutils, clang and lld never include.
APE's own on main alone (epoll, timerfd: gnu/) come with a new libap.a, which stage-dist
looks at itself.  Without the branch: all of them."""
import hashlib, os, re, subprocess, sys

# a string or character constant (kept), or a comment
TOKEN = re.compile(r'''("(?:\\.|[^"\\\n])*"|'(?:\\.|[^'\\\n])*')|/\*.*?\*/|//[^\n]*|[ \t\r\f\v]+''', re.S)

def text(s):
	s = TOKEN.sub(lambda m: m.group(1) or ' ', s)
	return '\n'.join(l for l in (l.strip() for l in s.split('\n')) if l)

def headers(tree, arch):
	dirs = ['sys/include/ape', arch + '/include/ape']
	r = subprocess.run(['git', '-C', tree, 'ls-tree', '-r', '--name-only', 'gcc', '--'] + dirs,
		capture_output=True, text=True)
	if r.returncode == 0 and r.stdout:
		names = r.stdout.split('\n')
	else:
		names = [os.path.relpath(os.path.join(d, f), tree)
			for top in dirs for d, _, fs in os.walk(os.path.join(tree, top)) for f in fs]
	return sorted(n for n in names if n and os.path.isfile(os.path.join(tree, n)))

def sums(tree, arch):
	out = {}
	for n in headers(tree, arch):
		with open(os.path.join(tree, n), encoding='latin-1') as f:
			out[n] = hashlib.sha256(text(f.read()).encode('latin-1')).hexdigest()
	if not out:
		sys.exit('apeheaders: no APE headers of %s in %s' % (arch, tree))
	return out

def main(a):
	if len(a) == 3 and a[0] == 'sum':
		for n, h in sums(a[1], a[2]).items():
			print(h, n)
		return 0
	if len(a) == 4 and a[0] == 'check':
		now = sums(a[1], a[2])
		with open(a[3]) as f:
			was = {n: h for h, n in (l.split() for l in f)}
		diff = sorted(n for n in now.keys() | was.keys() if now.get(n) != was.get(n))
		for n in diff:
			print(n)
		return 1 if diff else 0
	print('usage: apeheaders.py sum TREE ARCH | check TREE ARCH FILE', file=sys.stderr)
	return 2

if __name__ == '__main__':
	sys.exit(main(sys.argv[1:]))
