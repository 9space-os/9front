/* libflate (flate(2)): RFC 1950, 1951; reference streams from Python's zlib (flatevec.py) */
#include <u.h>
#include <libc.h>
#include <flate.h>
#include <atf.h>
#include "flatevec.h"

typedef struct Mem Mem;
struct Mem
{
	uchar	*p;
	int	n;
	int	max;
	int	off;
	int	fail;	/* after so many bytes */
};

static int
put(void *a, void *b, int n)
{
	Mem *m;

	m = a;
	if(m->n+n > m->max || m->fail && m->n+n > m->fail)
		return -1;
	memmove(m->p+m->n, b, n);
	m->n += n;
	return n;
}

static int
get(void *a, void *b, int n)
{
	Mem *m;

	m = a;
	if(m->fail && m->off >= m->fail)
		return -1;
	if(n > m->n-m->off)
		n = m->n-m->off;
	if(n > 1000)
		n = 1000;
	memmove(b, m->p+m->off, n);
	m->off += n;
	return n;
}

static int
getc(void *a)
{
	Mem *m;

	m = a;
	return m->off < m->n ? m->p[m->off++] : -1;
}

static Mem*
mem(int max)
{
	Mem *m;

	m = mallocz(sizeof *m, 1);
	m->p = malloc(max+1);
	REQUIRE(m->p != nil, "no memory");
	m->max = max;
	return m;
}

static void
init(void)
{
	CHECK(deflateinit() == FlateOk, "deflateinit");
	CHECK(inflateinit() == FlateOk, "inflateinit");
}

/* 0 random, 1 one byte, 2 text, 3 repeats further away than 32k */
static uchar*
data(int kind, int n)
{
	uchar *p;
	int i;

	p = malloc(n+1);
	REQUIRE(p != nil, "no memory");
	srand(kind+1);
	for(i = 0; i < n; i++)
		switch(kind){
		case 0: p[i] = rand(); break;
		case 1: p[i] = 'a'; break;
		case 2: p[i] = "the quick brown fox "[(i*7 + i/20 + nrand(3))%20]; break;
		case 3: p[i] = i < 40000 ? rand() : p[i-40000]; break;
		}
	return p;
}

static void
roundtrip(void)
{
	static int size[] = {0, 1, 2, 3, 257, 258, 259, 32767, 32768, 32769, 65535, 65536, 200000};
	Mem *in, *z, *out;
	int i, k, lev, n, r;

	init();
	for(k = 0; k < 4; k++)
		for(i = 0; i < nelem(size); i++)
			for(lev = 1; lev <= 9; lev += 4){
				n = size[i];
				in = mem(1);
				in->p = data(k, n);
				in->n = n;
				z = mem(n + n/100 + 1000);
				r = deflatezlib(z, put, in, get, lev, 0);
				CHECK(r == FlateOk, "deflate kind %d, %d bytes, level %d: %s", k, n, lev, flateerr(r));
				out = mem(n);
				r = inflatezlib(out, put, z, getc);
				CHECK(r == FlateOk && out->n == n && memcmp(out->p, in->p, n) == 0,
					"inflate kind %d, %d bytes, level %d: %s, %d bytes", k, n, lev, flateerr(r), out->n);
				CHECK(z->off == z->n, "%d of %d bytes read", z->off, z->n);
				if(k == 1 && n >= 32767)
					CHECK(z->n < n/100, "%d times one byte are %d bytes", n, z->n);
				free(in->p); free(z->p); free(out->p);
				free(in); free(z); free(out);
			}
}

static void
block(void)
{
	uchar *p, *z, *o;
	int n, m, r;

	init();
	n = 100000;
	p = data(2, n);
	z = malloc(n+1000);
	o = malloc(n);
	m = deflateblock(z, n+1000, p, n, 6, 0);
	CHECK(m > 0 && m < n, "deflateblock: %d", m);
	memset(o, 0, n);
	r = inflateblock(o, n, z, m);
	CHECK(r == n && memcmp(o, p, n) == 0, "inflateblock: %d", r);
	r = inflateblock(o, n-1, z, m);
	CHECK(r < 0, "a byte too few: %d", r);
	r = inflateblock(o, n, z, m-5);
	CHECK(r < 0, "a stream cut short: %d", r);
	r = deflateblock(z, 100, p, n, 6, 0);
	CHECK(r < 0, "deflated into 100 bytes: %d", r);

	m = deflatezlibblock(z, n+1000, p, n, 6, 0);
	CHECK(m > 0, "deflatezlibblock: %d", m);
	memset(o, 0, n);
	r = inflatezlibblock(o, n, z, m);
	CHECK(r == n && memcmp(o, p, n) == 0, "inflatezlibblock: %d", r);
	z[m-1] ^= 1;
	r = inflatezlibblock(o, n, z, m);
	CHECK(r < 0, "a wrong checksum was taken: %d", r);
	z[m-1] ^= 1;
	z[0] ^= 1;
	CHECK(inflatezlibblock(o, n, z, m) < 0, "a wrong header was taken");
}

