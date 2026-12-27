/* libmemdraw (memdraw(2)): images as files, text, lines; the drawing itself: 9front/t_lib:memdraw */
#include <u.h>
#include <libc.h>
#include <draw.h>
#include <memdraw.h>
#include <atf.h>

static ulong chans[] = {GREY1, GREY2, GREY4, GREY8, CMAP8, RGB15, RGB16, RGB24, BGR24, RGBA32, ARGB32, XRGB32, XBGR32, ABGR32};

static Memimage*
noise(Rectangle r, ulong chan)
{
	Memimage *i;
	uchar *b;
	int j, n;

	i = allocmemimage(r, chan);
	REQUIRE(i != nil, "allocmemimage: %r");
	n = bytesperline(r, i->depth)*Dy(r);
	b = malloc(n);
	for(j = 0; j < n; j++)
		b[j] = j%100 < 50 ? rand() : 0x55;
	REQUIRE(loadmemimage(i, r, b, n) == n, "loadmemimage: %r");
	free(b);
	return i;
}

static int
same(Memimage *a, Memimage *b)
{
	uchar *p, *q;
	int n, r;

	if(!eqrect(a->r, b->r) || a->chan != b->chan)
		return 0;
	n = bytesperline(a->r, a->depth)*Dy(a->r);
	p = malloc(n);
	q = malloc(n);
	unloadmemimage(a, a->r, p, n);
	unloadmemimage(b, b->r, q, n);
	r = memcmp(p, q, n) == 0;
	free(p);
	free(q);
	return r;
}

static void
images(void)
{
	Memimage *i, *j;
	Dir *d;
	char s[12];
	int k, fd;
	Rectangle r;

	memimageinit();
	r = Rect(-5, 3, 140, 90);
	for(k = 0; k < nelem(chans); k++){
		i = noise(r, chans[k]);
		fd = create("img", ORDWR, 0666);
		REQUIRE(fd >= 0, "img: %r");
		CHECK(writememimage(fd, i) >= 0, "%s: writememimage: %r", chantostr(s, chans[k]));
		seek(fd, 0, 0);
		j = readmemimage(fd);
		CHECK(j != nil && same(i, j), "%s: read back another: %r", chantostr(s, chans[k]));
		freememimage(j);
		freememimage(i);
		close(fd);
	}
	/* one color is compressed */
	i = allocmemimage(Rect(0,0,500,500), RGB24);
	memfillcolor(i, DGreen);
	fd = create("img", ORDWR, 0666);
	writememimage(fd, i);
	d = dirfstat(fd);
	CHECK(d != nil && d->length < 100000, "750000 bytes of one color are %lld", d != nil ? d->length : 0);
	seek(fd, 0, 0);
	j = readmemimage(fd);
	CHECK(j != nil && same(i, j), "one color read back");
	/* cut short */
	seek(fd, 0, 0);
	nulldir(d);
	d->length = 2000;
	dirfwstat(fd, d);
	CHECK(readmemimage(fd) == nil, "an image cut short was read");
	close(fd);
}

static int
count(Memimage *i, int v)
{
	uchar *b;
	int j, n, c;

	n = Dx(i->r)*Dy(i->r);
	b = malloc(n);
	unloadmemimage(i, i->r, b, n);
	c = 0;
	for(j = 0; j < n; j++)
		if(b[j] == v)
			c++;
	free(b);
	return c;
}

static void
shapes(void)
{
	Memimage *i;
	Memsubfont *f;
	Point p, t[4];
	int n;

	memimageinit();
	i = allocmemimage(Rect(0,0,200,100), GREY8);
	memfillcolor(i, DWhite);
	CHECK(count(i, 0xff) == 20000, "white: %d", count(i, 0xff));
	memimageline(i, Pt(10,10), Pt(109,10), 0, 0, 0, memblack, ZP, S);
	CHECK(count(i, 0) == 100, "a line of 100: %d", count(i, 0));
	memfillcolor(i, DWhite);
	memimageline(i, Pt(10,50), Pt(109,50), 0, 0, 2, memblack, ZP, S);
	CHECK(count(i, 0) == 500, "a line of 100 by 5: %d", count(i, 0));
	memfillcolor(i, DWhite);
	memellipse(i, Pt(50,50), 30, 30, -1, memblack, ZP, S);
	n = count(i, 0);
	CHECK(n > 2700 && n < 2960, "a disk of radius 30: %d, not about 2827", n);
	memfillcolor(i, DWhite);
	t[0] = Pt(10,10); t[1] = Pt(60,10); t[2] = Pt(60,60); t[3] = Pt(10,60);
	memfillpoly(i, t, 4, ~0, memblack, ZP, S);
	n = count(i, 0);
	CHECK(n >= 2500 && n <= 2601, "a square of 50: %d", n);
	/* the clip rectangle */
	memfillcolor(i, DWhite);
	i->clipr = Rect(10,10,20,20);
	memimagedraw(i, i->r, memblack, ZP, nil, ZP, S);
	i->clipr = i->r;
	CHECK(count(i, 0) == 100, "clipped to 10 by 10: %d", count(i, 0));

	f = getmemdefont();
	REQUIRE(f != nil, "getmemdefont");
	memfillcolor(i, DWhite);
	p = memimagestring(i, Pt(5,5), memblack, ZP, f, "Hello");
	CHECK(p.x == 5+memsubfontwidth(f, "Hello").x && p.y == 5, "the end of the text: %d", p.x);
	n = count(i, 0);
	CHECK(n > 40 && n < 600, "the text has %d dark pixels", n);
}

static Atfcase cases[] = {
	{"images", "readmemimage, writememimage", images},
	{"shapes", "lines, a disk, a polygon, text", shapes},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
