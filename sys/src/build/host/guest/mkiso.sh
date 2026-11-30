#!/bin/bash
# Make the 9front amd64 (objtype=386: 386) install/live CD as the release
# does (sys/lib/dist/mkfile, %.amd64.iso, %.386.iso); the system of that
# architecture makes it:
#
#   1. sys/src/build/host/guest/stage-dist.sh: the distribution tree (distproto,
#      9bootproto, the mkfile's binds), served to the guest as /n/src9
#   2. sys/src/build/host/guest/boot-cli.sh boots the system and runs sys/src/build/host/guest/boot/mkiso.rc
#      there: disk/mk9660 -c9j with 9bootiso (BIOS, El Torito) and
#      efiboot.fat (UEFI), then the hybrid part -- an MBR with mbr and a
#      FAT ESP (pbs, 9boothyb as 9bootfat, efi/boot/boot*.efi) appended,
#      so the image also boots from a disk or USB stick; made in a file
#      system (hjfs) on the guest's scratch disk, past its first RAW
#      megabytes, and copied into those, whose first bytes are the ISO
#
# usage: [objtype=386] sys/src/build/host/guest/mkiso.sh [iso]	(default $CLI_DIR/9front.$objtype.iso).
#        PLAN9INI: lines name=value for the CD's plan9.ini, each in place of
#        the CD's own line of that name (sys/lib/dist/cfg/plan9.ini), e.g.
#        PLAN9INI='monitor=i915' boots with i915 as the screen (gpustart).
#        Needs the build (CC=gcc ARCH=$objtype sys/src/cmd/build/build.exe)
#        and sys/src/build/host/guest/build-boot.sh.
set -e
ROOT=${PLAN9:-$(git -C "$(dirname "$0")" rev-parse --show-toplevel)}
. "$ROOT/sys/src/build/lib/paths.sh"	# CLI_DIR, CACHE (dist/paths.env: 9space/cache/cli)
export objtype=${objtype:-amd64}
OUT=${1:-$CLI_DIR/9front.$objtype.iso}
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
die(){ echo "mkiso: $*" >&2; exit 1; }
for f in mbr pbs 9bootiso 9boothyb efiboot.fat bootx64.efi; do
	[ -s "$ROOT/386/$f" ] || die "no 386/$f, run sys/src/build/host/guest/build-boot.sh"
done

echo "stage the distribution"
bash "$ROOT/sys/src/build/host/guest/stage-dist.sh" "$CLI_DIR/src9"

echo "make the CD in the guest"
DSK=$CLI_DIR/mkiso.raw
rm -f "$DSK"
# the staged tree's size sets the guest's disk: the image is about that size
# (the X1's full CD with gcc, Rust, Go, clang, MCP and the browser: 3.6 GB
# staged, 3.4 GB ISO, past the fixed 4 GB disk of before). Its first RAW
# megabytes take the finished image; past them mkiso.rc makes the partition
# iso, a file system with room for the image as mk9660 writes it and the
# ESP's 16 MB (hjfs's own blocks too). Sparse: only what is written takes room
staged=$(du -smL "$CLI_DIR/src9" | cut -f1)
raw=$(( staged + staged / 8 + 512 ))
[ $raw -ge 4096 ] || raw=4096
disk=$(( raw + raw + raw / 8 + 256 ))
truncate -s ${disk}M "$DSK"
mkdir -p "$TMP/extra/rc/bin"
cp "$ROOT/sys/src/build/host/guest/boot/mkiso.rc" "$TMP/extra/rc/bin/mkiso"
if [ -n "$PLAN9INI" ]; then
	printf '%s\n' "$PLAN9INI" | grep -v '^[ 	]*$' > "$TMP/extra/mkiso.ini"
	grep -qv '^[A-Za-z0-9_*.]*=' "$TMP/extra/mkiso.ini" && die "PLAN9INI: lines name=value"
	echo "plan9.ini:"; sed 's/^/	/' "$TMP/extra/mkiso.ini"
fi
# MEM: the system, mk9660 (the proto's tree) and hjfs's cache (64 MB); the
# image is on the disk, not in memory (a ramfs needed twice the tree and 2 GB:
# 7.9 GB for a 2.9 GB tree, more than an 8 GB X1 has)
mem=${MEM:-2048}
avail=$(awk '$1 == "MemAvailable:" { print int($2 / 1024) }' /proc/meminfo)
[ $mem -le $(( avail - 1024 )) ] || die "the guest needs $mem MB for a ${staged} MB tree, the host has $avail MB available (MEM= to set it)"
echo "guest: $mem MB of memory, a $disk MB disk ($raw MB for the image) for a ${staged} MB tree"
SRC9=$CLI_DIR/src9 DISK=$DSK UFS_EXTRA=$TMP/extra MEM=$mem \
WAITFOR='mkiso: (done|failed)' WAITMAX=${WAITMAX:-7200} CMDWAIT=5 \
	bash "$ROOT/sys/src/build/host/guest/boot-cli.sh" "mkiso $objtype $raw" > "$CLI_DIR/mkiso.log" 2>&1 || true
size=$(tr -d '\r' < "$CLI_DIR/mkiso.log" | sed -n 's/^mkiso: done \([0-9][0-9]*\)$/\1/p')
[ -n "$size" ] || { tail -30 "$CLI_DIR/mkiso.log"; die "failed (log: $CLI_DIR/mkiso.log)"; }
head -c "$size" "$DSK" > "$OUT"
rm -f "$DSK"
echo "ok: $OUT ($(du -h "$OUT" | cut -f1))"
