#!/bin/bash
# static: source-level checks of the gcc port, no build needed
. "$(dirname "$0")/../lib.sh"
cd "$ROOT"

# 1. manifests are what the generators produce from 9front's mkfiles,
#    for every arch (objtype=386, arm64, riscv64: the .<arch>.json ones),
#    the kernels' too (genkernel.py pc, arm64, riscv64; pc64's is hand-made)
manifests(){
	# every architecture's: a new library or program changes all of them
	local files="$(ls sys/src/libc/libc*.json sys/src/libc/*/build.json)
		$(ls sys/src/lib*/lib*.json) $(find sys/src/cmd sys/src/games sys/src/ape -name 'cmds*.json')
		$(ls sys/src/build/build*.json) sys/src/9/pc/build.json sys/src/9/arm64/build.json
		sys/src/9/riscv64/build.json $(ls sys/src/ape/lib/musl/musl*.json)"
	for f in $files; do cp "$f" "$TMPD/$(echo $f | tr / _)"; done
	local a
	for a in amd64 386 arm64 riscv64; do
		objtype=$a python3 sys/src/build/gen/genlibc.py >/dev/null && objtype=$a python3 sys/src/build/gen/genlibs.py >/dev/null &&
			objtype=$a python3 sys/src/build/gen/gencmds.py >/dev/null && objtype=$a python3 sys/src/build/gen/genbuild.py >/dev/null &&
			objtype=$a python3 sys/src/build/gen/genmusl.py >/dev/null || return 1
	done
	objtype=386 python3 sys/src/build/gen/genkernel.py pc >/dev/null &&
		objtype=arm64 python3 sys/src/build/gen/genkernel.py arm64 >/dev/null &&
		objtype=riscv64 python3 sys/src/build/gen/genkernel.py riscv64 >/dev/null || return 1
	local bad=0
	for f in $files; do
		if ! cmp -s "$f" "$TMPD/$(echo $f | tr / _)"; then
			echo "$f differs from its generator's output"; bad=1
			cp "$TMPD/$(echo $f | tr / _)" "$f"	# leave the tree as it was
		fi
	done
	# a generator that made a file not checked in (.opencode/: other tooling)
	[ -z "$(git status --porcelain -- '*.json' ':!.opencode' | grep '^??')" ] || { git status --porcelain -- '*.json' ':!.opencode' | grep '^??'; bad=1; }
	return $bad
}
check "manifests match sys/src/build/gen/gen{libc,libs,cmds,build,kernel,musl}.py (amd64, 386, arm64, riscv64)" manifests

# 1b. the LinuxKPI's manifests are what sys/src/build/linux/genbuild.py writes
#     (it reads Linux's GPL Makefiles from the Linux tree, LINUX of paths.env:
#     without it the check fails and says so)
check "manifests match sys/src/build/linux/genbuild.py" python3 sys/src/build/linux/genbuild.py -n

# 1c. no GPL text of Linux in our LinuxKPI (kpi/, replace/): sys/src/build/linux/provenance.py
#     against LINUX and LINUX_OLD of paths.env (linux-7.3.1, linux-6.6): without
#     them the check fails and says what is missing
check "LinuxKPI holds no GPL text of Linux (sys/src/build/linux/provenance.py --check)" \
	python3 sys/src/build/linux/provenance.py --check

# 2. no 32-bit ulong compared against a 64-bit all-ones UL or L literal
#    (sys/src/build/host/fix/fixulongmax.py): ~0UL, ~0ul, -1UL, ~0L in a
#    comparison, or a macro that is one (dhcp.h's Lforever, snoopy's
#    ANYPORT); marked GCC port lines are the fixed ones, an enum's value
#    (venti's Unspecified) is clang's -Wtautological-constant-out-of-range-compare's
ulongmax(){
	! git grep -nP '[!=]=\s*\(?(~0|-1)[uU]?[lL]\b(?![lL])|(~0|-1)[uU]?[lL]\b(?![lL])\s*[!=]=|^#define\s+\w+\s+\(?(~0|-1)[uU]?[lL]\)?\s*($|/)' -- \
		'sys/src/9/*.[ch]' 'sys/src/lib*.[ch]' 'sys/src/cmd/*.[ch]' 'sys/src/games/*.[ch]' |
		grep -vE "sys/src/cmd/(cc|[5678kqv][ac]|gs)/|sys/src/9/xen/" | grep -v 'GCC port'
}
check "no ulong == / != a 64-bit ~0UL, -1UL, ~0L (kernel, libraries, commands)" ulongmax

