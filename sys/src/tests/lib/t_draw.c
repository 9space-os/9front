/* libdraw (draw(2)), on a drawfs */
#include <u.h>
#include <libc.h>
#include <draw.h>
#include <atf.h>
#include "drawdev.h"

static void
rects(void)
{
	Rectangle r, s;
	ulong c;
	char b[16];
	static ulong ch[] = {GREY1, GREY8, CMAP8, RGB15, RGB16, RGB24, RGBA32, ARGB32, XRGB32};
	int i, a, k, l;

	r = Rect(10, 10, 50, 40);
	s = Rect(30, 0, 80, 20);
	CHECK(rectXrect(r, s) && !rectXrect(r, Rect(50, 10, 60, 20)), "rectXrect");
	CHECK(rectclip(&s, r) && eqrect(s, Rect(30, 10, 50, 20)), "rectclip %R", s);
	CHECK(eqrect(canonrect(Rect(5, 6, 1, 2)), Rect(1, 2, 5, 6)), "canonrect");
	CHECK(ptinrect(Pt(10, 10), r) && !ptinrect(Pt(50, 10), r), "ptinrect");
	combinerect(&r, Rect(0, 20, 5, 90));
	CHECK(eqrect(r, Rect(0, 10, 50, 90)), "combinerect %R", r);
	CHECK(eqrect(insetrect(r, 3), Rect(3, 13, 47, 87)), "insetrect");
	CHECK(badrect(Rect(0, 0, 0, 5)) && !badrect(r), "badrect");
	for(i = 0; i < nelem(ch); i++){
		chantostr(b, ch[i]);
		c = strtochan(b);
		CHECK(c == ch[i], "strtochan(%s) = %lux", b, c);
	}
	CHECK(strtochan("r8g8") != 0 && strtochan("q8") == 0, "strtochan");
	CHECK(bytesperline(Rect(-1, 0, 9, 1), 1) == 3 && wordsperline(Rect(0, 0, 33, 1), 1) == 2, "bytesperline");
	icossin(30, &a, &k);
	CHECK(abs(a - 887) <= 1 && k == 512, "icossin(30): %d %d", a, k);
	icossin2(3, 4, &a, &l);
	CHECK(abs(a - 819) <= 2 && abs(l - 614) <= 2 || abs(a - 614) <= 2 && abs(l - 819) <= 2, "icossin2(3,4): %d %d", a, l);
}

static void
images(void)
{
	Image *i, *j, *c;
	uchar *b, *q, *d;
	int n, m, k, fd, bad;
	Rectangle r;

	opendraw();
	CHECK(Dx(screen->r) > 0 && Dy(screen->r) > 0, "the screen %R", screen->r);
	r = Rect(-3, 5, 97, 45);
	i = allocimage(display, r, RGB24, 0, DRed);
	REQUIRE(i != nil, "allocimage: %r");
	b = pixels(i, r, &n);
	CHECK(n == 100*40*3 && b[0] == 0 && b[1] == 0 && b[2] == 0xff, "red is %d %d %d", b[0], b[1], b[2]);
	for(k = 0; k < n; k++)
		b[k] = k*k>>4;
	CHECK(loadimage(i, r, b, n) == n, "loadimage: %r");
	q = pixels(i, r, &m);
	CHECK(m == n && memcmp(b, q, n) == 0, "unloadimage gives other pixels");
	/* files */
	for(k = 0; k < 2; k++){
		fd = create("img", ORDWR, 0666);
		CHECK(writeimage(fd, i, k) >= 0, "writeimage %d: %r", k);
		seek(fd, 0, 0);
		j = readimage(display, fd, k);
		if(j == nil){
			atffail("readimage %d: %r", k);
			continue;
		}
		d = pixels(j, j->r, &m);
		CHECK(eqrect(j->r, r) && m == n && memcmp(b, d, n) == 0, "readimage %d gives another", k);
		freeimage(j);
		close(fd);
	}
	/* a repl image, masks */
	c = allocimage(display, Rect(0, 0, 1, 1), RGB24, 1, 0x00FF00FF);
	draw(i, Rect(0, 10, 10, 20), c, nil, ZP);
	q = pixels(i, Rect(0, 10, 10, 20), &m);
	bad = 0;
	for(k = 0; k < m; k++)
		if(q[k] != (k%3 == 1 ? 0xff : 0))
			bad++;
	CHECK(bad == 0, "a green square: %d of %d bytes", bad, m);
	fillellipse(i, Pt(50, 25), 5, 5, display->black, ZP);
	line(i, Pt(0, 30), Pt(9, 30), 0, 0, 0, display->white, ZP);
	q = pixels(i, Rect(0, 30, 10, 31), &m);
	for(k = 0; k < m && q[k] == 0xff; k++)
		;
	CHECK(k == 30, "a white line: %d of 30", k);
	CHECK(allocimage(display, Rect(0, 0, 10, 10), 0x12345, 0, 0) == nil, "an image of no channel");
	freeimage(c);
	freeimage(i);
}

static void
text(void)
{
	Image *i;
	Point p;
	uchar *b;
	int n, k, dark;
	Rune r[] = {'a', 0xe4, 'c', 0};

	opendraw();
	REQUIRE(font != nil && font->height > 0, "no font");
	i = allocimage(display, Rect(0, 0, 300, 50), GREY8, 0, DWhite);
	p = string(i, Pt(5, 5), display->black, ZP, font, "Hello, World");
	CHECK(p.x == 5+stringwidth(font, "Hello, World") && p.y == 5, "string ends at %P", p);
	b = pixels(i, i->r, &n);
	dark = 0;
	for(k = 0; k < n; k++)
		if(b[k] < 128)
			dark++;
	CHECK(dark > 50 && dark < 2000, "%d dark pixels", dark);
	CHECK(stringnwidth(font, "Hello", 2) == stringwidth(font, "He"), "stringnwidth");
	CHECK(runestringwidth(font, r) == stringwidth(font, "aäc"), "runestringwidth");
	CHECK(eqpt(stringsize(font, "xyz"), Pt(stringwidth(font, "xyz"), font->height)), "stringsize");
	CHECK(stringwidth(font, "") == 0, "the empty string");
}

static Atfcase cases[] = {
	{"rects", "rectangles, channels, angles", rects},
	{"images", "images, files, drawing", images, 60, "progs=drawfs"},
	{"text", "strings", text, 60, "progs=drawfs"},
	{nil},
};

void
main(int argc, char **argv)
{
	fmtinstall('R', Rfmt);
	fmtinstall('P', Pfmt);
	atfmain(argc, argv, cases);
}
