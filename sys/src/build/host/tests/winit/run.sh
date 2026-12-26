#!/bin/bash
# winit on 9front (sys/src/rust/crates: winit, softbuffer, raw-window-handle with
# plan9 backends; p9win): winittest, eguitest, multiwin (a program's three
# windows: wsys' clone), icedtest, eframetest and eframetestsw (eframe
# on the processor: no GPU) in windows of wsys on a VESA
# screen without a GPU driver, in a guest of sys/src/build/host/guest/mcp-guest.sh; the
# host types into them through QEMU (QMP) while their -e runs log the events.
# usage: sys/src/build/host/tests/winit/run.sh   (needs the stage-1 rustc of toolchain/rust (RUST_DIR), cargo; a build: wsys)
set -e
HERE=$(cd "$(dirname "$0")" && pwd)
ROOT=$(cd "$HERE/../../../../../.." && pwd)
. "$ROOT/sys/src/build/host/tests/lib.sh"	# objtype, skipall, atexit (the guest's cleanup)
[ "$objtype" = amd64 ] || skipall winit "amd64 only"
. "$ROOT/sys/src/build/mesa/common.sh"	# CROSS, TRIPLE, BUILD
RUSTC=${RUSTC:-$RUST_DIR/rust/build/host/stage1/bin/rustc}
[ -x "$CROSS/$TRIPLE-gcc" ] || skipall winit "no cross compiler $TRIPLE-gcc (toolchain/gcc, GCC_DIR)"
[ -x "$RUSTC" ] || skipall winit "no stage-1 rustc of toolchain/rust ($RUSTC)"
command -v cargo >/dev/null || skipall winit "no cargo on the host"
[ -x "$ROOT/amd64/bin/wsys" ] || skipall winit "no amd64/bin/wsys (a build)"
T=x86_64-unknown-plan9
. "$ROOT/sys/src/build/step/cargostd.sh"
for d in rust icedtest eframetest eframetestsw; do cargostd "$BUILD/cargo/$d" $T; done
# the workspace in sys/src/rust (its vendor/): winittest's package (sys/src/rust/winittest)
(cd "$ROOT/sys/src/rust" && env RUSTC="$RUSTC" CARGO_TARGET_DIR="$BUILD/cargo/rust" \
	CARGO_TARGET_X86_64_UNKNOWN_PLAN9_LINKER="$XCXX" \
	cargo build --offline --release --target $T --quiet -p winittest)
mkdir -p "$HERE/root/tests"
for p in winittest eguitest multiwin; do cp "$BUILD/cargo/rust/$T/release/$p" "$HERE/root/tests/"; done
# icedtest (iced: tiny-skia, window_clipboard, iced_graphics with plan9) is
# RUST_DIR's (tests/crates/icedtest: crates.io's crates, not vendored here)
I=$RUST_DIR/tests/crates/icedtest
rm -f "$HERE/root/tests/icedtest"
if [ -d "$I" ]; then
	(cd "$I" && env RUSTC="$RUSTC" CARGO_TARGET_DIR="$BUILD/cargo/icedtest" \
		CARGO_TARGET_X86_64_UNKNOWN_PLAN9_LINKER="$XCXX" \
		cargo --config "$RUST_DIR/cargo-plan9.toml" build --release --target $T --quiet 2>/dev/null) &&
	cp "$BUILD/cargo/icedtest/$T/release/icedtest" "$HERE/root/tests/"
