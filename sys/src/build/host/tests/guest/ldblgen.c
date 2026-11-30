/*
 * ldblgen.c: the reference table for ldbltest.c, made on the host (run.sh): the
 * inputs as __float128 (binary128, the long double of arm64 and riscv64),
 * the results by MPFR, correctly rounded to binary128 (113 bits, its
 * exponent range and subnormals).  Writes a C header: per function its
 * name, arity and N cases {x, y, expected} as pairs of 64-bit words (low, high).
 *
 *	gcc -O2 -o ldblgen ldblgen.c -lmpfr -lgmp -lquadmath && ./ldblgen > ldbltable.h
 */
#include <quadmath.h>
#define MPFR_WANT_FLOAT128
#include <mpfr.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef __float128 Q;

static uint64_t rs = 0x9e3779b97f4a7c15ULL;
static uint64_t
rnd(void)
{
	rs ^= rs << 13; rs ^= rs >> 7; rs ^= rs << 17;
	return rs;
}

/* uniform in [a, b] */
static Q
uni(Q a, Q b)
{
	Q u = (Q)(rnd() >> 11) / (Q)(1ULL << 53);
	Q v = (Q)(rnd() >> 11) / (Q)(1ULL << 53) / (Q)(1ULL << 53);
	return a + (b - a) * (u + v);
}

/* log-uniform magnitude in [2^lo, 2^hi], random sign if sg */
static Q
logu(int lo, int hi, int sg)
{
	Q m = uni(1, 2);
	int e = lo + (int)(rnd() % (uint64_t)(hi - lo + 1));
	Q x = ldexpq(m, e);
	if (sg && (rnd() & 1))
		x = -x;
	return x;
}

static void
words(Q x, uint64_t w[2])
{
	memcpy(w, &x, 16);
}

static void
emit(Q x, Q y, Q r)
{
	uint64_t a[2], b[2], c[2];
	words(x, a); words(y, b); words(r, c);
	printf("\t{{0x%016llxULL,0x%016llxULL},{0x%016llxULL,0x%016llxULL},{0x%016llxULL,0x%016llxULL}},\n",
		(unsigned long long)a[0], (unsigned long long)a[1],
		(unsigned long long)b[0], (unsigned long long)b[1],
		(unsigned long long)c[0], (unsigned long long)c[1]);
}

enum { N = 1500 };
typedef int (*M1)(mpfr_ptr, mpfr_srcptr, mpfr_rnd_t);
typedef int (*M2)(mpfr_ptr, mpfr_srcptr, mpfr_srcptr, mpfr_rnd_t);

static int
mlgamma(mpfr_ptr r, mpfr_srcptr x, mpfr_rnd_t rnd)
{
	int s;
	return mpfr_lgamma(r, &s, x, rnd);
}

static int
mremquo(mpfr_ptr r, mpfr_srcptr x, mpfr_srcptr y, mpfr_rnd_t rnd)
{
	long q;
	return mpfr_remquo(r, &q, x, y, rnd);
}

/* f(x) or f(x, y) correctly rounded to binary128 */
static Q
ref(M1 m1, M2 m2, Q x, Q y)
{
	mpfr_t a, b, r;
	int t;
	Q q;

	mpfr_inits2(113, a, b, r, (mpfr_ptr)0);
	mpfr_set_float128(a, x, MPFR_RNDN);
	mpfr_set_float128(b, y, MPFR_RNDN);
	mpfr_clear_flags();
	t = m2 ? m2(r, a, b, MPFR_RNDN) : m1(r, a, MPFR_RNDN);
	t = mpfr_check_range(r, t, MPFR_RNDN);
	mpfr_subnormalize(r, t, MPFR_RNDN);
	q = mpfr_get_float128(r, MPFR_RNDN);
	mpfr_clears(a, b, r, (mpfr_ptr)0);
	return q;
}

struct F {
	char *name;
	int arity;
	M1 f1;
	M2 f2;
	Q (*draw)(int i);
};

