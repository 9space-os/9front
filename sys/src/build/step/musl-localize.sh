#!/bin/bash
# After APE's musl part is appended to libap.a (sys/src/ape/lib/musl,
# genmusl.py's Post step): in each musl member (x.musl.o), the names that
# libap's own members define too become local, as the compat library of
# toolchain/gcc (GCC_DIR in paths.env) had it (i386's floor.s is ceil too,
# scalbn.s ldexp; libap keeps its own).
# Replaced only when it changes (build.exe -D).
#
# usage: objtype=386|amd64|arm64|riscv64 sys/src/build/step/musl-localize.sh   (build.exe sets objtype)
set -e
export LC_ALL=C	# sort and comm agree
ROOT=${PLAN9:-$(git -C "$(dirname "$0")" rev-parse --show-toplevel)}
objtype=${objtype:?objtype not set}
# the toolset's binutils (lib/target.sh)
. "$ROOT/sys/src/build/lib/target.sh"
target_binutils
A=$ROOT/$objtype/lib.gcc/ape/libap.a
T=$(mktemp -d)
trap 'rm -rf "$T"' EXIT
# member: symbol, for the defined globals; of libap, and of musl's objects as
# compiled: a member made local before is anew from its object when libap no
# longer has the name (build.exe -D keeps a member whose object did not change)
globals(){ awk '$(NF-1) ~ /^[TDBRCVW]$/ {n = split($1, f, ":"); m = f[n-1]; sub(".*/", "", m); print m, $NF}'; }
$NM -A -g --defined-only "$A" 2>/dev/null | globals > "$T/defs"
$NM -A -g --defined-only "$ROOT"/sys/src/ape/lib/musl/*.musl.o 2>/dev/null | globals | sort -u > "$T/objs"
awk '$1 !~ /\.musl\.o$/ {print $2}' "$T/defs" | sort -u > "$T/ape"
cd "$T"
# what the members should define
awk 'NR == FNR {ape[$1] = 1; next} !($2 in ape)' ape objs | sort -u > want
awk '$1 ~ /\.musl\.o$/' defs | sort -u > have
changed=
$AR t "$A" | grep '\.musl\.o$' | sort -u > members
for m in $(comm -3 want have | awk '{print $1}' | sort -u | comm -12 - members); do
	syms=$(awk -v m="$m" '$1 == m {print $2}' objs | sort -u | comm -12 - ape)
	cp "$ROOT/sys/src/ape/lib/musl/$m" "$m"
	[ -z "$syms" ] || $OBJCOPY $(for s in $syms; do printf -- '--localize-symbol=%s ' "$s"; done) "$m"
	$AR r "$A" "$m"
	echo "musl-localize: $m: ${syms:-none}"
	changed=1
done
[ -z "$changed" ] || $RANLIB "$A"
