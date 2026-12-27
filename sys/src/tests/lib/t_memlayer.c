/* libmemlayer (memlayer(2)): the screen against a picture made by drawing the windows from the rear on */
#include <u.h>
#include <libc.h>
#include <draw.h>
#include <memdraw.h>
#include <memlayer.h>
#include <atf.h>

enum { Sz = 100, W = 8, Bg = 200 };

typedef struct Win Win;
struct Win
{
	Memimage *i;
	Rectangle r;		/* on the screen */
	uchar p[Sz][Sz];		/* what is in it, by its own coordinates */
};

static Memimage *scrim, *fill, *ink[256];
static Memscreen scr;
static Win *win[W];		/* the front first */
static int nwin;

static void
init(void)
{
	int i;
	uchar b;

	if(memimageinit() < 0)
		atffail("memimageinit: %r");
	scrim = allocmemimage(Rect(0,0,Sz,Sz), GREY8);
	REQUIRE(scrim != nil, "allocmemimage: %r");
	for(i = 0; i < 256; i++){
		ink[i] = allocmemimage(Rect(0,0,1,1), GREY8);
		ink[i]->flags |= Frepl;
		ink[i]->clipr = Rect(-10000,-10000,10000,10000);
		b = i;
		loadmemimage(ink[i], Rect(0,0,1,1), &b, 1);
	}
	fill = ink[Bg];
	memimagedraw(scrim, scrim->r, fill, ZP, nil, ZP, S);
	scr.image = scrim;
	scr.fill = fill;
}

/* wrong pixels on the screen */
static int
wrong(void)
{
	uchar have[Sz*Sz];
	int x, y, i, want, bad;
	Point p;

	if(unloadmemimage(scrim, scrim->r, have, sizeof have) != sizeof have)
		return -1;
	bad = 0;
	for(y = 0; y < Sz; y++)
		for(x = 0; x < Sz; x++){
			want = Bg;
			p = Pt(x, y);
			for(i = 0; i < nwin; i++)
				if(ptinrect(p, win[i]->r)){
					want = win[i]->p[y-win[i]->r.min.y][x-win[i]->r.min.x];
					break;
				}
			if(have[y*Sz+x] != want)
				bad++;
		}
	return bad;
}

static Rectangle
rrect(void)
{
	Rectangle r;

	r.min = Pt(nrand(Sz-10), nrand(Sz-10));
	r.max = addpt(r.min, Pt(5+nrand(Sz/2), 5+nrand(Sz/2)));
	rectclip(&r, Rect(0,0,Sz,Sz));
	return r;
}

static void
newwin(int col)
{
	Win *w;

	w = mallocz(sizeof *w, 1);
	w->r = rrect();
	w->i = memlalloc(&scr, w->r, nil, nil, col<<24|col<<16|col<<8|0xff);
	REQUIRE(w->i != nil, "memlalloc: %r");
	memset(w->p, col, sizeof w->p);
	memmove(win+1, win, nwin*sizeof win[0]);
	win[0] = w;
	nwin++;
}

static void
front(int k)
{
	Win *w;

	w = win[k];
	memmove(win+1, win, k*sizeof win[0]);
	win[0] = w;
}

static void
rear(int k)
{
	Win *w;

	w = win[k];
	memmove(win+k, win+k+1, (nwin-k-1)*sizeof win[0]);
	win[nwin-1] = w;
}

/* a rectangle of one color in window k, in its image's coordinates, which are the screen's as allocated */
static void
paint(int k, int col)
{
	Win *w;
	Rectangle r;
	Point d;
	int x, y;

	w = win[k];
	r.min = addpt(w->i->r.min, Pt(nrand(Dx(w->r)), nrand(Dy(w->r))));
	r.max = addpt(r.min, Pt(1+nrand(30), 1+nrand(30)));
	rectclip(&r, w->i->r);
	memdraw(w->i, r, ink[col], ZP, nil, ZP, S);
	d = w->i->r.min;
	for(y = r.min.y-d.y; y < r.max.y-d.y; y++)
		for(x = r.min.x-d.x; x < r.max.x-d.x; x++)
			w->p[y][x] = col;
}

static void
order(void)
{
	Win *w;

	init();
	newwin(1);
	newwin(2);
	CHECK(wrong() == 0, "two windows: %d", wrong());
	memltofront(win[1]->i);
	front(1);
	CHECK(wrong() == 0, "memltofront: %d", wrong());
	memltorear(win[0]->i);
	rear(0);
	CHECK(wrong() == 0, "memltorear: %d", wrong());
	paint(1, 77);
	CHECK(wrong() == 0, "drawn into the one behind: %d", wrong());
	w = win[0];
	memldelete(w->i);
	rear(0);
	nwin--;
	CHECK(wrong() == 0, "the one before it is gone: %d", wrong());
	memldelete(win[0]->i);
	nwin = 0;
	CHECK(wrong() == 0, "none left: %d", wrong());
}

static void
random(void)
{
	int i, j, k, bad, n;
	Win *w;
	Point p;
	uchar *b;
	Memimage *l[W];

	init();
	srand(11);
	bad = 0;
	b = malloc(Sz*Sz);
	for(i = 0; i < 6000 && bad == 0; i++){
		j = nrand(10);
		k = nwin > 0 ? nrand(nwin) : 0;
		if(nwin == 0 || j == 0 && nwin < W)
			newwin(nrand(Bg));
		else switch(j){
		case 0:
		case 1:
			memldelete(win[k]->i);
			w = win[k];
			rear(k);
			nwin--;
			free(w);
			break;
		case 2:
			memltofront(win[k]->i);
			front(k);
			break;
		case 3:
			memltorear(win[k]->i);
			rear(k);
			break;
		case 4:
			w = win[k];
			p = Pt(nrand(Sz-Dx(w->r)+1), nrand(Sz-Dy(w->r)+1));
			if(memlorigin(w->i, w->i->r.min, p) < 0)
				bad++;
			/* one that is moved comes to the front */
			if(!eqpt(p, w->r.min)){
				w->r = rectaddpt(Rect(0,0,Dx(w->r),Dy(w->r)), p);
				front(k);
			}
			break;
		case 5:
			/* what is in it, also where it is covered */
			w = win[k];
			n = memunload(w->i, w->i->r, b, Sz*Sz);
			if(n != Dx(w->r)*Dy(w->r))
				bad++;
			else for(n = 0; n < Dx(w->r)*Dy(w->r); n++)
				if(b[n] != w->p[n/Dx(w->r)][n%Dx(w->r)]){
					bad++;
					break;
				}
			break;
		case 6:
			if(nwin >= 2){
				/* the two last to the front */
				l[0] = win[nwin-2]->i;
				l[1] = win[nwin-1]->i;
				memltofrontn(l, 2);
				front(nwin-1);
				front(nwin-1);
			}
			break;
		default:
			paint(k, nrand(256));
		}
		k = wrong();
		if(k != 0 || bad){
			bad++;
			print("step %d, kind %d, %d windows: %d pixels\n", i, j, nwin, k);
		}
	}
	CHECK(bad == 0, "the screen is wrong after %d steps", i);
}

static Atfcase cases[] = {
	{"order", "front, rear, delete", order},
	{"random", "6000 steps with up to 8 windows", random, 120},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
