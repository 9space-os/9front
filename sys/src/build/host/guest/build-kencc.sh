#!/bin/bash
# Check that the system still builds with 9front's own compilers (kencc:
# 6c/6a/6l, mk) -- the gcc port must not break them. Boots the
# gcc-built system and runs sys/src/build/host/guest/boot/mkkencc.rc there:
# cd /sys/src; mk install (libraries, ape, acme, cmd, games) and the
# kernel pc64, on a copy of the tree's sources ($CLI_DIR/kencc:
# git ls-files, no gcc objects); mk installs into the guest's root.
# 9front's top-level mkfile goes on after a failed directory, so the
# result is read from mk's messages: every "mk: ... exit status" is a
# failure, listed with the lines before it.
#
# usage: sys/src/build/host/guest/build-kencc.sh [kernel|arm64|gcc|clang]   (needs the build first: CC=gcc ARCH=amd64 sys/src/cmd/build/build.exe)
#   kernel: only the libraries and the kernel; its bootdir then takes
#           the guest's gcc-built ELF programs, which 9front's strip
#           does not know (port/mkroot: "not a recognizeable binary",
#           harmless: they go in unstripped)
#   arm64:  the arm64 libraries (7c/7a) and the qemu kernel's u-boot
#           image, sys/src/9/arm64/9qemu.u in the copy; its bootfs takes
#           the build's gcc-built arm64/bin (needs ARCH=arm64 built too).
#           Boot it: objtype=arm64 BOOTKERNEL=.../9qemu.u boot-cli.sh
#   gcc:    the same mkfiles with gccmk (ccmk(1): the tree's rc/bin/ccmk,
#           sys/lib/ccmk) instead of mk, the native gcc of GCC_DIR/out/amd64;
#           libraries into /amd64/lib.gcc, a copy of the build's: that
#           9front's mkfiles build with gcc too. Userland only.
#   clang:  the same with clangmk, the native clang of CLANG_DIR/out/amd64
#           (its build.sh native and runtimes)
#   env: WAITMAX  seconds at most for the build in the guest (10800; gcc, clang:
#                 28800, gcc in the guest takes about four times as long as 6c)
#        SMP      CPUs of the guest (4; mk builds in parallel, NPROC)
#        MEM      its memory in MB (2048)
#        DIRS     only these directories of /sys/src (e.g. "cmd/audio cmd/aux/gpu/intel"),
#                 not all of sys/src/mkfile's; the kernel (kencc's modes) then fails
#                 unless the libraries are among them
#        KENCC_SRC  a checkout whose sources are built instead of this tree's (e.g.
#                 ../tree-upstream: patch-upstream's commits on 9front's front, with 9front's
#                 own compilers); the guest is still this tree's gcc-built system
set -e
ROOT=${PLAN9:-$(git -C "$(dirname "$0")" rev-parse --show-toplevel)}
. "$ROOT/sys/src/build/lib/paths.sh"	# CLI_DIR, CACHE (dist/paths.env: 9space/cache/cli)
die(){ echo "build-kencc: $*" >&2; exit 1; }

S=$CLI_DIR/kencc
rm -rf "$S"
mkdir -p "$S"
SRCROOT=${KENCC_SRC:-$ROOT}
git -C "$SRCROOT" ls-files -z sys/src sys/include sys/lib acme rc/bin \
	386/include 386/mkfile amd64/include amd64/mkfile arm64/include arm64/mkfile \
	| (cd "$SRCROOT" && tar -cf - --null -T -) | tar -xf - -C "$S"
mkdir -p "$S/acme/bin/amd64"
# arm64: the kernel's bootfs takes the build's gcc-built arm64 programs
if [ "$1" = arm64 ]; then
	[ -d "$ROOT/arm64/bin" ] || die "no arm64/bin: run CC=gcc ARCH=arm64 sys/src/cmd/build/build.exe"
	cp -r "$ROOT/arm64/bin" "$S/arm64/bin"
	mkdir -p "$S/arm64/lib"	# mk install puts the 7c libraries there
fi

