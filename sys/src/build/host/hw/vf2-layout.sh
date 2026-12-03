# The VisionFive 2's sd card layout, StarFive's (the u-boot in the board's
# flash reads partition 3 only), as sfdisk lines, for hw/mksd-vf.sh and
# guest/mkdisk.sh (sourced): 1 and 2 empty (StarFive's loader slots,
# 0xda), 3 the FAT boot partition (bootable); with "plan9", 3 is 124 MB
# and 4 Plan 9 takes the rest. To the sector: 9front's disk/fdisk counts
# in cylinders (8001 sectors on a 3770 MB image), 1 MB and 2 MB fell
# into one.
vf2layout() {
	echo 'start=2048, size=2048, type=da'
	echo 'start=4096, size=4096, type=da'
	if [ "$1" = plan9 ]; then
		echo 'start=8192, size=253952, type=c, bootable'
		echo 'start=262144, type=39'
	else
		echo 'start=8192, type=c, bootable'
	fi
}