static Q d_exp(int i) { return i % 3 ? uni(-11400, 11356) : logu(-120, 3, 1); }
static Q d_expm1(int i) { return i % 3 ? uni(-80, 11356) : logu(-120, 0, 1); }
static Q d_log(int i) { return i % 2 ? logu(-16490, 16383, 0) : uni(0.5, 2); }
static Q d_log1p(int i) { return i % 2 ? logu(-120, 16000, 0) : uni(-0.999, 1); }
static Q d_pow_x(int i) { return i % 4 ? uni(0.01, 100) : -(Q)(1 + rnd() % 50); }
static Q d_erf(int i) { return i % 2 ? uni(-9, 9) : logu(-100, 3, 1); }
static Q d_erfc(int i) { return uni(-9, 106); }
static Q d_gamma(int i) { return i % 4 ? uni(0.001, 1700) : uni(-160, 0) ; }
static Q d_lgamma(int i) { return i % 4 ? logu(-60, 3000, 0) : uni(-100, 0); }
static Q d_hyp(int i) { return i % 3 ? uni(-11300, 11300) : logu(-120, 4, 1); }
static Q d_tanh(int i) { return i % 3 ? uni(-45, 45) : logu(-120, 4, 1); }
static Q d_asinh(int i) { return logu(-120, 16000, 1); }
static Q d_trig(int i) { return i % 3 ? uni(-4, 4) : (i % 2 ? logu(-120, 0, 1) : logu(0, 100, 1)); }
static Q d_rem(int i) { return logu(-100, 200, 1); }
static Q d_acosh(int i) { return i % 2 ? 1 + logu(-110, 0, 0) : logu(0, 16000, 0); }

static struct F fs[] = {
	{"expl", 1, mpfr_exp, 0, d_exp},
	{"expm1l", 1, mpfr_expm1, 0, d_expm1},
	{"logl", 1, mpfr_log, 0, d_log},
	{"log1pl", 1, mpfr_log1p, 0, d_log1p},
	{"log2l", 1, mpfr_log2, 0, d_log},
	{"log10l", 1, mpfr_log10, 0, d_log},
	{"powl", 2, 0, mpfr_pow, d_pow_x},
	{"erfl", 1, mpfr_erf, 0, d_erf},
	{"erfcl", 1, mpfr_erfc, 0, d_erfc},
	{"lgammal", 1, mlgamma, 0, d_lgamma},
	{"tgammal", 1, mpfr_gamma, 0, d_gamma},
	{"sinhl", 1, mpfr_sinh, 0, d_hyp},
	{"coshl", 1, mpfr_cosh, 0, d_hyp},
	{"tanhl", 1, mpfr_tanh, 0, d_tanh},
	{"asinhl", 1, mpfr_asinh, 0, d_asinh},
	{"acoshl", 1, mpfr_acosh, 0, d_acosh},
	{"sinl", 1, mpfr_sin, 0, d_trig},
	{"cosl", 1, mpfr_cos, 0, d_trig},
	{"remquol", 2, 0, mremquo, d_rem},
};

int
main(void)
{
	int i, k;
	Q x, y, r;

	mpfr_set_emin(-16493);
	mpfr_set_emax(16384);
	printf("/* made by ldblgen.c with MPFR: do not edit */\n");
	for (k = 0; k < (int)(sizeof fs / sizeof fs[0]); k++) {
		printf("static const Case t_%s[] = {\n", fs[k].name);
		for (i = 0; i < N; i++) {
			x = fs[k].draw(i);
			y = 0;
			if (fs[k].arity == 2) {
				/* powl: integer y for a negative x, else y kept so that x^y stays finite mostly */
				if (fs[k].f2 == mremquo)
					y = logu(-100, 100, 1);
				else if (x < 0)
					y = (Q)(int)(uni(-40, 40));
				else
					y = uni(-1, 1) * 16000 / (fabsq(logq(x)) / logq(2) + 1);
			}
			r = ref(fs[k].f1, fs[k].f2, x, y);
			emit(x, y, r);
		}
		printf("};\n");
	}
	printf("static const Func funcs[] = {\n");
	for (k = 0; k < (int)(sizeof fs / sizeof fs[0]); k++)
		printf("\t{\"%s\", %d, t_%s, %d},\n", fs[k].name, fs[k].arity, fs[k].name, N);
	printf("};\n");
	return 0;
}
