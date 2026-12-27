/* libdisk: disk(2) on a file, proto(2) */
#include <u.h>
#include <libc.h>
#include <disk.h>
#include <atf.h>

static void
file(char *name, char *s)
{
	int fd, n;

	n = strlen(s);
	fd = create(name, OWRITE, 0644);
	REQUIRE(fd >= 0 && write(fd, s, n) == n, "%s: %r", name);
	close(fd);
}

static void
plain(void)
{
	Disk *d;
	char b[4];
	int fd;

	fd = create("img", ORDWR, 0666);
	REQUIRE(fd >= 0 && pwrite(fd, "end", 3, 64*1024*1024-3) == 3, "img: %r");
	close(fd);
	d = opendisk("/tmp/img", 0, 0);
	REQUIRE(d != nil, "opendisk: %r");
	CHECK(d->type == Tfile, "type %d", d->type);
	CHECK(d->size == 64*1024*1024 && d->secsize == 512 && d->secs == 128*1024, "size %lld, %lld of %lld", d->size, d->secs, d->secsize);
	CHECK(d->offset == 0 && d->rdonly == 0, "offset %lld", d->offset);
	CHECK(strcmp(d->prefix, "/tmp/img") == 0 || strcmp(d->prefix, "/tmp/") == 0, "prefix %s", d->prefix);
	CHECK(d->h > 0 && d->h <= 255 && d->s > 0 && d->s <= 63 && d->c > 0, "geometry %d %d %d", d->c, d->h, d->s);
	CHECK(pread(d->fd, b, 3, d->size-3) == 3 && memcmp(b, "end", 3) == 0, "read: %r");
	CHECK(pwrite(d->wfd, "new", 3, 0) == 3, "write: %r");
	CHECK(pread(d->fd, b, 3, 0) == 3 && memcmp(b, "new", 3) == 0, "read what was written");
	d = opendisk("/tmp/img", 1, 1);
	CHECK(d != nil && d->rdonly && pwrite(d->wfd, "x", 1, 0) < 0, "a disk for reading");
	CHECK(opendisk("/tmp/img", 0, 1) != nil, "with noctl: %r");
	CHECK(opendisk("/no/such/disk", 1, 1) == nil, "a disk that is not there");
}

typedef struct Got Got;
struct Got
{
	char	s[2000];
	char	*p;
	int	warned;
};

static void
get(char *new, char *old, Dir *d, void *a)
{
	Got *g;

	g = a;
	g->p = seprint(g->p, g->s+sizeof g->s, "%s=%s:%luo:%s:%s\n", new, old, d->mode & (DMDIR|0777), d->uid, d->gid);
}

static void
warn(char *msg, void *a)
{
	print("%s\n", msg);
	((Got*)a)->warned++;
}

static int
linecmp(void *a, void *b)
{
	return strcmp(*(char**)a, *(char**)b);
}

/* the files come as the directory has them */
static void
sortlines(char *s)
{
	char t[2000], *f[50], *p;
	int i, n;

	strecpy(t, t+sizeof t, s);
	n = getfields(t, f, nelem(f), 1, "\n");
	qsort(f, n, sizeof f[0], linecmp);
	p = s;
	for(i = 0; i < n; i++)
		p += sprint(p, "%s\n", f[i]);
}

static void
proto(char *text, char *want, int warned)
{
	Got g;

	file("proto", text);
	memset(&g, 0, sizeof g);
	g.p = g.s;
	CHECK(rdproto("/tmp/proto", "/tmp/root", get, warn, &g) == 0, "rdproto: %r");
	sortlines(g.s);
	CHECK(strcmp(g.s, want) == 0, "for\n%sgot\n%snot\n%s", text, g.s, want);
	CHECK(g.warned == warned, "%d warnings, not %d", g.warned, warned);
}

static void
protos(void)
{
	Got g;

	close(create("root", OREAD, DMDIR|0755));
	close(create("root/d", OREAD, DMDIR|0755));
	close(create("root/d/e", OREAD, DMDIR|0755));
	file("root/a", "a");
	file("root/d/b", "b");
	file("root/d/c.o", "c");
	file("root/d/e/deep", "deep");

	proto("# a comment\n\na - u g\nd d700 u g\n\tb 600 v h\n",
		"/a=/tmp/root/a:644:u:g\n/d/b=/tmp/root/d/b:600:v:h\n/d=/tmp/root/d:20000000700:u:g\n", 0);
	proto("new 640 u g /d/b\n", "/new=/tmp/root/d/b:640:u:g\n", 0);
	proto("new 640 u g /tmp/other\n", "", 1);
	proto("uid=u\ngid=g\na\n", "/a=/tmp/root/a:644:u:g\n", 0);
	proto("uid=u\ngid=g\nskip=\\.o$\nd\n\t+\n",
		"/d/b=/tmp/root/d/b:644:u:g\n/d/e/deep=/tmp/root/d/e/deep:644:u:g\n/d/e=/tmp/root/d/e:20000000755:u:g\n/d=/tmp/root/d:20000000755:u:g\n", 0);
	proto("uid=u\ngid=g\nd\n\t*\n",
		"/d/b=/tmp/root/d/b:644:u:g\n/d/c.o=/tmp/root/d/c.o:644:u:g\n/d=/tmp/root/d:20000000755:u:g\n", 0);
	proto("uid=u\ngid=g\nnone\na\n", "/a=/tmp/root/a:644:u:g\n", 1);
	putenv("what", "a");
	proto("uid=u\ngid=g\n$what\n", "/a=/tmp/root/a:644:u:g\n", 0);
	memset(&g, 0, sizeof g);
	g.p = g.s;
	CHECK(rdproto("/no/such/proto", "/tmp/root", get, warn, &g) < 0, "a proto that is not there");
}

static Atfcase cases[] = {
	{"plain", "opendisk of a file", plain},
	{"protos", "rdproto", protos},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