fi
# eframetest (eframe: wgpu, the processor without an adapter) and
# eframetestsw (eframe without wgpu: no Vulkan linked), RUST_DIR's too
E=$RUST_DIR/tests/crates/eframetest
rm -f "$HERE/root/tests/eframetest" "$HERE/root/tests/eframetestsw"
if [ -d "$E" ]; then
	for v in eframetest:: eframetestsw:--no-default-features:; do
		n=${v%%:*} f=${v#*:}; f=${f%:}
		l="-l draw -l 9 -l fmt -l utf"; [ -z "$f" ] && l="$l -l stdc++"
		(cd "$E" && env RUSTC="$RUSTC" CARGO_TARGET_DIR="$BUILD/cargo/$n" \
			CARGO_TARGET_X86_64_UNKNOWN_PLAN9_LINKER="$XCXX" \
			RUSTFLAGS="$l -C link-arg=-Wl,--gc-sections" \
			cargo --config "$RUST_DIR/cargo-plan9.toml" build --release --target $T --quiet $f 2>/dev/null) &&
		"$CROSS/$TRIPLE-strip" -o "$HERE/root/tests/$n" "$BUILD/cargo/$n/$T/release/eframetest"
	done
fi
cp "$ROOT/amd64/bin/wsys" "$HERE/root/tests/wsys"
cp "$HERE/winit.rc" "$HERE/root/tests/winit"
chmod +x "$HERE/root/tests/winit"

UFS_EXTRA=$HERE/root MEM=1024 KARGS="vgasize=1024x768x32 monitor=vesa mouseport=ps2" \
	deskguest "$CLI_DIR/winitguest.log" 'aux/realemu' 'aux/vga -m vesa -l 1024x768x32' \
	"bind -a '#i' /dev" "bind -a '#m' /dev" || { echo "FAIL no guest ($CLI_DIR/winitguest.log)"; exit 1; }
M="python3 $ROOT/sys/src/build/host/guest/mcp.py"
$M wait 600 >/dev/null
$M rc '/tests/wsys -x -i /tests/winit >/tmp/wsys.log >[2=1] </dev/null' 240 >"$CLI_DIR/winit.out" &
run=$!
keys() { # ready-file key...
	for i in $(seq 400); do $M rc "test -e $1" 10 >/dev/null 2>&1 && break; sleep 0.2; done
	shift
	python3 - "$QMP" "$@" <<'PY'
import json, socket, sys, time
s = socket.socket(socket.AF_UNIX); s.connect(sys.argv[1]); f = s.makefile('rw'); f.readline()
def cmd(c):
    f.write(json.dumps(c) + '\n'); f.flush()
    while True:
        r = json.loads(f.readline())
        if 'return' in r or 'error' in r: return r
cmd({'execute': 'qmp_capabilities'})
def key(k, down):
    cmd({'execute': 'input-send-event', 'arguments': {'events': [{'type': 'key', 'data': {'down': down, 'key': {'type': 'qcode', 'data': k}}}]}})
for k in sys.argv[2:]:
    if k.startswith('hold:'):	# held: a PS/2 keyboard sends the key again and again
        k = k[5:]
        for i in range(4): key(k, True); time.sleep(0.15 if i else 0.4)
        key(k, False); time.sleep(0.2)
        continue
    cmd({'execute': 'send-key', 'arguments': {'keys': [{'type': 'qcode', 'data': x} for x in k.split('+')]}})
    time.sleep(0.2)
PY
}
keys /tmp/winite.ready a shift+b ret hold:backspace hold:down hold:q
keys /tmp/eguie.ready h shift+i
keys /tmp/icede.ready x shift+y
wait $run || true
$M rc 'cat /tmp/wsys.log' 10 | grep -v -e '/srv/wsys' -e '^event' -e '^ok' -e '^winit' -e '^egui' || true
out=$(cat "$CLI_DIR/winit.out"; printf '%s\n' 'cat /tmp/winit.log /tmp/egui.log /tmp/multiwin.log /tmp/iced.log /tmp/eframetest*.log' "grep '^event' /tmp/winite.log" \
	"grep '^(event|clicks|button)' /tmp/eguie.log" "grep '^(event|clicks)' /tmp/icede.log | sed 's/^/iced /'" | $M rc - 10) || true
echo "$out" | grep -E '^(ok|FAIL|winittest|eguitest|multiwin|eframetest)' || true
[ -n "$WINITDEBUG" ] && echo "$out"
fail=0
check() { if echo "$out" | grep -q -- "$2"; then echo "ok $1"; else echo "FAIL $1 (no \"$2\")"; fail=1; fi; }
check "winittest" '^winittest: all passed'
check "eguitest" '^eguitest: all passed'
check "multiwin: three windows of one program (dialog, popup)" '^multiwin: all passed'
check "winit: motion in window coordinates" '^event motion 196,146'
check "winit: button 1" '^event button Left down'
check "winit: button 3" '^event button Right down'
check "winit: the wheel" '^event wheel 1'
check "winit: a down, text a" '^event key down Code(KeyA) Character("a") text "a"'
check "winit: shift" '^event key down Code(ShiftLeft) Named(Shift)'
check "winit: modifiers" '^event modifiers ModifiersState(SHIFT)'
check "winit: B with shift, text B" '^event key down Code(KeyB) Character("B") text "B"'
check "winit: return" '^event key down Code(Enter) Named(Enter)'
# a key held: pressed once, then its three repeats, let go once
held() { # name code
	local n=$(echo "$out" | grep "^event key [a-z]* Code($2)" | awk '{print $3 ($NF == "repeat" ? "+" : "")}' | tr '\n' ' ')
	[ "$n" = "down down+ down+ down+ up " ] && echo "ok winit: $1 held: three repeats" || { echo "FAIL winit: $1 held: $n"; fail=1; }
}
held backspace Backspace
held "arrow down" ArrowDown
held q KeyQ
check "egui: button clicked" '^event clicked 1'
check "egui: text typed" '^event text hI'
for n in eframetest eframetestsw; do
	[ -f "$HERE/root/tests/$n" ] || continue
	check "$n (no GPU: the processor)" "^$n: all passed"
done
if [ -f "$HERE/root/tests/icedtest" ]; then
	check "icedtest" '^icedtest: all passed'
	check "iced: text typed" '^iced event text xY'
	# open: iced's button takes no click (its press yes, the release finds it not pressed)
	echo "$out" | grep -q '^iced event clicked 1' && echo "ok iced: button clicked" || echo "open iced: button clicked"
fi
deskguest_stop
[ $fail = 0 ] && echo "winit: all passed" || echo "winit: failed"
exit $fail
