#!/bin/bash
# ccmk: ccmk(1) (rc/bin/ccmk, sys/lib/ccmk) in a guest (sys/src/build/host/guest/boot-cli.sh)
# runs 9front's own mkfiles with the native gcc (gccmk) and the native clang
# (clangmk): a library (libbio: mksyslib, ar; its members replace the
# build's x.o), the assembly of libc, libmp and libsec (ccmk-as: the GAS
# ports), a program with yacc (hoc: mkone) and an APE program
# (ape/cmd/expr: pcc), the programs run. With gcc, libbio's and the
# assembly's objects must be the build tool's (the tree's gcc build on
# Linux; the code, see STRIP): ccmk takes the build tool's flags (build
# -flags). The compilers: GCC_DIR/out/$objtype (build.sh native), CLANG_DIR/out/$objtype
# (build.sh native, runtimes); one without its build is skipped. CCMK_CC: only
# these (default "gcc clang").
. "$(dirname "$0")/../lib.sh"
[ -s "$ROOT/$objtype/lib.gcc/libbio.a" ] && [ -x "$ROOT/$objtype/bin/build" ] || skipall ccmk "no $objtype/lib.gcc/libbio.a or $objtype/bin/build: $BUILDHOW"
# libc's assembly to compare; libmp's and libsec's where the machine has
# some (riscv64 none)
case $objtype in
riscv64)	ASM="memmove strcmp setjmp" MPSEC= ;;
*)	ASM="memmove strlen setjmp" MPSEC="libmp:mpvecadd libmp:mpdigdiv libsec:md5block libsec:sha1block" ;;
esac
# the code, both stripped in the guest by the toolset's objcopy: no debug
# info, version strings, notes or unwind tables
STRIP="--strip-unneeded -R .comment -R .note.gnu.property -R .eh_frame -R .rel.eh_frame -R .rela.eh_frame"

E=$TMPD/extra
ccs=()
for cc in ${CCMK_CC:-gcc clang}; do
	case $cc in
	gcc)	d=$GCC_DIR/out/$objtype/$objtype/gnu ;;
	clang)	d=$CLANG_DIR/out/$objtype/$objtype/clang ;;
	*)	fail "CCMK_CC: $cc is no compiler of ccmk"; continue ;;
	esac
	if [ ! -x "$d/bin/$cc" ]; then
		skip "ccmk $cc" "no $d/bin/$cc"
		continue
	fi
	mkdir -p "$E/$objtype"
	cp -r "$d" "$E/$objtype/"
	ccs+=($cc)
