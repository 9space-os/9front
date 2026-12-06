/*
 * math_private.h: what FreeBSD's ld128 code in this directory takes from
 * FreeBSD msun's math_private.h, over musl's headers, for the machines with
 * a binary128 long double (arm64, riscv64).  Each macro does what FreeBSD's
 * of the same name does on such a machine (no extra precision, no DEBUG
 * checks); the f128 aliases FreeBSD adds are not made.
 * 9space, MIT licence (README here).
 */
#ifndef LD128_MATH_PRIVATE_H
#define LD128_MATH_PRIVATE_H

#include <stdint.h>
#include <float.h>
#include "fpmath.h"

#if LDBL_MANT_DIG != 113
#error "ld128: long double is not binary128"
#endif

typedef uint32_t u_int32_t;
typedef uint64_t u_int64_t;

#define	__always_inline	inline __attribute__((__always_inline__))

/* binary128 as 32- and 64-bit words, little endian (e_powl.c) */
typedef union {
	long double value;
	struct {
		u_int32_t lswlo;
		u_int32_t lswhi;
		u_int32_t mswlo;
		u_int32_t mswhi;
	} parts32;
	struct {
		u_int64_t lsw;
		u_int64_t msw;
	} parts64;
} ieee_quad_shape_type;

/* FreeBSD's ld128 k_sinl.c and k_cosl.c: musl has them as __sinl and __cosl */
long double __sinl(long double, long double, int);
long double __cosl(long double, long double);
#define	__kernel_sinl	__sinl
#define	__kernel_cosl	__cosl

#define	__weak_reference(sym, alias)
#define	__predict_false(e)	__builtin_expect((e) != 0, 0)

#define	EXTRACT_LDBL128_WORDS(ix0, ix1, ix2, d) do {	\
	union IEEEl2bits ew_u;				\
	ew_u.e = (d);					\
	(ix0) = ew_u.xbits.expsign;			\
	(ix1) = ew_u.xbits.manh;			\
	(ix2) = ew_u.xbits.manl;			\
} while (0)

#define	INSERT_LDBL128_WORDS(d, ix0, ix1, ix2) do {	\
	union IEEEl2bits iw_u;				\
	iw_u.xbits.expsign = (ix0);			\
	iw_u.xbits.manh = (ix1);			\
	iw_u.xbits.manl = (ix2);			\
	(d) = iw_u.e;					\
} while (0)

#define	GET_LDBL_EXPSIGN(i, d) do {			\
	union IEEEl2bits ge_u;				\
	ge_u.e = (d);					\
	(i) = ge_u.xbits.expsign;			\
} while (0)

#define	SET_LDBL_EXPSIGN(d, v) do {			\
	union IEEEl2bits se_u;				\
	se_u.e = (d);					\
	se_u.xbits.expsign = (v);			\
	(d) = se_u.e;					\
} while (0)

#define	SET_FLOAT_WORD(d, i) do {			\
	union { float f; uint32_t w; } sf_u;		\
	sf_u.w = (i);					\
	(d) = sf_u.f;					\
} while (0)

/* a long double constant: v itself (only i386 needs the bits) */
#define	LD80C(m, ex, v)	{ .e = (v), }

/* no extra precision to set up or drop */
#define	ENTERI()
#define	ENTERIT(t)
#define	RETURNF(v)	return (v)
#define	RETURNI(v)	RETURNF(v)

/* a + b exactly as a + b (|a| >= |b|), then x += c into it (FreeBSD's comments) */
#define	_2sumF(a, b) do {			\
	__typeof(a) __w;			\
	__w = (a) + (b);			\
	(b) = ((a) - __w) + (b);		\
	(a) = __w;				\
} while (0)

#define	_3sumF(a, b, c) do {			\
	__typeof(a) __tmp;			\
	__tmp = (c);				\
	_2sumF(__tmp, (a));			\
	(b) += (a);				\
	(a) = __tmp;				\
} while (0)

#define	SUM2P(x, y) ({				\
	const __typeof (x) __x = (x);		\
	const __typeof (y) __y = (y);		\
	__x + __y;				\
})

#define	RETURNSPI(rp) do {			\
	if (!(rp)->lo_set)			\
		RETURNI((rp)->hi);		\
	RETURNI((rp)->hi + (rp)->lo);		\
} while (0)

#define	nan_mix(x, y)	(((x) + 0.0L) + ((y) + 0))

/* casts where the argument is already an integer in floating point */
#define	irint(x)	((int)(x))

static inline double
rnint(double x)
{
	return (x + 0x1.8p52) - 0x1.8p52;
}

#endif