# 2a. the same literal under a shift or cut to a 32-bit type: kencc's ~0UL>>1
#     is 2^31-1, gcc's 2^63-1, (int)(~0UL>>1) is -1 (libpcm's MAXINT made
#     every resampled stream silent, tftpd refused every tsize, vmx's PCI
#     masks were all ones, libmach's IBM() masks wrong); ~0U is 32 bits for both
ulongshift(){
	! git grep -nP '\(?(~0|-1)[uU][lL]\)?\s*(>>|<<)|\((int|uint|ulong|u32int|s32int|long)\)\s*\(?\s*\(?(~0|-1)[uU][lL]\b(?![lL])' -- \
		'sys/src/9/*.[ch]' 'sys/src/lib*.[ch]' 'sys/src/cmd/*.[ch]' 'sys/src/games/*.[ch]' 'sys/src/ape/*.[ch]' |
		grep -vE "sys/src/cmd/(cc|[5678kqv][ac]|gs)/|sys/src/9/(xen|teg2)/|sys/src/ape/lib/musl/" | grep -v 'GCC port'
}
check "no 64-bit ~0UL, -1UL shifted or cut to 32 bits (kernel, libraries, commands, APE)" ulongshift

# 3. explicit casts to an unnamed member's type: gcc does not adjust the
#    address like 8c; every remaining cast must be reviewed (allow list)
casts(){
	python3 sys/src/build/host/check/find-embedded-casts.py sys/src/lib* sys/src/cmd sys/src/9/port \
		sys/src/9/pc sys/src/9/ip | grep -v '^	' | sed 's/:[0-9]*:/:/' | sort -u > "$TMPD/casts"
	comm -23 "$TMPD/casts" <(sort -u sys/src/build/host/tests/static/embedded-casts.allow) | grep . && return 1
	return 0
}
check "no unreviewed casts to embedded member types" casts

# 3b. casts the port added relative to 9front: only pointer-to-pointer
#     ones (void** -> T**, which gcc requires) and documented ones
#     (/* GCC port: ... */, e.g. union members, or a 9front fix marked
#     /* patch-upstream N */) may remain; member
#     conversions must stay implicit as in 9front (gcc's
#     -fplan9-extensions does them right, an explicit cast does not)
addedcasts(){
	# the script's own failure fails the check (a pipe would hide it)
	out=$(python3 sys/src/build/host/check/find-added-casts.py) || return 1
	printf '%s\n' "$out" | grep -v '\*\*)' | grep -v 'GCC port' | grep -v 'patch-upstream [0-9]' | grep . && return 1
	return 0
}
check "no casts added to 9front sources except T** conversions" addedcasts
check "mouse.h embeds Mouse like 9front" grep -qP '^\tMouse;' sys/include/mouse.h

# 3c. member paths must not lose a level against 9front (clunkq.q.head ->
#     clunkq.head changed the kernel's closeproc logic)
check "no member path shortened against 9front" python3 sys/src/build/host/check/find-shortened-members.py

# 4. enumerators with a vlong value: kencc keeps the type, gcc makes them int
enums(){
	python3 - sys/src/lib* sys/src/cmd sys/src/9/port sys/src/9/pc sys/src/9/ip <<'PY'
import os, re, sys
bad = 0
for d in sys.argv[1:]:
	for dp, _, fs in os.walk(d):
		for f in fs:
			if not f.endswith(('.c', '.h')):
				continue
			p = os.path.join(dp, f)
			text = open(p, errors='replace').read()
			for m in re.finditer(r'\benum\s*\w*\s*\{(.*?)\}', text, re.S):
				for e in re.finditer(r'(\w+)\s*=\s*\((u?vlong|uintptr)\)', m.group(1)):
					print('%s: %s' % (p, e.group(0))); bad = 1
sys.exit(bad)
PY
}
check "no (u)vlong-valued enumerators" enums

