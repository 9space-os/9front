/* descriptors: dup(2), pipe(2), seek(2), read(2), errstr(2), close on exec, bad arguments */
#include <u.h>
#include <libc.h>
#include <fcall.h>
#include <atf.h>

static void
fdup(void)
{
	int a, b, fd;
	char buf[8];

	a = create("f", ORDWR, 0666);
	REQUIRE(a >= 0, "create: %r");
	write(a, "abcdef", 6);
	b = dup(a, -1);
	REQUIRE(b >= 0 && b != a, "dup: %r");
	/* one offset */
	seek(a, 2, 0);
	CHECK(read(b, buf, 1) == 1 && buf[0] == 'c', "the copy's offset: %c", buf[0]);
	CHECK(seek(a, 0, 1) == 3, "the offset after the copy's read");
	CHECK(dup(a, 50) == 50, "dup to 50: %r");
	CHECK(pread(50, buf, 1, 0) == 1 && buf[0] == 'a', "read of 50: %r");
	/* onto an open one: that is closed first */
	fd = open("/dev/null", OREAD);
	CHECK(dup(a, fd) == fd && pread(fd, buf, 1, 5) == 1 && buf[0] == 'f', "dup onto an open one: %r");
	close(a);
	CHECK(pread(b, buf, 1, 0) == 1, "the copy after the close: %r");
	CHECK(dup(a, -1) < 0, "dup of a closed one");
	CHECK(dup(-1, -1) < 0, "dup of -1");
	CHECK(dup(b, 1<<30) < 0, "dup to 1<<30");
	CHECK(close(a) < 0, "close of a closed one");
	/* the lowest free one */
	close(b);
	CHECK((fd = open("/dev/null", OREAD)) == (a < b ? a : b), "open returned %d, not the lowest free one", fd);
}

static void
fpipe(void)
{
	int p[2], n, i;
	char buf[100];
	uchar *big;
	Waitmsg *w;
	long tot;

	REQUIRE(pipe(p) >= 0, "pipe: %r");
	/* both ways, a write's bounds stay */
	write(p[0], "hello", 5);
	write(p[0], "world!", 6);
	CHECK((n = read(p[1], buf, sizeof buf)) == 5, "first message of %d bytes", n);
	CHECK((n = read(p[1], buf, 2)) == 2 && memcmp(buf, "wo", 2) == 0, "part of the second: %d", n);
	CHECK((n = read(p[1], buf, sizeof buf)) == 4 && memcmp(buf, "rld!", 4) == 0, "its rest: %d", n);
	write(p[1], "back", 4);
	CHECK((n = read(p[0], buf, sizeof buf)) == 4, "the other way: %d", n);
	/* more than its buffer, by a child */
	switch(fork()){
	case 0:
		close(p[1]);
		big = malloc(1<<20);
		for(i = 0; i < 1<<20; i++)
			big[i] = i%251;
		if(write(p[0], big, 1<<20) != 1<<20)
			exits("write");
		exits(nil);
	}
	close(p[0]);
	big = malloc(70000);
	tot = 0;
	while((n = read(p[1], big, 70000)) > 0)
		for(i = 0; i < n; i++, tot++)
			REQUIRE(big[i] == tot%251, "byte %ld", tot);
	CHECK(n == 0 && tot == 1<<20, "%ld bytes, then %d", tot, n);
	CHECK(read(p[1], buf, 1) <= 0, "read after the end");
	w = wait();
	CHECK(w != nil && w->msg[0] == 0, "the writer: %s", w != nil ? w->msg : "none");
}

static char got[ERRMAX];

static int
catch(void*, char *s)
{
	strecpy(got, got+sizeof got, s);
	return 1;
}

static void
closedpipe(void)
{
	int p[2];
	char err[ERRMAX];

	atnotify(catch, 1);
	pipe(p);
	close(p[0]);
	CHECK(write(p[1], "x", 1) < 0, "write to a closed pipe");
	rerrstr(err, sizeof err);
	CHECK(strstr(got, "sys: write on closed pipe") != nil, "the note: %q", got);
}

static void
ferrstr(void)
{
	char buf[ERRMAX], small[8];

	werrstr("first %d", 1);
	strcpy(buf, "second");
	errstr(buf, sizeof buf);
	CHECK(strcmp(buf, "first 1") == 0, "errstr gave %q", buf);
	rerrstr(buf, sizeof buf);
	CHECK(strcmp(buf, "second") == 0, "and holds %q", buf);
	open("/no/such/file", OREAD);
	rerrstr(buf, sizeof buf);
	CHECK(strstr(buf, "does not exist") != nil || strstr(buf, "not found") != nil, "open of no file: %q", buf);
	werrstr("a longer string");
	strcpy(small, "s");
	errstr(small, sizeof small);
	CHECK(strlen(small) < sizeof small && strncmp(small, "a longer", strlen(small)) == 0, "into 8 bytes: %q", small);
	/* a call that succeeds leaves it */
	werrstr("kept");
	close(open("/dev/null", OREAD));
	rerrstr(buf, sizeof buf);
	CHECK(strcmp(buf, "kept") == 0, "after a good call: %q", buf);
}

