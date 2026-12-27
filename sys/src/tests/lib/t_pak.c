/*
 * The dp9ik PAK curve code of libauthsrv (sys/src/libauthsrv/*.mpc,
 * generated from *.mp by sys/src/build/step/gen-mpc.sh) step by step, each step
 * a case with a time limit, built with the gcc port toolchain
 * and run inside 9front (atfrun(1)). authpak_hash, which
 * factotum -S runs for its nvram key, is built from these steps.
 */
#include <u.h>
#include <libc.h>
#include <mp.h>
#include <libsec.h>
#include <authsrv.h>
#include <atf.h>

#include "../../libauthsrv/msqrt.mpc"
#include "../../libauthsrv/decaf.mpc"
#include "../../libauthsrv/edwards.mpc"
#include "../../libauthsrv/elligator2.mpc"
#include "../../libauthsrv/spake2ee.mpc"
#include "../../libauthsrv/ed448.mpc"

static mpint *P, *A, *D, *X, *Y;

static void
legendre(mpint *p)
{
	mpint *n, *r;
	int i;

	n = mpnew(0);
	r = mpnew(0);
	for(i = 2; i < 8; i++){
		uitomp(i, n);
		legendresymbol(n, p, r);
		print("\tlegendre(%d) = %B\n", i, r);
		if(mpcmp(r, mpone) != 0 && !(r->sign < 0 && mpmagcmp(r, mpone) == 0))
			exits("legendre symbol not +1 or -1");
	}
}

static void
legendreplain(void)
{
	legendre(P);
}

static void
legendrefield(void)
{
	legendre(mpfield(mpcopy(P)));
}

static void
sqrtfield(void)
{
	mpint *p, *a, *r, *rr;

	p = mpfield(mpcopy(P));
	a = itomp(4, nil);
	r = mpnew(0);
	rr = mpnew(0);
	msqrt(a, p, r);
	mpmodmul(r, r, p, rr);
	print("\tmsqrt(4)^2 = %B\n", rr);
	if(mpcmp(rr, a) != 0)
		exits("msqrt(4)^2 != 4");
}

static void
h2p(void)
{
	mpint *p, *h, *PX, *PY, *PZ, *PT;

	p = mpfield(mpcopy(P));
	h = strtomp("123456789ABCDEF0123456789ABCDEF", nil, 16, nil);
	PX = mpnew(0); PY = mpnew(0); PZ = mpnew(0); PT = mpnew(0);
	spake2ee_h2P(p, A, D, h, PX, PY, PZ, PT);
	print("\th2P X = %B\n", PX);
}

static void
curve(void)
{
	P = mpnew(0); A = mpnew(0); D = mpnew(0); X = mpnew(0); Y = mpnew(0);
	ed448_curve(P, A, D, X, Y);
}

static void
prime(void)
{
	atfcheck("ed448_curve p = 2^448-2^224-1", cistrcmp(smprint("%B", P),
		"FFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFEFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFFF") == 0,
		"%B", P);
}

static Atfcase cases[] = {
	{"prime", "ed448_curve: p is 2^448-2^224-1", prime},
	{"legendreplain", "legendresymbol, plain p", legendreplain, 10},
	{"legendrefield", "legendresymbol, mpfield p", legendrefield, 10},
	{"msqrt", "msqrt, mpfield p", sqrtfield, 10},
	{"h2p", "spake2ee_h2P", h2p, 10},
	{nil},
};

void
main(int argc, char **argv)
{
	fmtinstall('B', mpfmt);
	curve();
	atfmain(argc, argv, cases);
}