# 4b. on-disk/on-wire structs laid out as kencc does: long 32 bit,
#     #pragma pack on honored (cwfs, scat, doom, snoopy, nusb/disk,
#     bootexec.h, libmach's ureg.h; amd64 and 386)
check "file and wire struct layouts match kencc's" sys/src/build/host/check/cmp-struct-layout.sh

# 5. amd64 u.h: 8c intrinsics and the System V jmp_buf
# arguments through ... are promoted to int (double); va_arg of a
# narrower type is undefined -- gcc compiles it into a trap (ud2), kencc
# read the low bytes
check "no va_arg of a promoted type (char, short, float)" bash -c \
	"! git grep -n -E 'va_arg\([^,]+, *(uchar|ushort|char|short|unsigned char|unsigned short|signed char|u8int|u16int|s8int|s16int|float)\)' -- sys/src"
check "u.h: SET/USED are variadic no-ops" grep -q '^#define SET(...) ((void)0)' amd64/include/u.h
check "u.h: jmp_buf holds sp, pc and 6 callee-saved registers" grep -q 'jmp_buf\[8\]' amd64/include/u.h

# 6. the 6a/8a sources stay 9front's (for 6a/8a on Plan 9), each with its
#    GAS port beside it (foo.S, as the kernel's l.S beside l.s)
ASMDIRS="sys/src/libc/amd64 sys/src/ape/lib/ap/amd64 sys/src/ape/lib/9/amd64
	sys/src/libmp/amd64 sys/src/libmp/386 sys/src/libsec/amd64 sys/src/libsec/386
	sys/src/libc/386/387"
