#!/bin/bash
# go: Go on the install CD (/$objtype/go, from toolchain/go (GO_DIR in paths.env) via
# sys/src/build/host/guest/boot/goproto, GO_OUT=$GO_DIR/out/$objtype for mkiso.sh):
# go version, GOROOT, go run and go build, no cgo (CGO_ENABLED 0), a module from
# the proxy over https, Go's ELF test data not stripped
# (sys/src/build/host/tests/go/go.py). Skips a CD without Go.
# Uses ISO, else the last CD sys/src/build/host/guest/mkiso.sh made; INSTANCE=1: the
# instance (dist/bin/instance; sys/src/build/host/tests/lib.sh cdimage).
. "$(dirname "$0")/../lib.sh"
cdimage "$CLI_DIR/9front.$objtype.iso" || { skip "go" "no CD $IMG, run GO_OUT=... objtype=$objtype sys/src/build/host/guest/mkiso.sh or set ISO"; done_tests; exit; }
# the test data's checksum in GO_OUT (default GO_DIR/out/$objtype), if there (the CD's must be the same)
F=${GO_OUT:-$GO_DIR/out/$objtype}/$objtype/go/src/debug/elf/testdata/go-relocation-test-gcc441-x86-64.obj
sha=$( [ -f "$F" ] && sha1sum "$F" | cut -d' ' -f1 )

python3 "$ROOT/sys/src/build/host/tests/go/go.py" "$IMG" "$TMPD/vm" $objtype $sha > "$TMPD/results" 2>&1
while read -r r name; do
	case $r in
	ok)	pass "$name" ;;
	fail)	fail "$name" ;;
	skip)	skip "go" "$name" ;;
	*)	fail "go.py: $r $name" ;;
	esac
done < "$TMPD/results"
grep -q . "$TMPD/results" || fail "go.py printed nothing"
done_tests
