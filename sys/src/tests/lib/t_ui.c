/* libui (ui(2)) against a server of the test: ctl and event as ui(4) has them, no window */
#include <u.h>
#include <libc.h>
#include <fcall.h>
#include <thread.h>
#include <9p.h>
#include <ui.h>
#include <atf.h>

/* the server's process and the test share the memory */
static char got[20000];		/* what ctl was written */
static int ngot;
static char *events[] = {
	"click b1\nenter t1 two words\ncl",	/* an event cut in two */
	"ick b2\n",
	"slide s1 40\nclose\n",
	nil,
};
static int evi;
static char name[32];

static void
endall(char *s)
{
	char b[64];

	snprint(b, sizeof b, "/srv/%s", name);
	remove(b);
	threadexitsall(s);
}

static void
fsread(Req *r)
{
	char *s;

	/* no read at an offset: each gives the next */
	s = events[evi];
	if(s == nil)
		r->ofcall.count = 0;
	else{
		evi++;
		r->ofcall.count = strlen(s);
		memmove(r->ofcall.data, s, r->ofcall.count);
	}
	respond(r, nil);
}

static void
fswrite(Req *r)
{
	char *s;
	int n;

	n = r->ifcall.count;
	r->ofcall.count = n;
	s = got+ngot;
	if(ngot+n >= sizeof got){
		respond(r, "too much");
		return;
	}
	memmove(s, r->ifcall.data, n);
	s[n] = 0;
	ngot += n;
	respond(r, strstr(s, "nosuch") != nil ? "no such node" : nil);
}

static Srv fs = {
	.read=	fsread,
	.write=	fswrite,
};

static void
serve(void)
{
	snprint(name, sizeof name, "uitest.%d", getpid());
	fs.tree = alloctree(nil, nil, DMDIR|0555, nil);
	createfile(fs.tree->root, "ctl", nil, 0222, nil);
	createfile(fs.tree->root, "event", nil, 0444, nil);
	threadpostmountsrv(&fs, name, nil, 0);
	close(create("mnt", OREAD, DMDIR|0755));
}

/* what one call wrote */
static void
wrote(char *want)
{
	CHECK(strcmp(got, want) == 0, "ctl got\n%snot\n%s", got, want);
	ngot = 0;
	got[0] = 0;
}

static void
ctl(void)
{
	Ui *u;

	serve();
	CHECK(uiopen("nosuch.ui", "/tmp/mnt") == nil, "a /srv entry that is not there");
	u = uiopen(name, "/tmp/mnt");
	REQUIRE(u != nil, "uiopen: %r");
	CHECK(strcmp(u->mtpt, "/tmp/mnt") == 0 && strcmp(u->srv, name) == 0, "%s at %s", u->srv, u->mtpt);
	CHECK(uictl(u, "add %s %s %d", "b1", "button", 5) == 0, "uictl: %r");
	wrote("begin\nadd b1 button 5\nend\n");
	CHECK(uictl(u, "one\ntwo\n") == 0, "uictl of two lines: %r");
	wrote("begin\none\ntwo\nend\n");
	CHECK(uictl(u, "set nosuch text x") < 0, "an error of ui was lost");
	ngot = 0;

	CHECK(uiset(u, "l", "text", "plain text") == 0, "uiset: %r");
	wrote("begin\nset l text plain text\nend\n");
	uiset(u, "l", "text", " it's\na\\b");
	wrote("begin\nset l text ' it''s\\na\\\\b'\nend\n");
	uiset(u, "l", "text", "");
	wrote("begin\nset l text ''\nend\n");
	uiset(u, "l", "text", "'");
	wrote("begin\nset l text ''''\nend\n");
	uiclose(u);
	CHECK(access("/tmp/mnt/ctl", AEXIST) < 0, "mounted after uiclose");
	uiclose(nil);
}

static void
event(void)
{
	Ui *u;
	Uievent e;

	serve();
	u = uiopen(name, "/tmp/mnt");
	REQUIRE(u != nil, "uiopen: %r");
	CHECK(uievent(u, &e) == 0 && strcmp(e.kind, "click") == 0 && strcmp(e.id, "b1") == 0 && e.arg[0] == 0, "click b1");
	CHECK(uievent(u, &e) == 0 && strcmp(e.kind, "enter") == 0 && strcmp(e.id, "t1") == 0 && strcmp(e.arg, "two words") == 0, "enter: %s", e.arg);
	CHECK(uievent(u, &e) == 0 && strcmp(e.kind, "click") == 0 && strcmp(e.id, "b2") == 0, "an event in two reads: %s", e.kind);
	CHECK(uievent(u, &e) == 0 && strcmp(e.kind, "slide") == 0 && atoi(e.arg) == 40, "slide: %s", e.arg);
	CHECK(uievent(u, &e) == 0 && strcmp(e.kind, "close") == 0 && e.id == nil, "close");
	CHECK(uievent(u, &e) < 0, "an event after the end");
	uiclose(u);
}

static Atfcase cases[] = {
	{"ctl", "transactions, quoting, errors", ctl},
	{"event", "events and their fields", event},
	{nil},
};

void
threadmain(int argc, char **argv)
{
	atfexits = endall;
	atfmain(argc, argv, cases);
}
