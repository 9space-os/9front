/*
 * ldbltest: APE's long double functions (musl's libm in libap, with
 * sys/src/ape/lib/musl/ld128) against MPFR correctly rounded to binary128
 * (ldbltable.h, made by run.sh with ldblgen.c on the host).  Prints per
 * function the largest error in units of the last place and how many
 * results are off by more than the limit; exits 1 if any function is.
 * Only where long double is binary128 (arm64, riscv64); elsewhere run.sh
 * makes a table that says why it is skipped.
 */
#include <float.h>
#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

typedef struct { uint64_t x[2], y[2], r[2]; } Case;
typedef struct { const char *name; int arity; const Case *t; int n; } Func;
#include "ldbltable.h"

enum { LIMIT = 4 };

/* lgammal next to its zeros on the negative axis (x ~ -2.46, -2.75, ...):
 * the result is a small difference of terms near 1, a few ulp of those
 * are more of it (FreeBSD's ld128 code, measured up to 12) */
static int
limit(const char *name)
{
	return strcmp(name, "lgammal") ? LIMIT : 16;
}

static long double
ld(const uint64_t w[2])
{
	long double v;
	memcpy(&v, w, 16);
	return v;
}

/* the ordered distance of two binary128 values in ulp, capped */
static double
ulps(long double a, long double b)
{
	uint64_t wa[2], wb[2];
	double da, db;

	if (isnan(a) || isnan(b))
		return isnan(a) && isnan(b) ? 0 : 1e30;
	if (a == b)
		return 0;
	if (isinf(a) || isinf(b))
		return 1e30;
	memcpy(wa, &a, 16);
	memcpy(wb, &b, 16);
	/* sign-magnitude to a monotone number: high word with 112 bits of mantissa below */
	da = (double)(wa[1] & 0x7fffffffffffffffULL) * 18446744073709551616.0 + (double)wa[0];
	db = (double)(wb[1] & 0x7fffffffffffffffULL) * 18446744073709551616.0 + (double)wb[0];
	if (wa[1] >> 63) da = -da;
	if (wb[1] >> 63) db = -db;
	/* doubles lose the low bits of 112: fine for distances of more than ~2^-50 relative; for small ones use the difference itself */
	if ((wa[1] >> 63) == (wb[1] >> 63) && (wa[1] >> 48) == (wb[1] >> 48)) {
		/* same sign and exponent: exact difference in ulp from the words */
		uint64_t hi = wa[1] - wb[1], lo = wa[0] - wb[0];
		if (wa[0] < wb[0])
			hi--;
		if (hi >> 63) {	/* negative: negate the 128-bit difference */
			hi = ~hi; lo = ~lo + 1;
			if (lo == 0)
				hi++;
		}
		return (double)hi * 18446744073709551616.0 + (double)lo;
	}
	return fabs(da - db);
}

static long double
call(const char *name, long double x, long double y)
{
	if (!strcmp(name, "expl")) return expl(x);
	if (!strcmp(name, "expm1l")) return expm1l(x);
	if (!strcmp(name, "logl")) return logl(x);
	if (!strcmp(name, "log1pl")) return log1pl(x);
	if (!strcmp(name, "log2l")) return log2l(x);
	if (!strcmp(name, "log10l")) return log10l(x);
	if (!strcmp(name, "powl")) return powl(x, y);
	if (!strcmp(name, "erfl")) return erfl(x);
	if (!strcmp(name, "erfcl")) return erfcl(x);
	if (!strcmp(name, "lgammal")) return lgammal(x);
	if (!strcmp(name, "tgammal")) return tgammal(x);
	if (!strcmp(name, "sinhl")) return sinhl(x);
	if (!strcmp(name, "coshl")) return coshl(x);
	if (!strcmp(name, "tanhl")) return tanhl(x);
	if (!strcmp(name, "asinhl")) return asinhl(x);
	if (!strcmp(name, "acoshl")) return acoshl(x);
	if (!strcmp(name, "sinl")) return sinl(x);
	if (!strcmp(name, "cosl")) return cosl(x);
	if (!strcmp(name, "remquol")) { int q; return remquol(x, y, &q); }
	return 0;
}

