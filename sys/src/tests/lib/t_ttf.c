/* libttf (ttf(2)) with the system's Go font */
#include <u.h>
#include <libc.h>
#include <bio.h>
#include <ttf.h>
#include <atf.h>

#define FONT "/lib/font/ttf/Go-Mono.ttf"

static int
dark(TTBitmap *b)
{
	int i, n;

	n = 0;
	for(i = 0; i < b->stride*b->height; i++)
		if(b->bit[i] != 0)
			n++;
	return n;
}

static void
glyphs(void)
{
	TTFont *f, *g;
	TTGlyph *a, *b;
	Rune r, last;
	float *fp;
	int i, n, np, wi, wm;

	f = ttfopen(FONT, 32, 0);
	REQUIRE(f != nil, "%s: %r", FONT);
	CHECK(f->ppem == 32 && f->ascentpx > 10 && f->ascentpx < 50, "ppem %d, ascent %d", f->ppem, f->ascentpx);
	i = ttffindchar(f, 'A');
	CHECK(i != 0, "no A");
	CHECK(ttffindchar(f, 0x10fffd) == 0, "a glyph for 10fffd");
	a = ttfgetglyph(f, i, 1);
	REQUIRE(a != nil, "ttfgetglyph: %r");
	CHECK(a->width > 5 && a->width < 40 && a->height > 10 && a->height < 40, "A is %d by %d", a->width, a->height);
	CHECK(dark(a) > 10, "A has %d dark bytes", dark(a));
	CHECK(a->advanceWidthpx > 10 && a->advanceWidthpx < 32, "A's advance %d", a->advanceWidthpx);
	wi = a->advanceWidthpx;
	b = ttfgetglyph(f, ttffindchar(f, 'i'), 1);
	wm = b->advanceWidthpx;
	CHECK(wi == wm, "A and i in Go Mono: %d %d", wi, wm);
	ttfputglyph(b);
	for(n = 0; (np = 0, fp = nil, ttfgetcontour(a, n, &fp, &np)) != 0; n++){
		CHECK(np > 3 && np%2 == 1, "contour %d has %d points", n, np);
		free(fp);
	}
	CHECK(n == 2, "A has %d contours", n);
	ttfputglyph(a);

	last = 0;
	n = 0;
	for(r = 1; (i = ttfenumchar(f, r, &r)) != 0; r++){
		if(r <= last || ttffindchar(f, r) != i)
			break;
		last = r;
		n++;
	}
	CHECK(i == 0 && n > 200, "%d characters", n);

	g = ttfscale(f, 64, 0);
	REQUIRE(g != nil, "ttfscale: %r");
	b = ttfgetglyph(g, ttffindchar(g, 'A'), 1);
	CHECK(b != nil && b->height > 40, "A at 64: %d high", b != nil ? b->height : 0);
	ttfputglyph(b);
	ttfclose(f);
	b = ttfgetglyph(g, ttffindchar(g, 'B'), 1);
	CHECK(b != nil && dark(b) > 0, "after the first is closed");
	ttfputglyph(b);
	ttfclose(g);
}

static void
text(void)
{
	TTFont *f;
	TTBitmap *b, *c;
	char *s, *e;

	f = ttfopen(FONT, 16, 0);
	REQUIRE(f != nil, "%s: %r", FONT);
	s = "the quick brown fox";
	b = ttfrender(f, s, s+strlen(s), 400, 40, TTFLALIGN, &e);
	REQUIRE(b != nil, "ttfrender: %r");
	CHECK(b->width == 400 && b->height == 40, "%d by %d", b->width, b->height);
	CHECK(dark(b) > 50, "%d dark bytes", dark(b));
	CHECK(e == s+strlen(s), "%d of %d characters", (int)(e-s), (int)strlen(s));
	c = ttfnewbitmap(400, 40);
	REQUIRE(c != nil, "ttfnewbitmap: %r");
	CHECK(dark(c) == 0, "a new bitmap is not empty");
	ttfblit(c, 0, 0, b, 0, 0, 400, 40);
	CHECK(memcmp(c->bit, b->bit, b->stride*b->height) == 0, "ttfblit of all");
	ttffreebitmap(b);
	ttffreebitmap(c);
	b = ttfrender(f, s, s+strlen(s), 60, 24, TTFLALIGN, &e);
	CHECK(b != nil && e > s && e < s+strlen(s), "room for a part only: %d characters", (int)(e-s));
	ttffreebitmap(b);
	ttfclose(f);
}

static void
errors(void)
{
	int fd, i, n;
	uchar *p;
	TTFont *f;
	TTGlyph *g;
	Dir *d;

	CHECK(ttfopen("/no/such/font", 16, 0) == nil, "a file that is not there");
	fd = create("bad.ttf", OWRITE, 0666);
	fprint(fd, "this is no font at all, but long enough for a header");
	close(fd);
	CHECK(ttfopen("/tmp/bad.ttf", 16, 0) == nil, "a file that is no font");
	/* cut short at several places: an error, no crash */
	d = dirstat(FONT);
	REQUIRE(d != nil, "%s: %r", FONT);
	n = d->length;
	p = malloc(n);
	fd = open(FONT, OREAD);
	REQUIRE(readn(fd, p, n) == n, "%s: %r", FONT);
	close(fd);
	for(i = 0; i < 20; i++){
		fd = create("cut.ttf", OWRITE|OTRUNC, 0666);
		write(fd, p, n/20*i);
		close(fd);
		f = ttfopen("/tmp/cut.ttf", 16, 0);
		if(f != nil){
			g = ttfgetglyph(f, 5, 1);
			if(g != nil)
				ttfputglyph(g);
			ttfclose(f);
		}
	}
	atfcheck("cut fonts", 1, nil);
}

static Atfcase cases[] = {
	{"glyphs", "glyphs, contours, sizes", glyphs, 0, "files=" FONT},
	{"text", "ttfrender", text, 0, "files=" FONT},
	{"errors", "no font, a font cut short", errors, 0, "files=" FONT},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
