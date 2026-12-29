#!/usr/bin/env python3
"""Generate the gcc build-tool manifests of APE's musl part,
sys/src/ape/lib/musl/musl[.386|.arm64|.riscv64].json: what musl gives APE (C99's float
and long double math, <fenv.h>, <complex.h>, the wide string functions and
<wctype.h>; and the engine of C99's printf and scanf, bridged to APE's FILE),
appended to libap.a; POSIX's regex (TRE) and fnmatch. Not built by 9front's own compilers (C99 in musl's
headers): gcc only, as 9front's gcc port's toolchain had it (its compat).

The sources per architecture are sys/src/build/gen/musl/<objtype>.list: musl's file
for each function libap does not have (an object of musl whose functions libap
has all is not there; amd64 and 386 as the toolchain chose them, comparing the
objects' symbols with libap's; arm64 and riscv64 the same functions, aarch64's
or riscv64's file where musl has one). The objects are x.musl.o (Objtag): beside libap's of the same
name. Entry points that libap or programs have under the same names are renamed
(-D): the engine's printf & co are reached through APE's (ap/gnu/stdio.c).
What musl's assembly defines beside its function (i386 floor.s is ceil too) and
libap has, sys/src/build/step/musl-localize.sh makes local after the archive is made.

usage: genmusl.py [--list]	(--list: $objtype's manifest, for genbuild.py)
"""
import json
import os
import sys

ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..', '..', '..', '..'))
DIR = 'sys/src/ape/lib/musl'
ARCHES = {'amd64': ('x86_64', ''), '386': ('i386', '.386'), 'arm64': ('aarch64', '.arm64'),
	'riscv64': ('riscv64', '.riscv64')}

# the tree's flags that make its ABI (/$ARCH/cflags.json, gcc.json), not the rest of
# them (-O0, -std=gnu17, -fno-builtin: they would come after musl's and win)
TREEFLAGS = ['-fno-pie', '-static', '-fno-stack-protector', '-D__plan9__', '-Ulinux',
	'-U__linux', '-U__linux__', '-U__gnu_linux__', '-g']
ARCHFLAGS = {
	'amd64': ['-mcmodel=small'],
	'386': ['-m32', '-march=pentium', '-mfpmath=387', '-mno-sse'],	# the stack's: /386/$TOOLSET.json
	'arm64': ['-fsigned-char', '-mno-outline-atomics'],
	'riscv64': ['-march=rv64gc', '-mabi=lp64d', '-mcmodel=medany', '-mno-relax', '-fsigned-char'],
}

# musl's CFLAGS_C99FSE, CFLAGS_AUTO (but -march), -D_XOPEN_SOURCE=700 (musl's Makefile)
CFLAGS = [
	'-std=c99', '-nostdinc', '-ffreestanding', '-fexcess-precision=standard',
	'-frounding-math', '-fno-strict-aliasing', '-Wa,--noexecstack', '-D_XOPEN_SOURCE=700',
	'-O2', '-fomit-frame-pointer', '-fno-unwind-tables',
	'-fno-asynchronous-unwind-tables', '-ffunction-sections', '-fdata-sections',
	'-Wno-pointer-to-int-cast', '-Werror=implicit-function-declaration', '-Werror=implicit-int',
	'-Werror=pointer-sign', '-Werror=pointer-arith', '-Werror=int-conversion',
	'-Werror=incompatible-pointer-types',
	# libap has its pow10(int) and signgam
	'-Dpow10=__musl_pow10', '-Dsigngam=__musl_signgam',
]

# musl's flags its configure takes only from a compiler that has them (tryflag):
# gcc's, and clang's names for the same checks; DIR/$TOOLSET.json, with the
# machine's /$ARCH/$TOOLSET.json (386's stack alignment)
CCFLAGS = {
	'gcc': ['-fno-align-jumps', '-fno-align-functions', '-fno-align-loops', '-fno-align-labels',
		'-fira-region=one', '-fira-hoist-pressure', '-freorder-blocks-algorithm=simple',
		'-fno-prefetch-loop-arrays', '-fno-tree-ch', '-Werror=discarded-qualifiers',
		'-Werror=discarded-array-qualifiers'],
	'clang': ['-fno-align-functions', '-Werror=incompatible-pointer-types-discards-qualifiers'],
}
INCLUDE = ['/$ARCH/$TOOLSET.json', '/' + DIR + '/$TOOLSET.json']

# the engine: its entry points as APE's ap/gnu/stdio.c and wstdio.c call them; what
# libap or the wide functions of ap/gnu have under the same names, out of the way
ENGINE = [
	'src/stdio/vfprintf.c', 'src/stdio/vsnprintf.c', 'src/stdio/vfscanf.c',
	'src/stdio/vsscanf.c', 'src/stdio/fprintf.c', 'src/stdio/fscanf.c',
	'src/stdio/snprintf.c', 'src/stdio/vfwprintf.c', 'src/stdio/vswprintf.c',
	'src/stdio/vfwscanf.c', 'src/stdio/vswscanf.c', 'src/stdio/__towrite.c',
	'src/stdio/__toread.c', 'src/stdio/__uflow.c', 'src/stdio/fwrite.c',
	'src/internal/floatscan.c', 'src/internal/intscan.c', 'src/internal/shgetc.c',
	'src/stdlib/strtod.c', 'src/stdlib/wcstod.c', 'src/stdlib/wcstol.c',
	'ape/bridge.c',
]
ENGINE_RENAMES = {
	'vfprintf': '__apecompat_mvfprintf_', 'vsnprintf': '__apecompat_mvsnprintf',
	'vsscanf': '__apecompat_mvsscanf', 'strtof': '__apecompat_mstrtof',
	'strtold': '__apecompat_mstrtold', 'vswprintf': '__apecompat_mvswprintf',
	'vswscanf': '__apecompat_mvswscanf', 'wctomb': '__apecompat_wctomb',
	'mbtowc': '__apecompat_mbtowc',
}
for n in ('fprintf', 'fscanf', 'fwrite', 'fwrite_unlocked', 'snprintf', 'strtod', 'vfscanf',
		'vfwprintf', 'vfwscanf', 'fputwc', 'fwide', 'getwc', 'ungetwc'):
	ENGINE_RENAMES[n] = '__musl_' + n