asmpairs(){
	local bad=0
	for d in $ASMDIRS; do
		# changed or gone (one added for 6a, as APE amd64's memcpy.s, changes none of 9front's)
		git diff --quiet --diff-filter=MD front -- "$d"/*.s || { echo "$d: .s differs from front"; bad=1; }
		for s in "$d"/*.s; do
			[ -f "${s%.s}.S" ] || { echo "$s: no GAS port ${s%.s}.S"; bad=1; }
		done
	done
	return $bad
}
check "assembly (libc, ape, libmp, libsec, lib387): 9front's .s unchanged, each with a GAS .S" asmpairs
gasonly(){
	local d
	for d in $ASMDIRS; do
		! grep -nP "^(TEXT|GLOBL)\s|^\t[A-Z]{2,}[A-Z0-9]*\t" "$d"/*.S || return 1
	done
}
check "GAS ports: no 6a/8a assembly in them" gasonly

# 7. the build steps for 9front itself (self-hosting), the guest
#    scripts and ccmk(1) parse as rc: a syntax error does not fail rc's status
#    there, the build would go on without the step's output.
#    plan9port's rc has no -n: each file becomes a function's body
rcsyntax(){
	local p9p=$PLAN9PORT bad=0 f
	[ -x "$p9p/bin/rc" ] || { echo "no $p9p/bin/rc"; return 1; }
	# every test's rc script (a .rc, or #!/bin/rc without the suffix), not
	# the copies run.sh scripts put into root/ for their guests
	local tests
	tests=$(find sys/src/build/host/tests -path '*/root' -prune -o -type f -print | sort |
		while read -r f; do
			case $f in *.rc) echo "$f" ;; *) head -c 9 "$f" | grep -q '^#!/bin/rc' && echo "$f" ;; esac
		done)
	for f in sys/src/build/step/rc/*.rc sys/src/build/host/guest/boot/*.rc $tests \
		rc/bin/ccmk rc/bin/gccmk rc/bin/clangmk sys/lib/ccmk/lib.rc sys/lib/ccmk/bin/* sys/lib/ccmk/aux/*; do
		{ echo 'fn __syntax {'; cat "$f"; echo; echo '}'; } |
			PLAN9=$p9p "$p9p/bin/rc" 2>&1 | sed "s|/dev/stdin|$f|" | grep . && bad=1
	done
	return $bad
}
check "rc scripts (sys/src/build/step/rc, sys/src/build/host/guest/boot, every test's, ccmk) parse" rcsyntax

# 8. the Rust crates 9front changed (sys/src/rust) are a generated mirror of
#    toolchain/rust's (RUST_DIR in paths.env), whose patches are their
#    master (sys/src/build/rust/crates.sh); without it there is nothing to compare with
rustcrates(){
	local r=$RUST_DIR
	[ -d "$r/crates" ] || { echo "no $r/crates: not compared"; return 0; }
	bash sys/src/build/rust/crates.sh -n
}
check "sys/src/rust is toolchain/rust's crates and p9win (RUST_DIR; sys/src/build/rust/crates.sh)" rustcrates

# 8a. p9win's order of a key and its character (what winit's programs get):
#    its tests run on the host
p9winorder(){
	command -v rustc >/dev/null || { echo "no rustc on the host"; return 77; }
	rustc --edition 2021 --test sys/src/rust/plan9/p9win/tests/order.rs -o "$TMPD/p9winorder" &&
	"$TMPD/p9winorder" --quiet
}
check "p9win: a key and its character in order, each key once" p9winorder

# 8b. licences: no GPL or LGPL code 9space brought in (files front has are
#    9front's; dual-licensed ones, Bison's parsers and the user's
#    exceptions in sys/src/build/host/check/gpl-allowed.txt pass)
gpl(){
	python3 sys/src/build/host/check/find-gpl.py >"$TMPD/gpl.out" 2>&1 && return 0
	sed 's/^/       /' "$TMPD/gpl.out" | head -20
	return 1
}
check "no GPL/LGPL code added to the tree (sys/src/build/host/check/find-gpl.py)" gpl

# 9. device registers: the kernels keep vmap's volatile wherever a
#    register's pointer goes (also through a cast, which the build's
#    -Werror=discarded-qualifiers does not see), and gcc narrows no
#    volatile load of a register (mmio32r where it would). Both compile
#    the kernels' sources: skipped before a build (generated files)
mmio(){
	local r
	python3 sys/src/build/host/check/$1; r=$?
	[ $r = 2 ] && return 77
	return $r
}
for c in find-dropped-volatile.py find-narrow-mmio.py; do
	mmio $c >"$TMPD/$c.out" 2>&1; r=$?
	case $c in
	find-dropped-volatile.py) what="kernels: no device register pointer loses volatile (vmap, sys/src/build/host/check/$c)" ;;
	*)	# the configurations it checked, by arch (a configured one not checked fails)
		on=$(sed -n 's/^checked[^:]*: //p' "$TMPD/$c.out" | sed 's/ ([^)]*)//g')
		what="kernels${on:+ ($on)}: no volatile register load narrowed by gcc (sys/src/build/host/check/$c)" ;;
	esac
	if [ $r = 77 ]; then
		skip "$what" "no build yet"
	else
		check "$what" test $r = 0 || sed 's/^/       /' "$TMPD/$c.out" | head -20
		# kernels of an arch the tree is not built for (build-all builds amd64 alone): shown, not failed
		nb=$(sed -n 's/^not checked, no build: \([^ ]*\) .*/\1/p' "$TMPD/$c.out" | sed 's,.*/sys/src/9/,,; s,/build.json$,,' | sort -u | tr '\n' ' ')
		[ -z "$nb" ] || skip "$c: kernels ${nb% }" "their arch not built"
	fi
done

# 10. no floating point in the riscv64 kernel outside the user's state and
#     klibmemdraw's allocmemimagekernel (its riscv64.json: rv64imafdc for
#     warp.c's doubles; the trap path saves no FP registers): skipped
#     before a riscv64 build
python3 sys/src/build/host/check/find-kernel-fp.py >"$TMPD/fp.out" 2>&1; r=$?
what="riscv64 kernel: floating point only where allowed (sys/src/build/host/check/find-kernel-fp.py)"
if [ $r = 2 ]; then
	skip "$what" "no build yet"
else
	check "$what" test $r = 0 || sed 's/^/       /' "$TMPD/fp.out" | head -20
fi

done_tests
