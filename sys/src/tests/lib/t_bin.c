/* libbin (bin(2)) */
#include <u.h>
#include <libc.h>
#include <bin.h>
#include <atf.h>

enum { N = 2000 };

static void
alloc(void)
{
	static uchar *p[N];
	static int sz[N];
	Bin *b;
	int i, j, bad, align;

	b = nil;
	srand(1);
	bad = align = 0;
	for(i = 0; i < N; i++){
		sz[i] = i%100 == 0 ? 20000 : nrand(200);
		p[i] = binalloc(&b, sz[i], 1);
		REQUIRE(p[i] != nil, "binalloc %d", sz[i]);
		if((uintptr)p[i] % sizeof(vlong) != 0)
			align++;
		for(j = 0; j < sz[i]; j++)
			if(p[i][j] != 0)
				bad++;
		memset(p[i], i, sz[i]);
	}
	CHECK(align == 0, "%d pointers are not aligned", align);
	CHECK(bad == 0, "%d bytes are not 0", bad);
	for(i = 0; i < N; i++)
		for(j = 0; j < sz[i]; j++)
			if(p[i][j] != (uchar)i)
				bad++;
	CHECK(bad == 0, "%d bytes changed: blocks overlap", bad);
	binfree(&b);
	CHECK(b == nil, "the bin after binfree");
	CHECK(binalloc(&b, 10, 0) != nil, "binalloc after binfree");
	binfree(&b);
}

static void
zero(void)
{
	Bin *b;
	void *p, *q;

	b = nil;
	p = binalloc(&b, 0, 0);
	q = binalloc(&b, 0, 0);
	CHECK(p != nil && q != nil, "binalloc(0) is nil");
	CHECK(p != q, "two pointers are the same");
	binfree(&b);
}

static void
grow(void)
{
	Bin *b;
	uchar *p, *q, *o;
	int i, j, n, bad;

	b = nil;
	p = bingrow(&b, nil, 0, 10, 1);
	REQUIRE(p != nil, "bingrow of nil");
	n = 10;
	memset(p, 1, n);
	bad = 0;
	o = nil;
	for(i = 2; i < 200; i++){
		/* now and then another block after it */
		if(i%3 == 0){
			o = binalloc(&b, 16, 0);
			memset(o, 0xee, 16);
		}
		q = bingrow(&b, p, n, n+i, 1);
		REQUIRE(q != nil, "bingrow to %d", n+i);
		for(j = n; j < n+i; j++)
			if(q[j] != 0)
				bad++;
		memset(q+n, i, i);
		p = q;
		n += i;
		if(o != nil)
			for(j = 0; j < 16; j++)
				if(o[j] != 0xee)
					bad++;
	}
	CHECK(bad == 0, "%d bytes wrong", bad);
	n = 10;
	for(j = 0; j < 10; j++)
		if(p[j] != 1)
			bad++;
	for(i = 2; i < 200; i++){
		for(j = n; j < n+i; j++)
			if(p[j] != i)
				bad++;
		n += i;
	}
	CHECK(bad == 0, "%d bytes lost while growing", bad);
	binfree(&b);
}

static Atfcase cases[] = {
	{"alloc", "blocks apart, aligned, cleared", alloc},
	{"zero", "no bytes", zero},
	{"grow", "bingrow keeps what was there", grow},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