# POSIX's regex.h (musl's TRE, sys/include/ape/regex.h has its layout): its
# characters from APE's mbtowc for gcc's 32-bit wchar_t (libap's own mbtowc
# stores 16 bits); regerror's message untranslated (ape/lctrans.c)
REGEX = [
	'src/regex/regcomp.c', 'src/regex/regexec.c', 'src/regex/regerror.c',
	'src/regex/tre-mem.c', 'src/regex/fnmatch.c', 'ape/lctrans.c',
]
# strftime and strptime, with APE's one locale (ape/strftime.c); the zones and what
# sets errno are APE's (ap/gnu/calendar.c)
TIME = ['ape/strftime.c', 'ape/strptime.c']

REGEX_RENAMES = {'mbtowc': '__apecompat_mbtowc'}

# The machines whose long double is binary128: musl 1.2.6 has no binary128
# versions of these files (they return the double function); ld128/ (FreeBSD's
# msun, Arm's tgamma128; ld128/README) has them.  Each musl file and what is
# built in its place (several of musl's files are one there).
LD128_ARCHES = ('arm64', 'riscv64')
LD128 = {
	'src/math/expl.c': ['ld128/s_expl.c'], 'src/math/expm1l.c': [],
	'src/math/logl.c': ['ld128/s_logl.c'], 'src/math/log1pl.c': [],
	'src/math/log2l.c': [], 'src/math/log10l.c': [],
	'src/math/powl.c': ['ld128/e_powl.c'],
	'src/math/erfl.c': ['ld128/s_erfl.c'],
	'src/math/lgammal.c': ['ld128/e_lgammal_r.c', 'ld128/lgammal.c'],
	'src/math/tgammal.c': ['ld128/tgammal.c'],
	'src/math/sinhl.c': ['ld128/e_sinhl.c'], 'src/math/coshl.c': ['ld128/e_coshl.c'],
	'src/math/tanhl.c': ['ld128/s_tanhl.c'],
	'src/math/asinhl.c': ['ld128/s_asinhl.c'], 'src/math/acoshl.c': ['ld128/e_acoshl.c'],
}

def ld128(objtype, srcs):
	if objtype not in LD128_ARCHES:
		return srcs
	missing = sorted(set(LD128) - set(srcs))
	if missing:
		sys.exit('genmusl: %s.list lacks %s (LD128)' % (objtype, ' '.join(missing)))
	out = []
	for s in srcs:
		out += LD128.get(s, [s])
	return out

def manifests(objtype):
	march, sfx = ARCHES[objtype]
	srcs = ld128(objtype, open(os.path.join(ROOT, 'sys/src/build/gen/musl/%s.list' % objtype)).read().split())
	inc = ['arch/' + march, 'arch/generic', 'src/include', 'src/internal',
		'obj/%s/include' % march, 'include', 'src/time']
	flags = TREEFLAGS + ARCHFLAGS[objtype] + CFLAGS
	base = {
		'Install': '/$ARCH/lib.gcc/ape/',
		'Library': 'libap.a',
		'Append': True,
		'Objtag': 'musl',
		'IncludePath': inc,
		'Include': INCLUDE,
	}
	m = dict(base, Name='ape-lib-musl-libap.a',
		Pre=['bash /sys/src/build/step/gen-musl-bits.sh ' + march],
		Clean=['obj/%s/include/bits/*.h' % march],
		Cflags=flags, SourceFiles=srcs + TIME)
	r = dict(base, Name='ape-lib-musl-regex-libap.a',
		Cflags=flags + ['-D%s=%s' % kv for kv in sorted(REGEX_RENAMES.items())],
		SourceFiles=REGEX)
	e = dict(base, Name='ape-lib-musl-engine-libap.a',
		Cflags=flags + ['-D%s=%s' % kv for kv in sorted(ENGINE_RENAMES.items())],
		SourceFiles=ENGINE,
		# musl's names libap has too (i386 floor.s: ceil) local in its members
		Post=['bash /sys/src/build/step/musl-localize.sh'])
	return 'musl%s.json' % sfx, [m, r, e]

def main():
	objtype = os.environ.get('objtype', 'amd64')
	name, builds = manifests(objtype)
	if '--list' in sys.argv[1:]:
		print(os.path.join(DIR, name))
		return
	files = {}
	for ot in ARCHES:
		name, builds = manifests(ot)
		files[name] = builds
	for cc, f in CCFLAGS.items():
		files[cc + '.json'] = [{'Name': 'buildflags', 'Cflags': f}]
	for name, builds in files.items():
		s = json.dumps(builds, indent='\t') + '\n'
		p = os.path.join(ROOT, DIR, name)
		if not os.path.exists(p) or open(p).read() != s:
			open(p, 'w').write(s)
			print(os.path.join(DIR, name))

if __name__ == '__main__':
	main()
