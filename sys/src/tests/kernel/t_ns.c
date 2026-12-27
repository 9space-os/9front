/* the name space: bind(2), unmount, unions, fd2path(2), chdir(2), rfork's RFNAMEG and RFCNAMEG */
#include <u.h>
#include <libc.h>
#include <atf.h>

static void
dir(char *s)
{
	int fd;

	fd = create(s, OREAD, DMDIR|0777);
	REQUIRE(fd >= 0, "mkdir %s: %r", s);
	close(fd);
}

static void
put(char *f, char *s)
{
	int fd;

	fd = create(f, OWRITE, 0666);
	REQUIRE(fd >= 0, "create %s: %r", f);
	REQUIRE(write(fd, s, strlen(s)) == strlen(s), "write %s: %r", f);
	close(fd);
}

static int
is(char *f, char *want)
{
	char buf[64];
	int fd, n;

	fd = open(f, OREAD);
	if(fd < 0)
		return want == nil;
	n = readn(fd, buf, sizeof buf-1);
	close(fd);
	if(n < 0)
		n = 0;
	buf[n] = 0;
	if(want != nil && strcmp(buf, want) == 0)
		return 1;
	werrstr("%s holds %q", f, buf);
	return 0;
}

static void
setup(void)
{
	dir("a"); put("a/f", "a"); put("a/onlya", "a");
	dir("b"); put("b/f", "b"); put("b/onlyb", "b");
	dir("c"); put("c/f", "c");
}

static void
replace(void)
{
	setup();
	REQUIRE(bind("b", "a", MREPL) >= 0, "bind: %r");
	CHECK(is("a/f", "b"), "%r");
	CHECK(is("a/onlya", nil), "hidden, but there: %r");
	/* what was there is still to be had by its name before: the bind is of the file, not the name */
	CHECK(is("b/f", "b"), "%r");
	REQUIRE(unmount("b", "a") >= 0, "unmount: %r");
	CHECK(is("a/f", "a"), "%r");
	/* a file on a file */
	REQUIRE(bind("b/f", "a/f", MREPL) >= 0, "bind of a file: %r");
	CHECK(is("a/f", "b"), "%r");
	CHECK(unmount(nil, "a/f") >= 0, "unmount of all: %r");
	CHECK(is("a/f", "a"), "%r");
	CHECK(bind("b/f", "a", MREPL) < 0, "a file bound on a directory");
	CHECK(bind("b", "a/f", MREPL) < 0, "a directory bound on a file");
	CHECK(bind("b/f", "a/f", MBEFORE) < 0, "a union of files");
	CHECK(bind("none", "a", MREPL) < 0, "no file bound");
	CHECK(bind("a", "none", MREPL) < 0, "bound on no file");
	CHECK(unmount(nil, "a") < 0, "unmount where nothing is mounted");
	CHECK(unmount("b", "a") < 0, "unmount of what is not there");
}

/* the names in d, in the order read */
static char*
ls(char *d)
{
	static char buf[512];
	char *p;
	Dir *e;
	int fd, i, n;

	fd = open(d, OREAD);
	REQUIRE(fd >= 0, "open %s: %r", d);
	n = dirreadall(fd, &e);
	close(fd);
	p = buf;
	*p = 0;
	for(i = 0; i < n; i++)
		p = seprint(p, buf+sizeof buf, "%s ", e[i].name);
	if(n > 0)
		free(e);
	return buf;
}

static int
count(char *s, char *w)
{
	int n;

	for(n = 0; (s = strstr(s, w)) != nil; s++)
		n++;
	return n;
}

static void
unions(void)
{
	char *s;
	int fd;

	setup();
	REQUIRE(bind("b", "a", MAFTER) >= 0, "bind -a: %r");
	CHECK(is("a/f", "a"), "%r");
	CHECK(is("a/onlyb", "b"), "%r");
	REQUIRE(bind("c", "a", MBEFORE) >= 0, "bind -b: %r");
	CHECK(is("a/f", "c"), "%r");
	CHECK(is("a/onlya", "a") && is("a/onlyb", "b"), "%r");
	s = ls("a");
	CHECK(count(s, "onlya ") == 1 && count(s, "onlyb ") == 1 && count(s, "f ") == 3, "the union's entries: %s", s);
	/* none of the three has MCREATE */
	fd = create("a/new", OWRITE, 0666);
	CHECK(fd < 0, "create in a union without MCREATE");
	close(fd);
	/* a file that exists is written where it is found */
	fd = create("a/onlyb", OWRITE, 0666);
	CHECK(fd >= 0, "create of an existing file of the union: %r");
	close(fd);
	CHECK(is("b/onlyb", ""), "%r");
	REQUIRE(unmount("b", "a") >= 0, "unmount of one: %r");
	CHECK(is("a/onlyb", nil), "still there: %r");
	CHECK(is("a/f", "c") && is("a/onlya", "a"), "the others went too: %r");
	REQUIRE(unmount(nil, "a") >= 0, "unmount of all: %r");
	CHECK(is("a/f", "a"), "%r");
	REQUIRE(bind("b", "a", MAFTER|MCREATE) >= 0, "bind -ac: %r");
	put("a/new", "new");
	CHECK(is("b/new", "new"), "not made in the element with MCREATE: %r");
	CHECK(unmount(nil, "a") >= 0 && is("a/new", nil), "%r");
}

