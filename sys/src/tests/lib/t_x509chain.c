/* X509verifychain of pushtls(2): chains made by openssl, x509vec.py */
#include <u.h>
#include <libc.h>
#include <mp.h>
#include <libsec.h>
#include <atf.h>
#include "x509vec.h"

static void
freechain(PEMChain *c)
{
	PEMChain *n;

	for(; c != nil; c = n){
		n = c->next;
		free(c->pem);
		free(c);
	}
}

static PEMChain*
mkchain(char **pem, int n)
{
	PEMChain *first, **l;
	int i;

	first = nil;
	l = &first;
	for(i = 0; i < n && pem[i] != nil; i++){
		*l = decodepemchain(pem[i], "CERTIFICATE");
		REQUIRE(*l != nil, "decodepemchain: %r");
		l = &(*l)->next;
	}
	return first;
}

static void
cases1(void)
{
	PEMChain *chain, *roots;
	char err[ERRMAX];
	int i, r;

	for(i = 0; i < nelem(vec); i++){
		chain = mkchain(vec[i].chain, nelem(vec[i].chain));
		roots = mkchain(vec[i].roots, nelem(vec[i].roots));
		werrstr("none");
		r = X509verifychain(chain, roots, vec[i].host, vec[i].when);
		rerrstr(err, sizeof err);
		if(vec[i].err == nil)
			CHECK(r == 0, "%s: refused: %s", vec[i].name, err);
		else
			CHECK(r < 0 && strstr(err, vec[i].err) != nil, "%s: %d '%s', not '%s'",
				vec[i].name, r, err, vec[i].err);
		freechain(chain);
		freechain(roots);
	}
}

static void
nothing(void)
{
	PEMChain *chain, *roots;
	char *good[] = {c_direct}, *root[] = {c_root};
	static char *names[] = {nil, "", ".", "*.example.com", "[]", ":", "1:2", "::1::2", "1.2.3"};
	int i;

	chain = mkchain(good, 1);
	roots = mkchain(root, 1);
	CHECK(X509verifychain(chain, roots, "www.example.com", vec[0].when) == 0, "the good one: %r");
	CHECK(X509verifychain(nil, roots, "www.example.com", vec[0].when) < 0, "no chain");
	CHECK(X509verifychain(chain, nil, "www.example.com", vec[0].when) < 0, "no roots");
	CHECK(X509verifychain(chain, roots, "www.example.com", -1) < 0, "no time");
	for(i = 0; i < nelem(names); i++)
		CHECK(X509verifychain(chain, roots, names[i], vec[0].when) < 0, "name '%s'", names[i]);
	freechain(chain);
	freechain(roots);
}

/* a certificate cut short or with any one byte another is refused, and nothing breaks */
static void
damaged(void)
{
	PEMChain *chain, *roots;
	char *good[] = {c_direct}, *root[] = {c_root};
	uchar *whole, *p;
	int i, n;

	chain = mkchain(good, 1);
	roots = mkchain(root, 1);
	whole = chain->pem;
	n = chain->pemlen;
	for(i = 0; i < n; i++){
		p = malloc(i+1);	/* of its size: a read past it is past the block */
		REQUIRE(p != nil, "malloc: %r");
		memmove(p, whole, i);
		chain->pem = p;
		chain->pemlen = i;
		CHECK(X509verifychain(chain, roots, "www.example.com", vec[0].when) < 0, "cut to %d of %d", i, n);
		free(p);
	}
	chain->pem = whole;
	chain->pemlen = n;
	for(i = 0; i < n; i++){
		whole[i] ^= 0x01;
		CHECK(X509verifychain(chain, roots, "www.example.com", vec[0].when) < 0, "byte %d another", i);
		whole[i] ^= 0x01;
	}
	CHECK(X509verifychain(chain, roots, "www.example.com", vec[0].when) == 0, "whole again: %r");
	freechain(chain);
	freechain(roots);
}

static Atfcase cases[] = {
	{"chains", "good and bad chains, names and times", cases1, 120},
	{"nothing", "no chain, roots, name or time", nothing, 60},
	{"damaged", "cut and changed certificates", damaged, 300},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