done
[ ${#ccs[@]} -gt 0 ] || { done_tests; exit; }

# /$objtype/lib: where ccmk binds lib.gcc (9front has it, the guest not);
# the manifests ccmk takes the flags from (build -flags)
mkdir -p "$E/$objtype/lib" "$E/sys/src/cmd" "$E/sys/src/ape/cmd" "$E/tests/ref"
cp -r "$ROOT/$objtype/include" "$ROOT/$objtype/lib.gcc" "$ROOT/$objtype/plan9.ld" "$ROOT/$objtype/mkfile" \
	"$ROOT"/$objtype/*.json "$E/$objtype/"
cp -r "$ROOT/sys/include" "$E/sys/"
cp "$ROOT/sys/src/mkfile.proto" "$E/sys/src/"
cp "$ROOT"/sys/src/cmd/mk{one,many,syslib} "$ROOT"/sys/src/cmd/cmds$SUFFIX.json "$E/sys/src/cmd/"
cp "$ROOT/sys/src/ape/config" "$ROOT/sys/src/ape/cmd/cmds$SUFFIX.json" "$E/sys/src/ape/"
mv "$E/sys/src/ape/cmds$SUFFIX.json" "$E/sys/src/ape/cmd/"
# the sources only (git's files), not the Linux build's objects
for d in sys/src/libbio sys/src/cmd/hoc sys/src/ape/cmd/expr sys/src/libc/$objtype \
	sys/src/libmp sys/src/libsec; do
	mkdir -p "$E/$d"
	git -C "$ROOT" ls-files -z "$d" | (cd "$ROOT" && tar -cf - --null -T -) | tar -xf - -C "$E"
done
(cd "$E/tests/ref" && ar x "$ROOT/$objtype/lib.gcc/libbio.a" &&
	ar x "$ROOT/$objtype/lib.gcc/libc.a" $(printf '%s.o ' $ASM) &&
	for d in $MPSEC; do ar x "$ROOT/$objtype/lib.gcc/${d%%:*}.a" "${d#*:}.o" || exit 1; done)

# each compiler's commands: rc lines on the serial console, each printing
# "<cc> <name> ok" or "<cc> <name> FAIL"; the objects are compared only for
# gcc (the build's are gcc's)
cmds=()
tests=()
for cc in "${ccs[@]}"; do
	m=${cc}mk
	# the toolset's ar and objcopy (9front's own read no ELF archives)
	case $cc in
	gcc)	ar=/$objtype/gnu/bin/ar objcopy=/$objtype/gnu/bin/objcopy ;;
	clang)	ar=/$objtype/clang/bin/llvm-ar objcopy=/$objtype/clang/bin/llvm-objcopy ;;
	esac
	# the sources afresh: the other compiler's objects out of the way
	cmds+=("cd /sys/src && for(d in libbio cmd/hoc ape/cmd/expr libc/$objtype libmp/$objtype libsec/$objtype) if(test -d \$d) @{cd \$d && rm -f *.[$O] [$O].* y.tab.? *.a[$O]}")
	cmds+=("cd /sys/src/libbio && $m install >/tmp/libbio.log >[2=1] && ! $ar t /$objtype/lib.gcc/libbio.a | grep -s '\\.'$O'\$'; if(~ \$status '') echo $cc libbio ok; if not { tail -5 /tmp/libbio.log; echo $cc libbio FAIL }")
	tests+=("$cc libbio")
	if [ $cc = gcc ]; then
		cmds+=("bad=0; for(o in *.$O){ $objcopy $STRIP \$o /tmp/x.o; $objcopy $STRIP /tests/ref/\`{basename \$o .$O}^.o /tmp/y.o; cmp -s /tmp/x.o /tmp/y.o || { echo differs \$o; bad=1 } }; if(~ \$bad 0) echo $cc samecode ok; if not echo $cc samecode FAIL")
		tests+=("$cc samecode")
		cmp="&& bad=0 && for(o in $ASM){ $objcopy $STRIP \$o.$O /tmp/x.o; $objcopy $STRIP /tests/ref/\$o.o /tmp/y.o; cmp -s /tmp/x.o /tmp/y.o || bad=1 } && ~ \$bad 0"
		mpcmp="&& $objcopy $STRIP \$o.$O /tmp/x.o && $objcopy $STRIP /tests/ref/\$o.o /tmp/y.o && cmp -s /tmp/x.o /tmp/y.o"
	else
		cmp=
		mpcmp=
	fi
	cmds+=("cd /sys/src/libc/$objtype && $m $(printf "%s.$O " $ASM)>/tmp/asm.log >[2=1] $cmp; if(~ \$status '') echo $cc asm ok; if not { tail -5 /tmp/asm.log; echo $cc asm FAIL }")
	[ -z "$MPSEC" ] || cmds+=("bad=0; for(d in $MPSEC){ l=\`{echo \$d | sed 's/:.*//'}; o=\`{echo \$d | sed 's/.*://'}; cd /sys/src/\$l/$objtype && $m \$o.$O >>/tmp/mpsec.log >[2=1] $mpcmp || bad=1 }; if(~ \$bad 0) echo $cc mpsec ok; if not { tail -5 /tmp/mpsec.log; echo $cc mpsec FAIL }")
	# hoc's own objects are this compiler's (its .comment: GCC: or clang version)
	case $cc in gcc) id='GCC:' ;; clang) id='clang version' ;; esac
	cmds+=("cd /sys/src/cmd/hoc && $m >/tmp/hoc.log >[2=1] && strings code.$O | grep -s '$id' && ~ \`{echo '6*7' | ./$O.out} 42; if(~ \$status '') echo $cc hoc ok; if not { tail -5 /tmp/hoc.log; echo $cc hoc FAIL }")
	cmds+=("cd /sys/src/ape/cmd/expr && $m >/tmp/expr.log >[2=1] && ~ \`{./$O.out 6 '*' 7} 42; if(~ \$status '') echo $cc expr ok; if not { tail -5 /tmp/expr.log; echo $cc expr FAIL }")
	tests+=("$cc asm" "$cc hoc" "$cc expr")
	[ -z "$MPSEC" ] || tests+=("$cc mpsec")
done
(cd "$ROOT" && MEM=${MEM:-1024} CMDWAIT=${CMDWAIT:-600} UFS_EXTRA=$E \
	bash sys/src/build/host/guest/boot-cli.sh "${cmds[@]}" > "$TMPD/log" 2>&1) || true
tr -d '\r' < "$TMPD/log" > "$TMPD/log.txt"
for t in "${tests[@]}"; do
	if grep -qx "$t ok" "$TMPD/log.txt"; then
		pass "ccmk: $t"
	else
		fail "ccmk: $t"
		grep -E "^(differs|${t%% *} ${t#* } FAIL)" "$TMPD/log.txt" | head -5 | sed 's/^/       /'
	fi
done
[ $nfail = 0 ] || cp "$TMPD/log.txt" "$CLI_DIR/ccmk-test.log"
done_tests
