/*
 * ====================================================
 * Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
 *
 * Developed at SunPro, a Sun Microsystems, Inc. business.
 * Permission to use, copy, modify, and distribute this
 * software is freely granted, provided that this notice
 * is preserved.
 * ====================================================
 */

/*
 * 9space: what fdlibm's trigonometric functions (sin.c, tan.c, k_*.c,
 * e_rem_pio2.c, k_rem_pio2.c) need of OpenBSD's math_private.h: a double's
 * words (every machine here is little-endian), as plain unsigned ints
 * (32 bits with gcc, clang and 9front's compilers alike), and the kernels.
 */

typedef union
{
	double value;
	struct
	{
		unsigned int lsw;
		unsigned int msw;
	} parts;
} ieee_double_shape_type;

#define EXTRACT_WORDS(ix0,ix1,d)		\
do {						\
	ieee_double_shape_type ew_u;		\
	ew_u.value = (d);			\
	(ix0) = ew_u.parts.msw;			\
	(ix1) = ew_u.parts.lsw;			\
} while (0)

#define GET_HIGH_WORD(i,d)			\
do {						\
	ieee_double_shape_type gh_u;		\
	gh_u.value = (d);			\
	(i) = gh_u.parts.msw;			\
} while (0)

#define GET_LOW_WORD(i,d)			\
do {						\
	ieee_double_shape_type gl_u;		\
	gl_u.value = (d);			\
	(i) = gl_u.parts.lsw;			\
} while (0)

#define INSERT_WORDS(d,ix0,ix1)			\
do {						\
	ieee_double_shape_type iw_u;		\
	iw_u.parts.msw = (ix0);			\
	iw_u.parts.lsw = (ix1);			\
	(d) = iw_u.value;			\
} while (0)

#define SET_HIGH_WORD(d,v)			\
do {						\
	ieee_double_shape_type sh_u;		\
	sh_u.value = (d);			\
	sh_u.parts.msw = (v);			\
	(d) = sh_u.value;			\
} while (0)

#define SET_LOW_WORD(d,v)			\
do {						\
	ieee_double_shape_type sl_u;		\
	sl_u.value = (d);			\
	sl_u.parts.lsw = (v);			\
	(d) = sl_u.value;			\
} while (0)

/* a store through memory: no extra precision kept in an x87 register */
#define STRICT_ASSIGN(type, lval, rval)		\
do {						\
	volatile type __v = (rval);		\
	(lval) = __v;				\
} while (0)

extern double __kernel_sin(double, double, int);
extern double __kernel_cos(double, double);
extern double __kernel_tan(double, double, int);
extern int __ieee754_rem_pio2(double, double *);
extern int __kernel_rem_pio2(double *, double *, int, int, int);
