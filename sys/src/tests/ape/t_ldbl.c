/*
 * APE's long double functions (musl's libm in libap, with
 * sys/src/ape/lib/musl/ld128) against MPFR correctly rounded to binary128,
 * where long double is binary128 (arm64, riscv64).  The reference is the
 * file ldbl.tab beside the program, which the host makes
 * (sys/src/build/host/tests/guest/ldblgen.c): lines of the function and the
 * hexadecimal words, low before high, of x, y and the result.  A function
 * passes when no result is off by more than the limit in units of the last
 * place.
 */
#include <float.h>
#include "apetest.h"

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
static void
specials(void)
{
	int bad = 0;
	long double inf = INFINITY;
#define	CHK(e, want) do { long double _g = (e), _w = (want); \
	if (!(isnan(_w) ? isnan(_g) : (_g == _w && signbit(_g) == signbit(_w)))) { \
		atf_tc_fail_nonfatal("special: %s", #e); bad++; } } while (0)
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
	check("special values", bad == 0, "%d", bad);
}

CASE(ldbl, "expl and its kin against MPFR")
{
	char path[256], name[16], cur[16];
	uint64_t x[2], y[2], r[2];
	double e, worst;
	long double wx;
	int k, n, bad, more;
	FILE *f;

	if(LDBL_MANT_DIG != 113)
		atf_tc_skip("long double is not binary128");
	specials();
	snprintf(path, sizeof path, "%s/ldbl.tab", atf_tc_get_config_var(tc, "srcdir"));
	f = fopen(path, "r");
	if(f == NULL)
		atf_tc_skip("no reference %s (the host makes it with MPFR)", path);
	cur[0] = 0;
	k = n = bad = 0;
	worst = 0;
	wx = 0;
	do{
		more = fscanf(f, "%15s %llx %llx %llx %llx %llx %llx", name,
			(unsigned long long*)&x[0], (unsigned long long*)&x[1],
			(unsigned long long*)&y[0], (unsigned long long*)&y[1],
			(unsigned long long*)&r[0], (unsigned long long*)&r[1]) == 7;
		if(!more || strcmp(name, cur) != 0){
			if(n > 0){
				printf("%s: %d values, at most %.3g ulp off (x %.10Le)\n", cur, n, worst, wx);
				check(cur, bad == 0, "%d of %d values off by more than %d ulp, at most %.3g (x %.10Le)", bad, n, limit(cur), worst, wx);
				k++;
			}
			strcpy(cur, name);
			n = bad = 0;
			worst = 0;
			wx = 0;
		}
		if(more){
			n++;
			e = ulps(call(name, ld(x), ld(y)), ld(r));
			if(e > worst){
				worst = e;
				wx = ld(x);
			}
			bad += e > limit(name);
		}
	}while(more);
	check("the whole table read", feof(f) && k > 0, "%d functions", k);
	fclose(f);
}

ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, ldbl);
	return atf_no_error();
}
