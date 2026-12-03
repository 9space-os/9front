#!/bin/bash
# The master boot record for a VisionFive 2 card of SECTORS 512-byte
# sectors, partition 4 (Plan 9) reaching the card's end: the card image
# (mksd-vf.sh ROOTFS=1) ends partition 4 at the image's end, and 9front's
# disk/fdisk cannot move that end without moving the start to a cylinder
# (dist/docs/visionfive2.md, "The card image from the host": the board
# writes this sector after the image, then disk/prep grows fs and gefs -g
# the file system).
#
# usage: sys/src/build/host/hw/vf2-mbr.sh SECTORS OUT	(OUT: 512 bytes)
set -e
ROOT=${PLAN9:-$(git -C "$(dirname "$0")" rev-parse --show-toplevel)}
. "$ROOT/sys/src/build/host/hw/vf2-layout.sh"
[ $# = 2 ] && [ "$1" -gt 262144 ] || { echo "usage: vf2-mbr.sh SECTORS OUT" >&2; exit 1; }
TMP=$(mktemp)
trap 'rm -f "$TMP"' EXIT
truncate -s $(( $1 * 512 )) "$TMP"
vf2layout plan9 | sfdisk -q "$TMP" > /dev/null
dd if="$TMP" of="$2" bs=512 count=1 status=none
sfdisk -d "$TMP" | grep start=
