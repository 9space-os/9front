# cargorelink rel lib p...: cargo does not know the C libraries it links
# (libvulkan.a, APE's, lib9's: #[link(name = ...)] and -l from the linker's
# search path have no fingerprint): a program p in cargo's release directory
# rel older than one of the archives below lib (the tree's $objtype/lib.gcc)
# goes, release/p and the file it is a hard link of (cargo looks at that
# one: deps/p-hash, or with cargo's newer build directory layout a file
# under build/), so that cargo links it again.
# Sourced by sys/src/build/step/cargo.sh and browser/build.sh (through $TREE).
cargorelink(){
	local rel=${1:?} lib=${2:?} p
	shift 2
	for p in "$@"; do
		[ -e "$rel/$p" ] || continue
		[ -n "$(find "$lib" -name '*.a' -newer "$rel/$p" -print -quit 2>/dev/null)" ] || continue
		echo "cargorelink: $p is older than the libraries of $lib: linked again"
		find "$rel" -samefile "$rel/$p" ! -path "$rel/$p" -delete
		rm -f "${rel:?}/${p:?}"
	done
}