/* special values each function must give exactly (C99 Annex F) */
static int
specials(void)
{
	int bad = 0;
	long double inf = INFINITY;
#define	CHK(e, want) do { long double _g = (e), _w = (want); \
	if (!(isnan(_w) ? isnan(_g) : (_g == _w && signbit(_g) == signbit(_w)))) { \
		printf("FAIL ldbl special %s\n", #e); bad++; } } while (0)
	CHK(expl(0.0L), 1.0L); CHK(expl(-inf), 0.0L); CHK(expl(inf), inf);
	CHK(expl(20000.0L), inf); CHK(expl(-20000.0L), 0.0L);
	CHK(expm1l(-0.0L), -0.0L); CHK(expm1l(-inf), -1.0L);
	CHK(logl(1.0L), 0.0L); CHK(logl(0.0L), -inf); CHK(logl(-1.0L), NAN); CHK(logl(inf), inf);
	CHK(log1pl(-1.0L), -inf); CHK(log1pl(-0.0L), -0.0L);
	CHK(log2l(8.0L), 3.0L); CHK(log10l(1000.0L), 3.0L);
	CHK(powl(2.0L, 10.0L), 1024.0L); CHK(powl(-2.0L, 3.0L), -8.0L); CHK(powl(-1.0L, inf), 1.0L);
	CHK(powl(0.0L, -1.0L), inf); CHK(powl(-8.0L, 1.0L/3), NAN); CHK(powl(1.0L, NAN), 1.0L);
	CHK(erfl(inf), 1.0L); CHK(erfl(-0.0L), -0.0L); CHK(erfcl(-inf), 2.0L);
	CHK(lgammal(1.0L), 0.0L); CHK(lgammal(2.0L), 0.0L); CHK(lgammal(0.0L), inf);
	CHK(tgammal(5.0L), 24.0L); CHK(tgammal(-1.0L), NAN); CHK(tgammal(-inf), NAN);
	CHK(sinhl(-0.0L), -0.0L); CHK(coshl(0.0L), 1.0L); CHK(tanhl(inf), 1.0L);
	CHK(asinhl(-0.0L), -0.0L); CHK(acoshl(1.0L), 0.0L); CHK(acoshl(0.5L), NAN);
	return bad;
}

int
main(void)
{
	int k, i, bad, nbad = 0;
	double e, worst;
	long double wx;

#ifdef LDBL_SKIP
	printf("ldbltest: skipped: %s\n", LDBL_SKIP);
	return 0;
#endif
	if (sizeof(long double) != 16 || LDBL_MANT_DIG != 113) {
		printf("FAIL ldbl: long double is not binary128\n");
		return 1;
	}
	for (k = 0; k < (int)(sizeof funcs / sizeof funcs[0]); k++) {
		const Func *f = &funcs[k];
		worst = 0; wx = 0; bad = 0;
		for (i = 0; i < f->n; i++) {
			long double x = ld(f->t[i].x), y = ld(f->t[i].y);
			e = ulps(call(f->name, x, y), ld(f->t[i].r));
			if (e > worst) {
				worst = e;
				wx = x;
			}
			if (e > limit(f->name))
				bad++;
		}
		printf("%s ldbl %s: %d cases, max %.3g ulp (x %.10Le), %d over %d ulp\n",
			bad ? "FAIL" : "ok", f->name, f->n, worst, wx, bad, limit(f->name));
		if (bad)
			nbad++;
	}
	nbad += specials();
	printf("%s ldbl: %d functions, special values\n", nbad ? "FAIL" : "ok", k);
	return nbad != 0;
}
