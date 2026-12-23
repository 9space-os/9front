#!/bin/bash
# guest: unit tests (sys/src/build/host/tests/guest/*.c: libc, libthread, libmp, auth, pak,
# segments, APE) built with the port toolchain (CC, as the system was: gcc,
# or a clang such as x86_64-unknown-plan9-clang), run inside 9front under
# QEMU via sys/src/build/host/guest/boot-cli.sh. The same tests can
# be started by hand in a running system: /tests/run [test...]
. "$(dirname "$0")/../lib.sh"
HERE=$(cd "$(dirname "$0")" && pwd)
[ -x "$BUILDEXE" ] || { skip "guest tests" "no build tool $BUILDEXE"; done_tests; exit; }

# ldbltest's reference: MPFR on the host, correctly rounded to binary128
# (ldblgen.c); where long double is not binary128, or the host has no
# MPFR, a table that makes ldbltest say why it is skipped
ldbltable(){
	local skip=
	case $objtype in
	arm64|riscv64)
		gcc -O2 -o "$TMPD/ldblgen" "$HERE/ldblgen.c" -lmpfr -lgmp -lquadmath 2>"$TMPD/ldblgen.err" &&
			"$TMPD/ldblgen" > "$HERE/ldbltable.h.new" ||
			skip="no reference: the host's gcc with MPFR, GMP, libquadmath failed ($(head -1 "$TMPD/ldblgen.err"))" ;;
	*)	skip="long double is not binary128 on $objtype" ;;
	esac
	if [ -n "$skip" ]; then
		printf '#define LDBL_SKIP "%s"\nstatic const Func funcs[] = {{"none", 1, 0, 0}};\n' "${skip//\"/}" > "$HERE/ldbltable.h.new"
	fi
	# the same table keeps its time: build.exe -D then does not rebuild ldbltest
	cmp -s "$HERE/ldbltable.h.new" "$HERE/ldbltable.h" && rm "$HERE/ldbltable.h.new" ||
		mv "$HERE/ldbltable.h.new" "$HERE/ldbltable.h"
}

buildtests(){
	ldbltable &&
	(cd "$HERE" && env PLAN9="$ROOT" ARCH=$objtype CC="${CC:-gcc}" "$BUILDEXE" build.json) &&
	install -m 755 "$HERE/run.rc" "$HERE/root/tests/run" &&
	install -m 755 "$HERE/tartest.rc" "$HERE/root/tests/tartest" &&
	install -m 755 "$HERE/apecmdtest.rc" "$HERE/root/tests/apecmdtest" &&
	python3 "$HERE/tartest.py" "$HERE/root/tests/tar"
}
check "build sys/src/build/host/tests/guest with the port toolchain" buildtests || { done_tests; exit; }

# qemu's icicle and sifive_u (riscv64 MACHINE=pf, um) have no rtc: the time starts at 0
run=/tests/run
case $objtype/$MACHINE in riscv64/pf|riscv64/um) run="nortc=1 /tests/run" ;; esac
# on failure the console's end (check shows boot's output; the console goes with TMPD).
# /tests/run is one line for boot-cli: its wait (CMDWAIT) is the whole suite's, minutes
# on an emulated arm64 or riscv64 (ldbltest), more than boot-cli's default of 60 s
boot(){ CMDWAIT=${CMDWAIT:-900} "$ROOT/sys/src/build/host/guest/boot-cli.sh" "$run" > "$TMPD/console" 2>&1 || { tr -d '\r' < "$TMPD/console" | tail -15; return 1; }; }
check "boot and run /tests/run" boot || { done_tests; exit; }
tr -d '\r' < "$TMPD/console" | sed -n '/^== /,/^tests: /p' > "$TMPD/log"

# report every check of the guest programs
while read -r st name; do
	case $st in
	ok)	pass "guest: $name" ;;
	FAIL)	fail "guest: $name" ;;
	esac
done < <(grep -E '^(ok|FAIL) ' "$TMPD/log")
sed -n 's/^ldbltest: skipped: //p' "$TMPD/log" | while read -r why; do skip "guest: ldbltest" "$why"; done
grep -q '^tests: all passed' "$TMPD/log" || { fail "guest: /tests/run summary"; grep -E '^(tests|libctest|threadtest|authtest|passtokey|mptest|authpak_hash|paktest|segtest|segpager|segshared|segmgrp|segprottest|todtest|apetest|ape9test|apegnutest|tartest|apecmdtest|ext4test|ldbltest|ldbl):' "$TMPD/log" | sed 's/^/       /'; }
done_tests