static void
fdpath(void)
{
	char buf[256], wd[256], small[6];
	int fd;

	setup();
	REQUIRE(getwd(wd, sizeof wd) != nil, "getwd: %r");
	CHECK(strcmp(wd, "/tmp") == 0, "getwd: %s", wd);
	fd = open("a/../b/./f", OREAD);
	REQUIRE(fd2path(fd, buf, sizeof buf) >= 0, "fd2path: %r");
	CHECK(strcmp(buf, "/tmp/b/f") == 0, "%s", buf);
	REQUIRE(fd2path(fd, small, sizeof small) >= 0, "fd2path, a short buffer: %r");
	CHECK(strcmp(small, "/tmp/") == 0, "cut: %s", small);
	close(fd);
	CHECK(fd2path(fd, buf, sizeof buf) < 0, "fd2path of a closed descriptor");
	/* the name used to get there, and .. goes back out of a bind */
	REQUIRE(bind("b", "a", MREPL) >= 0, "bind: %r");
	fd = open("a/f", OREAD);
	fd2path(fd, buf, sizeof buf);
	CHECK(strcmp(buf, "/tmp/a/f") == 0, "through a bind: %s", buf);
	close(fd);
	REQUIRE(chdir("a") >= 0, "chdir: %r");
	CHECK(is("f", "b") && is("../c/f", "c"), "%r");
	REQUIRE(chdir("..") >= 0, "chdir: %r");
	getwd(wd, sizeof wd);
	CHECK(strcmp(wd, "/tmp") == 0, "cd ..: %s", wd);
	CHECK(chdir("c/f") < 0, "chdir to a file");
	CHECK(chdir("none") < 0, "chdir to nothing");
	CHECK(access("c/f", AEXIST) >= 0, "a failed chdir moved us: %r");
	CHECK(is("/tmp/../../../tmp/c/f", "c"), "dot-dot above the root: %r");
}

/* f in a child with these flags of rfork; its status */
static char*
child(int flags, void (*f)(void))
{
	static char buf[ERRMAX];
	Waitmsg *w;
	int pid;

	pid = rfork(RFPROC|flags);
	REQUIRE(pid >= 0, "rfork: %r");
	if(pid == 0){
		f();
		exits(nil);
	}
	w = wait();
	REQUIRE(w != nil && w->pid == pid, "wait: %r");
	strecpy(buf, buf+sizeof buf, w->msg);
	free(w);
	return buf;
}

static void
dobind(void)
{
	if(bind("b", "a", MREPL) < 0)
		exits("bind");
}

static void
clean(void)
{
	if(access("/tmp/a/f", AEXIST) >= 0 || access("/dev/null", AEXIST) >= 0)
		exits("the old name space is there");
	if(bind("#c", "/", MREPL) < 0)
		exits("bind in the new name space");
	if(access("/null", AEXIST) < 0)
		exits("no /null");
}

static void
nomount(void)
{
	int fd;

	if(rfork(RFNOMNT) < 0)
		exits("rfork");
	if(access("/dev/null", AEXIST) < 0)
		exits("a name that is mounted is gone");
	/* devices by # are not allowed any more, but the few of fork(2) */
	if((fd = open("#s", OREAD)) >= 0){
		close(fd);
		exits("#s opened");
	}
}

static void
groups(void)
{
	char *s;

	setup();
	s = child(RFFDG|RFNAMEG, dobind);
	CHECK(s[0] == 0, "%s", s);
	CHECK(is("a/f", "a"), "a bind in a copy (RFNAMEG) came to us: %r");
	s = child(RFFDG, dobind);
	CHECK(s[0] == 0, "%s", s);
	CHECK(is("a/f", "b"), "a bind in the same name space is not here: %r");
	s = child(RFFDG|RFCNAMEG, clean);
	CHECK(s[0] == 0, "RFCNAMEG: %s", s);
	s = child(RFFDG|RFNAMEG, nomount);
	CHECK(s[0] == 0, "RFNOMNT: %s", s);
	CHECK(rfork(RFNAMEG|RFCNAMEG) < 0, "RFNAMEG with RFCNAMEG");
}

/* a file server that goes: the names under its mount say so, and nothing hangs */
static void
gone(void)
{
	int p[2], fd;
	char buf[8];
	Waitmsg *w;

	dir("m");
	REQUIRE(pipe(p) >= 0, "pipe: %r");
	switch(fork()){
	case 0:
		close(p[1]);
		dup(p[0], 0);
		dup(p[0], 1);
		close(p[0]);
		execl("/bin/ramfs", "ramfs", "-i", nil);
		exits("exec");
	}
	close(p[0]);
	REQUIRE(mount(p[1], -1, "m", MREPL|MCREATE, "") >= 0, "mount: %r");
	put("m/f", "text");
	CHECK(is("m/f", "text"), "%r");
	fd = open("m/f", OREAD);
	CHECK(unmount(nil, "m") >= 0, "unmount: %r");
	CHECK(access("m/f", AEXIST) < 0, "unmounted, but there");
	CHECK(pread(fd, buf, 4, 0) == 4, "a file still open after the unmount: %r");
	close(fd);
	/* the last reference went: the server gets its end */
	alarm(20000);
	while((w = wait()) != nil)
		free(w);
	alarm(0);
}

static Atfcase cases[] = {
	{"replace", "MREPL, of files, what is refused", replace},
	{"union", "MBEFORE, MAFTER, MCREATE, unmount of one", unions},
	{"fd2path", "fd2path, getwd, dot-dot out of a bind", fdpath},
	{"rfork", "RFNAMEG, RFCNAMEG, RFNOMNT", groups},
	{"unmount", "a server ends with its last file", gone, 0, "progs=ramfs"},
	{nil},
};

void
main(int argc, char **argv)
{
	quotefmtinstall();
	atfmain(argc, argv, cases);
}