static void
reference(void)
{
	uchar *p, *o;
	int i, n, r;
	Vec *v;

	init();
	o = malloc(100000);
	for(v = vecs; v->name != nil; v++){
		r = inflatezlibblock(o, 100000, v->z, v->nz);
		n = v->n;
		p = malloc(n+1);
		for(i = 0; i < n; i++)
			p[i] = v->mod == 0 ? 'x' : ((vlong)i*i/7) % v->mod;
		CHECK(r == n && memcmp(o, p, n) == 0, "%s: %d", v->name, r);
		free(p);
	}
}

static void
errors(void)
{
	Mem *in, *out;
	uchar z[300], o[1000];
	int i, r;

	init();
	in = mem(1);
	in->n = 50000;
	in->p = data(0, 50000);
	in->fail = 20000;
	out = mem(60000);
	r = deflate(out, put, in, get, 6, 0);
	CHECK(r == FlateInputFail, "a read error: %s", flateerr(r));
	in->fail = in->off = 0;
	out->n = 0;
	out->fail = 1000;
	r = deflate(out, put, in, get, 6, 0);
	CHECK(r == FlateOutputFail, "a write error: %s", flateerr(r));
	/* a block of type 3; a distance before the start */
	z[0] = 7;
	r = inflateblock(o, sizeof o, z, 1);
	CHECK(r == FlateCorrupted, "block type 3: %s", flateerr(r));
	z[0] = 0x03; z[1] = 0x02; z[2] = 0; z[3] = 0;
	r = inflateblock(o, sizeof o, z, 4);
	CHECK(r < 0, "a match before the start: %d", r);
	/* anything: an end, no crash */
	srand(3);
	for(i = 0; i < 20000; i++){
		for(r = 0; r < sizeof z; r++)
			z[r] = rand();
		z[0] = z[0] & ~7 | (i&1 ? 5 : 3);
		r = inflateblock(o, sizeof o, z, sizeof z);
		if(r > (int)sizeof o)
			break;
	}
	CHECK(i == 20000, "%d bytes in %d", r, (int)sizeof o);
	for(i = 0; i >= -5; i--)
		CHECK(flateerr(i) != nil && flateerr(i)[0] != 0, "flateerr(%d)", i);
}

static void
sums(void)
{
	ulong *tab, c;
	uchar *p;

	tab = mkcrctab(0xedb88320);
	REQUIRE(tab != nil, "mkcrctab");
	c = blockcrc(tab, 0, "123456789", 9);
	CHECK(c == 0xcbf43926, "crc32 %lux", c);
	c = blockcrc(tab, blockcrc(tab, 0, "1234", 4), "56789", 5);
	CHECK(c == 0xcbf43926, "crc32 in two parts %lux", c);
	CHECK(blockcrc(tab, 0, "", 0) == 0, "crc32 of nothing");
	c = adler32(1, "Wikipedia", 9);
	CHECK(c == 0x11e60398, "adler32 %lux", c);
	p = malloc(100000);
	memset(p, 0xff, 100000);
	c = adler32(1, p, 100000);
	CHECK(c == ADLERFF, "adler32 of 100000 times ff: %lux", c);
	CHECK(adler32(1, "", 0) == 1, "adler32 of nothing");
}

static Atfcase cases[] = {
	{"roundtrip", "deflatezlib and inflatezlib", roundtrip, 300},
	{"block", "the block functions", block},
	{"reference", "streams of zlib", reference},
	{"errors", "errors of the functions given, corrupt data", errors, 60},
	{"sums", "crc and adler32", sums},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