static void
cexec(void)
{
	char a[16], b[16];
	int fd, fd2;
	Waitmsg *w;

	fd = open("/dev/null", OREAD|OCEXEC);
	fd2 = open("/dev/null", OREAD);
	REQUIRE(fd >= 0 && fd2 >= 0, "open: %r");
	snprint(a, sizeof a, "/fd/%d", fd);
	snprint(b, sizeof b, "/fd/%d", fd2);
	switch(fork()){
	case 0:
		execl("/bin/test", "test", "!", "-e", a, "-a", "-e", b, nil);
		exits("exec");
	}
	w = wait();
	CHECK(w != nil && w->msg[0] == 0, "OCEXEC: %s", w != nil ? w->msg : "no child");
}

/* pointers and lengths that are wrong: an error, or a note, but no crash and no success */
static void
badargs(void)
{
	char buf[64], *bad;
	int fd, p[2];

	atnotify(catch, 1);
	bad = (char*)8;
	fd = open("/dev/zero", OREAD);
	REQUIRE(fd >= 0, "open: %r");
#define	BAD(e)	do{ got[0] = 0; if((e) >= 0) atfcheckat(__FILE__, __LINE__, 0, "succeeded with a bad argument"); else atfcheck(nil, 1, nil); }while(0)
	BAD(read(fd, bad, 100));
	BAD(read(fd, buf, -1));
	BAD(read(99, buf, 1));
	BAD(read(-1, buf, 1));
	BAD(write(fd, bad, 100));
	BAD(open(bad, OREAD));
	BAD(open("", OREAD));
	BAD(open("/dev/null", 077777));
	BAD(create(bad, OWRITE, 0666));
	BAD(stat("/dev/null", (uchar*)bad, 1000));
	BAD(fd2path(fd, bad, 100));
	BAD(pread(fd, buf, 10, -5));
	BAD(seek(fd, 0, 17));
	BAD(chdir(bad));
	BAD(remove(bad));
	BAD(bind(bad, "/tmp", MREPL));
	BAD(exec("/bin/cat", (char**)bad));
	BAD(await(bad, 100));
	BAD(rfork(~0));
	BAD(brk((void*)~(uintptr)0));
	BAD(wstat("/dev/null", (uchar*)buf, 3));
	BAD(pipe((int*)bad));
	/* we still work */
	CHECK(pipe(p) >= 0 && write(p[0], "x", 1) == 1 && read(p[1], buf, 1) == 1, "afterwards: %r");
}

/* a stat buffer that is too short: the size it needs (stat(2)) */
static void
shortstat(void)
{
	uchar b[512];
	int n, m;

	n = stat("/dev/null", b, sizeof b);
	REQUIRE(n > BIT16SZ, "stat: %r");
	CHECK(statcheck(b, n) >= 0, "statcheck");
	m = stat("/dev/null", b, BIT16SZ);
	CHECK(m == BIT16SZ && GBIT16(b)+BIT16SZ == n, "with 2 bytes: %d, needs %d of %d", m, GBIT16(b)+BIT16SZ, n);
	CHECK(stat("/dev/null", b, 1) < 0, "with 1 byte");
}

/* many: past what a table starts with */
static void
many(void)
{
	enum { N = 1000 };
	int fd[N], i, n;
	char c;

	for(n = 0; n < N; n++)
		if((fd[n] = open("/dev/zero", OREAD)) < 0)
			break;
	CHECK(n > 90, "only %d descriptors: %r", n);
	for(i = 0; i < n; i++)
		if(read(fd[i], &c, 1) != 1){
			atffail("read of descriptor %d: %r", fd[i]);
			break;
		}
	for(i = 0; i < n; i++)
		close(fd[i]);
	print("%d descriptors\n", n);
}

static Atfcase cases[] = {
	{"dup", "one offset, a given number, the lowest", fdup},
	{"pipe", "messages, both ways, a megabyte, the end", fpipe},
	{"closedpipe", "the note of a write to a closed pipe", closedpipe},
	{"errstr", "errstr exchanges, a good call leaves it", ferrstr},
	{"ocexec", "OCEXEC", cexec},
	{"badargs", "bad pointers, descriptors, modes", badargs},
	{"shortstat", "stat into a short buffer", shortstat},
	{"many", "a thousand descriptors", many},
	{nil},
};

void
main(int argc, char **argv)
{
	quotefmtinstall();
	atfmain(argc, argv, cases);
}