T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
# mount points the guest's root lacks
mkdir -p "$T/extra/rc/bin" "$T/extra/amd64/lib/ape" "$T/extra/acme" "$T/extra/lib/firmware"
# the mkfiles' </$objtype/mkfile (the guest's /amd64 has none); the
# other architectures' include directories (libmach includes every
# ureg.h), which the guest's root lacks
cp "$ROOT/amd64/mkfile" "$T/extra/amd64/mkfile"
for a in $(git -C "$ROOT" ls-files '*/include/*' | cut -d/ -f1 | sort -u); do
	case $a in sys|amd64|386|arm64) continue ;; esac
	mkdir -p "$T/extra/$a" && cp -r "$ROOT/$a/include" "$T/extra/$a/"
done
cp "$ROOT/sys/src/build/host/guest/boot/mkkencc.rc" "$T/extra/rc/bin/mkkencc"
# gcc, clang: the native compiler (/amd64/gnu, /amd64/clang), the build's
# libraries for it (ccmk binds /amd64/lib.gcc on /amd64/lib), its linker
# script and the manifests of /amd64 ccmk takes the flags from (build
# -flags: cflags.json, gcc.json, clang.json, ape.json, kernel.*.json);
# ccmk itself is the guest's (the tree's rc/bin, sys/lib)
case $1 in
gcc|clang)
	case $1 in
	gcc)	G=$GCC_DIR/out/amd64/amd64/gnu
		[ -x "$G/bin/gcc" ] || die "no gcc in $G: objtype=amd64 $GCC_DIR/build.sh native" ;;
	clang)	G=$CLANG_DIR/out/amd64/amd64/clang
		[ -x "$G/bin/clang" ] || die "no clang in $G: objtype=amd64 $CLANG_DIR/build.sh native" ;;
	esac
	[ -r "$ROOT/sys/lib/ccmk/lib.rc" ] && [ -x "$ROOT/amd64/bin/build" ] || die "no ccmk or no amd64/bin/build in $ROOT"
	mkdir -p "$T/extra/amd64/lib"
	cp -r "$G" "$T/extra/amd64/"
	cp -r "$ROOT/amd64/lib.gcc" "$ROOT/amd64/plan9.ld" "$ROOT"/amd64/*.json "$T/extra/amd64/"
	;;
esac
LOG=$CLI_DIR/mkkencc${1:+-$1}.log
objtype=amd64 MEM=${MEM:-2048} QEMU_EXTRA="-smp ${SMP:-4} $QEMU_EXTRA" SRC9=$S UFS_EXTRA=$T/extra WAITFOR='mkkencc: (done|failed:)' \
	WAITMAX=${WAITMAX:-$(case $1 in gcc|clang) echo 28800 ;; *) echo 10800 ;; esac)} CMDWAIT=5 \
	bash "$ROOT/sys/src/build/host/guest/boot-cli.sh" "${DIRS:+DIRS=($DIRS) }mkkencc $1" > "$LOG" 2>&1 || true
tr -d '\r' < "$LOG" > "$LOG.txt"
grep -qE '^mkkencc: (done|failed:)' "$LOG.txt" || { tail -30 "$LOG.txt"; die "did not finish (log: $LOG.txt)"; }

# failures: "exit status" lines, and missing targets ("don't know how to
# make"), which in a directory loop of mk -k print no "exit status"
fails="mk: .*exit status|mk: don't know how to make|^mkkencc: no directory"
n=$(grep -cE "$fails" "$LOG.txt" || true)
# the kernel's mk may fail without such a line
K=pc64; [ "$1" = arm64 ] && K=arm64
case $1 in gcc|clang) ;; *) grep -qE "^mkkencc: status kernel $K *\$" "$LOG.txt" || n=$((n+1)) ;; esac
grep '^mkkencc: status' "$LOG.txt" || true	# none when nothing failed (set -e)
echo "built: $(grep -c '^cp 6\.' "$LOG.txt" || true) programs installed, kernel: $(grep -cE "^mkkencc: status kernel $K *\$" "$LOG.txt" || true) ok"
ls -l "$S"/sys/src/9/pc64/9pc64 "$S"/sys/src/9/arm64/9qemu.u 2>/dev/null | awk '{print $5, $9}' || true
if [ "$n" != 0 ]; then
	grep -B3 -E "$fails" "$LOG.txt" | head -150
	die "$n failed mk targets (log: $LOG.txt)"
fi
case $1 in gcc|clang) echo "ok: 9front's mkfiles build with ${1}mk" ;; *) echo "ok: the tree builds with kencc" ;; esac
