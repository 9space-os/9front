/* libcontrol (control(2)): controls that get their mouse and keys from the test */
#include <u.h>
#include <libc.h>
#include <draw.h>
#include <thread.h>
#include <mouse.h>
#include <keyboard.h>
#include <control.h>
#include <atf.h>
#include "drawdev.h"

static Controlset *cs;
static Channel *kc, *mc, *rc, *ev;

static void
endall(char *s)
{
	threadexitsall(s);
}

/* the library's caller has it */
void
resizecontrolset(Controlset *c)
{
	USED(c);
}

static void
init(void)
{
	opendraw();
	initcontrols();
	kc = chancreate(sizeof(Rune), 20);
	mc = chancreate(sizeof(Mouse), 0);
	rc = chancreate(sizeof(int), 0);
	ev = chancreate(sizeof(char*), 20);
	cs = newcontrolset(screen, kc, mc, rc);
	REQUIRE(cs != nil, "newcontrolset");
}

static void
put(Control *c, Rectangle r)
{
	r = rectaddpt(r, screen->r.min);
	controlwire(c, "event", ev);
	ctlprint(c, "rect %d %d %d %d", r.min.x, r.min.y, r.max.x, r.max.y);
	ctlprint(c, "show");
	activate(c);
}

static void
mouse(int x, int y, int b)
{
	Mouse m;

	memset(&m, 0, sizeof m);
	m.xy = addpt(Pt(x, y), screen->r.min);
	m.buttons = b;
	send(mc, &m);
}

/* the next event, "" when there is none */
static char*
event(void)
{
	char *s;
	int i;

	for(i = 0; i < 50; i++){
		if(nbrecv(ev, &s) > 0)
			return s;
		yield();
		sleep(2);
	}
	return "";
}

static void
buttons(void)
{
	Control *b, *t;
	char *s;

	init();
	b = createbutton(cs, "but");
	put(b, Rect(10, 10, 40, 30));
	t = createtextbutton(cs, "txt");
	ctlprint(t, "text Press");
	put(t, Rect(10, 50, 90, 70));
	mouse(20, 20, 0);
	mouse(20, 20, 1);
	mouse(20, 20, 0);
	s = event();
	CHECK(strcmp(s, "but: value 1") == 0, "the button: '%s'", s);
	mouse(200, 200, 0);
	mouse(200, 200, 1);
	mouse(200, 200, 0);
	s = event();
	CHECK(s[0] == 0, "a click beside it: '%s'", s);
	mouse(20, 60, 0);
	mouse(20, 60, 1);
	mouse(20, 60, 0);
	s = event();
	CHECK(strcmp(s, "txt: value 1") == 0, "the text button: '%s'", s);
	deactivate(t);
	mouse(20, 60, 0);
	mouse(20, 60, 1);
	mouse(20, 60, 0);
	s = event();
	CHECK(s[0] == 0, "a click on one that is not active: '%s'", s);
	closecontrolset(cs);
}

static void
entry(void)
{
	Control *e, *s;
	Rune *p, r;
	char *t;

	init();
	e = createentry(cs, "ent");
	put(e, Rect(10, 10, 200, 30));
	mouse(20, 20, 0);
	mouse(20, 20, 1);
	mouse(20, 20, 0);
	for(p = L"hellö wx\b"; *p != 0; p++)
		send(kc, p);
	r = '\n';
	send(kc, &r);
	t = event();
	CHECK(strcmp(t, "ent: value 'hellö w'") == 0, "the entry: '%s'", t);
	s = createslider(cs, "sli");
	ctlprint(s, "max 100");
	ctlprint(s, "vis 10");
	ctlprint(s, "orient hor");
	put(s, Rect(10, 50, 210, 70));
	mouse(110, 60, 0);
	mouse(110, 60, 2);
	mouse(110, 60, 0);
	t = event();
	CHECK(strncmp(t, "sli: value ", 11) == 0 && atoi(t+11) > 30 && atoi(t+11) < 70, "the slider: '%s'", t);
	closecontrolset(cs);
}

static Atfcase cases[] = {
	{"buttons", "button, textbutton", buttons, 60, "progs=drawfs"},
	{"entry", "entry, slider", entry, 60, "progs=drawfs"},
	{nil},
};

void
threadmain(int argc, char **argv)
{
	atfexits = endall;
	atfmain(argc, argv, cases);
}
