/*
 * fpmath.h: the long double layout FreeBSD's ld128 code in this directory
 * takes from its <fpmath.h>: IEEE binary128, little endian (arm64, riscv64).
 * Only the fields those files use.  9space, MIT licence (README here).
 */
#ifndef LD128_FPMATH_H
#define LD128_FPMATH_H

#include <stdint.h>

union IEEEl2bits {
	long double	e;
	struct {
		uint64_t	manl	:64;
		uint64_t	manh	:48;
		uint64_t	exp	:15;
		uint64_t	sign	:1;
	} bits;
	struct {
		uint64_t	manl	:64;
		uint64_t	manh	:48;
		uint64_t	expsign	:16;
	} xbits;
};

_Static_assert(sizeof(union IEEEl2bits) == 16, "long double is not binary128");

#endif
