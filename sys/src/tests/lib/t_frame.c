/* libframe (frame(2)): a frame that was edited looks like one with the same text that was not */
#include <u.h>
#include <libc.h>
#include <draw.h>
#include <thread.h>
#include <mouse.h>
#include <frame.h>
#include <atf.h>
#include "drawdev.h"

static Image *cols[NCOL];
static Rectangle fr = {10, 10, 210, 130};

static Image*
newframe(Frame *f)
{
	Image *b;

	if(cols[BACK] == nil){
		cols[BACK] = display->white;
		cols[TEXT] = cols[HTEXT] = display->black;
		cols[HIGH] = allocimage(display, Rect(0, 0, 1, 1), RGB24, 1, 0xCCCCCCFF);
		cols[BORD] = display->black;
	}
	b = allocimage(display, Rect(0, 0, 220, 140), RGB24, 0, DWhite);
	REQUIRE(b != nil, "allocimage: %r");
	memset(f, 0, sizeof *f);
	frinit(f, fr, font, b, cols);
	return b;
}

static void
places(void)
{
	Frame f;
	Rune *s;
	ulong p, bad;

	opendraw();
	newframe(&f);
	s = L"one two\nthree\tfour\n\na line that is so long that the frame has to wrap it somewhere";
	frinsert(&f, s, s+runestrlen(s), 0);
	CHECK(f.nchars == runestrlen(s), "%d characters of %ld", f.nchars, runestrlen(s));
	CHECK(f.nlines > 4, "%d lines", f.nlines);
	bad = 0;
	for(p = 0; p <= f.nchars; p++)
		if(frcharofpt(&f, frptofchar(&f, p)) != p)
			bad++;
	CHECK(bad == 0, "frcharofpt of frptofchar: %lud of %d", bad, f.nchars);
	CHECK(eqpt(frptofchar(&f, 0), fr.min), "the first at %P", frptofchar(&f, 0));
	CHECK(frptofchar(&f, 8).y == fr.min.y+font->height, "the second line");
	CHECK(frdelete(&f, 0, f.nchars) > 0 && f.nchars == 0, "frdelete of all");
}

static void
edits(void)
{
	static Rune txt[2000], ins[64];
	Frame f, g;
	Image *a, *b;
	uchar *p, *q;
	int i, j, n, np, nq, len, at, end, bad;

	opendraw();
	a = newframe(&f);
	srand(9);
	len = 0;
	bad = 0;
	for(i = 0; i < 400 && !bad; i++){
		if(len == 0 || nrand(5) < 3){
			n = 1+nrand(nelem(ins)-1);
			for(j = 0; j < n; j++)
				ins[j] = L"abcdefg WMil  .\n\tä"[nrand(18)];
			at = nrand(f.nchars+1);
			frinsert(&f, ins, ins+n, at);
			memmove(txt+at+n, txt+at, (len-at)*sizeof(Rune));
			memmove(txt+at, ins, n*sizeof(Rune));
			len += n;
		}else{
			at = nrand(f.nchars);
			end = at+1+nrand(40);
			if(end > f.nchars)
				end = f.nchars;
			frdelete(&f, at, end);
			memmove(txt+at, txt+end, (len-end)*sizeof(Rune));
			len -= end-at;
		}
		/* what fell off at the end is gone from the frame, as in an editor that has it in its file */
		len = f.nchars;
		b = newframe(&g);
		frinsert(&g, txt, txt+len, 0);
		frtick(&f, frptofchar(&f, f.p0), 0);
		frtick(&g, frptofchar(&g, g.p0), 0);
		p = pixels(a, fr, &np);
		q = pixels(b, fr, &nq);
		if(g.nchars != f.nchars || g.nlines != f.nlines || memcmp(p, q, np) != 0){
			bad = 1;
			print("step %d: %d characters, %d lines; anew %d, %d\n", i, f.nchars, f.nlines, g.nchars, g.nlines);
		}
		free(p);
		free(q);
		frclear(&g, 1);
		freeimage(b);
	}
	CHECK(bad == 0, "another picture after %d edits", i);
}

static Atfcase cases[] = {
	{"places", "frptofchar, frcharofpt", places, 60, "progs=drawfs"},
	{"edits", "400 edits against a frame made anew", edits, 120, "progs=drawfs"},
	{nil},
};

void
threadmain(int argc, char **argv)
{
	fmtinstall('R', Rfmt);
	fmtinstall('P', Pfmt);
	atfmain(argc, argv, cases);
}
