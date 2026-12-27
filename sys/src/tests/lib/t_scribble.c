/* libscribble (scribble(2)) with the system's classifiers */
#include <u.h>
#include <libc.h>
#include <draw.h>
#include <scribble.h>
#include <atf.h>

static Rune
stroke(Scribble *s, int *xy, int n)
{
	static pen_point p[400];
	int i, j, k;

	/* the corners, with points between them as a pen gives them */
	k = 0;
	for(i = 0; i+1 < n; i++)
		for(j = 0; j < 12; j++){
			memset(&p[k], 0, sizeof p[k]);
			p[k].x = xy[2*i] + (xy[2*i+2]-xy[2*i])*j/12;
			p[k].y = xy[2*i+1] + (xy[2*i+3]-xy[2*i+1])*j/12;
			k++;
		}
	memset(&p[k], 0, sizeof p[k]);
	p[k].x = xy[2*n-2];
	p[k].y = xy[2*n-1];
	s->ps.pts = p;
	s->ps.npts = k+1;
	return recognize(s);
}

static void
strokes(void)
{
	static int down[] = {100, 50, 100, 150}, right[] = {50, 100, 150, 100}, left[] = {150, 100, 50, 100};
	static int ell[] = {60, 50, 60, 150, 130, 150}, up[] = {100, 150, 100, 50};
	Scribble *s;
	Rune r;

	s = scribblealloc();
	REQUIRE(s != nil && s->graf != nil, "scribblealloc");
	CHECK(s->curCharSet == CS_LETTERS, "the first set");
	s->ps.npts = 0;
	CHECK(recognize(s) == 0, "no points");
	r = stroke(s, down, 2);
	CHECK(r == 'i', "down: %C (%x)", r, r);
	r = stroke(s, ell, 3);
	CHECK(r == 'l', "an L: %C (%x)", r, r);
	r = stroke(s, right, 2);
	CHECK(r == ' ', "to the right: %C (%x)", r, r);
	r = stroke(s, left, 2);
	CHECK(r == '\b', "to the left: %C (%x)", r, r);
	r = stroke(s, up, 2);
	CHECK(r == 0 && s->tmpShift, "up is shift: %x", r);
	r = stroke(s, ell, 3);
	CHECK(r == 'L' && !s->tmpShift, "a shifted L: %C (%x)", r, r);
	s->curCharSet = CS_DIGITS;
	r = stroke(s, down, 2);
	CHECK(r == '1', "down among the digits: %C (%x)", r, r);
}

static Atfcase cases[] = {
	{"strokes", "strokes of a pen", strokes, 0, "files=/sys/lib/scribble/classifiers/letters.cl"},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
