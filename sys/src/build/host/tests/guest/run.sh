#!/bin/bash
# guest: the system's tests (sys/src/tests, built and installed with the rest
# of the system in /$objtype/tests) by atfrun(1) in 9front under QEMU via
# sys/src/build/host/guest/boot-cli.sh; the same runs by hand in a running
# system: atfrun [test[:case] ...].  A guest that dies is a failure of the case
# that ran; the next one goes on after it.
#	ONLY="kernel/t_seg:many ape"	some of them
. "$(dirname "$0")/../lib.sh"
HERE=$(cd "$(dirname "$0")" && pwd)
TESTS=$ROOT/$objtype/tests
[ -x "$BUILDEXE" ] || { skip "guest tests" "no build tool $BUILDEXE"; done_tests; exit; }

# t_ldbl's reference: MPFR on the host, correctly rounded to binary128
# (ldblgen.c), where long double is; without it the test says so
ldbltable(){
	rm -f "$TESTS/ape/ldbl.tab"
	case $objtype in arm64|riscv64) ;; *) return 0 ;; esac
	gcc -O2 -o "$TMPD/ldblgen" "$HERE/ldblgen.c" -lmpfr -lgmp -lquadmath &&
		"$TMPD/ldblgen" > "$TESTS/ape/ldbl.tab"
}
buildtests(){
	(cd "$ROOT/sys/src" && for m in libatf/libatf {ape/lib/atf,cmd,tests,tests/{9front,ape,atf,cmd,fs,kernel,lib}}/cmds; do
		(cd "${m%/*}" && env PLAN9="$ROOT" ARCH=$objtype CC="${CC:-gcc}" "$BUILDEXE" -D "${m##*/}$SUFFIX.json") || exit 1
	done)
}
check "build sys/src/tests with the port toolchain" buildtests || { done_tests; exit; }
check "the reference of APE's long double functions" ldbltable

# qemu's icicle and sifive_u (riscv64 MACHINE=pf, um) have no rtc: the time starts at 0
nortc=
case $objtype/$MACHINE in riscv64/pf|riscv64/um) nortc="nortc=1 " ;; esac

# boot [after]: one guest, its console in $TMPD/console; the run is one line for
# boot-cli: its wait (CMDWAIT) is the whole suite's, minutes on an emulated machine
boot(){
	CMDWAIT=${CMDWAIT:-1800} "$ROOT/sys/src/build/host/guest/boot-cli.sh" \
		"ip/ipconfig loopback /dev/null 127.1; ${nortc}atfrun -s ${1:+-a $1 }$ONLY; echo atfrun ended" > "$TMPD/raw" 2>&1
	conslog $? "$TMPD/raw" "$TMPD/console"
}
# report: each case of the console's log; its failure with what follows it
report(){
	awk '
	/^(run|ok|FAIL|skip|xfail|atfrun:|atfrun ended)/ { bad = 0 }
	/^ok /    { sub(/^ok /, ""); print "PASS " $0 }
	/^FAIL /  { sub(/^FAIL /, ""); print "FAIL " $0; bad = 1; next }
	/^skip /  { sub(/^skip /, ""); print "SKIP " $0 }
	/^xfail / { sub(/^xfail /, ""); print "SKIP " $0 " (known)" }
	bad       { print "     " $0 }' "$1" > "$TMPD/cases"
	while IFS= read -r l; do
		case $l in
		PASS\ *)	pass "guest: ${l#PASS }" ;;
		FAIL\ *)	fail "guest: ${l#FAIL }" ;;
		SKIP\ *)	skip "guest: ${l#SKIP }" "see above" ;;
		*)	echo "  $l" ;;
		esac
	done < "$TMPD/cases"
}
after=
for ((boots = 0; boots < 10; boots++)); do
	boot $after > "$TMPD/why"; st=$?
	sed -n '/^\(run\|ok\|FAIL\|skip\|xfail\) .*:/,$p' "$TMPD/console" > "$TMPD/log"
	report "$TMPD/log"
	sum=$(grep '^atfrun: .* checks$' "$TMPD/log")
	if [ -n "$sum" ]; then
		echo "  $sum"
		[ $st = 0 ] || fail "guest: it did not end well after the tests"
		break
	fi
	last=$(sed -n 's/^run \([^ ]*:[^ ]*\)$/\1/p' "$TMPD/log" | tail -1)
	if [ -z "$last" ] || [ "$last" = "$after" ]; then
		fail "guest: no tests ran"; sed 's/^/       /' "$TMPD/why"; break
	fi
	fail "guest: $last: the guest died or hung in it"
	tail -15 "$TMPD/log" | sed 's/^/       /'
	after=$last
done
done_tests
