/* cases that end in each way atfrun(1) tells apart; t_atfrun runs them */
#include <u.h>
#include <libc.h>
#include <atf.h>

static void
pass(void)
{
	CHECK(1 == 1, "arithmetic");
	atfcheck("two", 2 == 2, nil);
}

static void
twofail(void)
{
	print("said before\n");
	atfcheck("first", 0, "got %d", 1);
	atfcheck("second", 1, nil);
	atfcheck("third", 0, nil);
}

static void
require(void)
{
	atfrequire("needed", 0, "is not there");
	atfcheck("after it", 0, nil);
}

static void
skip(void)
{
	atfskip("no such thing here");
}

static void
xfail(void)
{
	atfxfail("known bug");
	CHECK(0, "it is wrong");
}

static void
xfailpasses(void)
{
	atfxfail("known bug");
	CHECK(1, "it is right");
}

static void
crash(void)
{
	*(int*)1 = 0;
}

static void
early(void)
{
	exits(nil);
}

static void
hang(void)
{
	for(;;)
		sleep(1000);
}

/* ignores every note but kill, spins */
static void
deaf(void)
{
	for(;;)
		;
}

static void
child(int flags)
{
	switch(rfork(RFPROC|RFFDG|flags)){
	case -1:
		sysfatal("rfork: %r");
	case 0:
		for(;;)
			sleep(1000);
	}
}

static void
leaves(void)
{
	child(0);
}

/* as APE's setsid */
static void
leavesapart(void)
{
	child(RFNOTEG|RFNOWAIT);
	child(RFNOTEG|RFNOWAIT|RFNAMEG|RFENVG);
}

static void
hangsapart(void)
{
	child(RFNOTEG|RFNOWAIT);
	hang();
}

/* a child that goes a little later is no leftover */
static void
slowchild(void)
{
	switch(rfork(RFPROC|RFFDG|RFNOWAIT)){
	case -1:
		sysfatal("rfork: %r");
	case 0:
		sleep(500);
		exits(nil);
	}
}

static void
childfails(void)
{
	Waitmsg *w;

	switch(fork()){
	case -1:
		sysfatal("fork: %r");
	case 0:
		atfcheck("in the child", 0, nil);
		exits(nil);
	}
	w = wait();
	atfcheck("the child's wait", w != nil, "%r");
}

/* what an earlier case did must not be seen: run twice by t_atfrun */
static void
clean(void)
{
	Dir *d;
	int fd, n;

	fd = open(".", OREAD);
	n = dirreadall(fd, &d);
	atfcheck("empty directory", n == 0, "%d files", n);
	close(fd);
	atfcheck("no environment of another case", getenv("h_cases") == nil, nil);
	putenv("h_cases", "1");
	fd = dup(0, -1);
	atfcheck("no descriptor of ours", fd == 3, "%d", fd);
	fd = create("/tmp/left", OWRITE, 0444);
	atfcheck("create", fd >= 0, "%r");
	fd = create("dir", OREAD, DMDIR|0777);
	atfcheck("create a directory", fd >= 0, "%r");
}

static void
nons(void)
{
	rfork(RFCNAMEG);
	atfcheck("fails without a name space", 0, nil);
}

static void
var(void)
{
	print("fs is %s\n", atfvar("fs", "unset"));
	atfcheck("fs", strcmp(atfvar("fs", "unset"), "ramfs") == 0, "%s", atfvar("fs", "unset"));
}

static void
nothing(void)
{
}

static Atfcase cases[] = {
	{"pass", "two checks", pass},
	{"twofail", nil, twofail},
	{"require", nil, require},
	{"skip", nil, skip},
	{"xfail", nil, xfail},
	{"xfailpasses", nil, xfailpasses},
	{"crash", nil, crash},
	{"early", nil, early},
	{"hang", nil, hang, 1},
	{"deaf", nil, deaf, 1},
	{"leaves", nil, leaves},
	{"leavesapart", nil, leavesapart},
	{"hangsapart", nil, hangsapart, 1},
	{"slowchild", nil, slowchild},
	{"childfails", nil, childfails},
	{"clean", nil, clean},
	{"nons", nil, nons},
	{"var", nil, var},
	{"otherarch", nil, nothing, 0, "arch=pdp11 vax"},
	{"noprog", nil, nothing, 0, "progs=no-such-program"},
	{"known", nil, twofail},
	{"knownpasses", nil, pass},
	{"knownskip", nil, crash},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
