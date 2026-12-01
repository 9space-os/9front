#!/usr/bin/env python3
"""
Find floating-point instructions in the riscv64 kernel where they are not
allowed. The kernel is built without floating point (rv64imac, lp64:
genkernel.py), and its trap path does not save the floating-point
registers: a kernel function that used them would corrupt the user
processes' (fpu.c saves them only at a context switch). klibmemdraw is the
exception: its riscv64.json builds with -march=rv64imafdc (lp64 ABI all
the same) because warp.c's allocmemimagekernel computes in double and no
soft-float libgcc exists for lp64 (the riscv64 libgcc is lp64d); the
kernel never calls that function (devdraw uses memlaffinewarp from the
same file), as pc64's -mno-sse kernel carries it as x87 code. This check
keeps the exception to that one function: a later gcc, or a new file in
libmemdraw, that puts floating point anywhere else fails it.

Checked: the objects of the kernel directory (sys/src/9/riscv64/*.o, every
configuration's) and the kernel libraries (riscv64/lib.gcc/klib*.a),
disassembled with riscv64-linux-gnu-objdump; a floating-point instruction
is a mnemonic beginning with f other than fence (fld, fsd, fadd.d,
fcvt..., fmv..., frcsr, fscsr, ...).

Allowed (ALLOWED below, by object and function): the user's state saved
and loaded (l.S's fpsaveregs, fploadregs), its control register (libc's
getfcr, setfcr) and allocmemimagekernel.

usage: sys/src/build/host/check/find-kernel-fp.py
	exit 0 if nothing else uses floating point, 1 if something does
	(listed: object, function, count), 2 if the riscv64 kernel is not built
"""
import glob, os, re, subprocess, sys

ROOT = subprocess.run(['git', '-C', os.path.dirname(os.path.abspath(__file__)), 'rev-parse', '--show-toplevel'],
	capture_output=True, text=True, check=True).stdout.strip()

# (object or archive name, function)
ALLOWED = {
	('l.o', 'fpsaveregs'), ('l.o', 'fploadregs'),
	('klibc.a', 'getfcr'), ('klibc.a', 'setfcr'),
	('klibmemdraw.a', 'allocmemimagekernel'),
}

FUNC = re.compile(r'^[0-9a-f]+ <([A-Za-z_]\w*)>:$')
INSN = re.compile(r'^\s*[0-9a-f]+:\s+(f[a-z0-9.]*)\s')

def main():
	files = sorted(glob.glob(os.path.join(ROOT, 'sys/src/9/riscv64/*.o')))
	files += sorted(glob.glob(os.path.join(ROOT, 'riscv64/lib.gcc/klib*.a')))
	if not files:
		print('find-kernel-fp: the riscv64 kernel is not built')
		return 2
	objdump = os.environ.get('OBJDUMP', 'riscv64-linux-gnu-objdump')
	found = {}
	for f in files:
		out = subprocess.run([objdump, '-d', '--no-show-raw-insn', f],
			capture_output=True, text=True)
		if out.returncode != 0:
			print('find-kernel-fp: %s: %s' % (f, out.stderr.strip()))
			return 1
		name, func = os.path.basename(f), None
		for l in out.stdout.splitlines():
			m = FUNC.match(l)
			if m:
				func = m.group(1)
				continue
			m = INSN.match(l)
			if m and not m.group(1).startswith('fence') and (name, func) not in ALLOWED:
				found[(name, func)] = found.get((name, func), 0) + 1
	for (name, func), n in sorted(found.items()):
		print('%s: %s: %d floating-point instructions' % (name, func, n))
	print('checked: %d objects and libraries of the riscv64 kernel' % len(files))
	return 1 if found else 0

sys.exit(main())
