/*
 * What open(2), stat(2), read(2), dirread(2) and section 5 of the manual say
 * of files, on the directory $dir (atfrun -v dir=...; default /tmp).  The
 * scripts t_* start each file server and run these cases on it (fs.rc).
 */
#include <u.h>
#include <libc.h>
#include <atf.h>

static char *dir;

enum { Big = 300*1024 + 17 };

static char*
name(char *f)
{
	static char buf[4][256];
	static int n;

	n = (n+1)%4;
	snprint(buf[n], sizeof buf[n], "%s/%s", dir, f);
	return buf[n];
}

static int
mk(char *f, int mode, ulong perm)
{
	int fd;

	fd = create(name(f), mode, perm);
	REQUIRE(fd >= 0, "create %s: %r", f);
	return fd;
}

static void
put(char *f, char *s)
{
	int fd;

	fd = mk(f, OWRITE, 0666);
	REQUIRE(write(fd, s, strlen(s)) == strlen(s), "write %s: %r", f);
	close(fd);
}

/* the file holds exactly s */
static void
holds(char *f, char *s)
{
	char buf[256];
	int fd, n;

	fd = open(name(f), OREAD);
	REQUIRE(fd >= 0, "open %s: %r", f);
	n = readn(fd, buf, sizeof buf-1);
	close(fd);
	REQUIRE(n >= 0, "read %s: %r", f);
	buf[n] = 0;
	CHECK(n == strlen(s) && strcmp(buf, s) == 0, "%s holds %d bytes: %q, not %q", f, n, buf, s);
}

static Dir*
st(char *f)
{
	Dir *d;

	d = dirstat(name(f));
	REQUIRE(d != nil, "stat %s: %r", f);
	return d;
}

static uchar
pat(vlong o)
{
	return o*7 + (o>>8)*13 + (o>>16);
}

static void
fcreate(void)
{
	Dir *d;
	int fd;

	fd = mk("a", OWRITE, 0640);
	close(fd);
	d = st("a");
	CHECK(strcmp(d->name, "a") == 0, "its name is %q", d->name);
	CHECK(d->length == 0, "a new file's length: %lld", d->length);
	CHECK((d->mode & ~0777) == 0 && (d->mode & 0600) == 0600, "mode %luo", d->mode);
	CHECK((d->qid.type & QTDIR) == 0, "qid type %x", d->qid.type);
	CHECK(d->mtime + 3600 > time(0) && d->mtime < time(0) + 3600, "mtime %lud, now %ld", d->mtime, time(0));
	free(d);
	put("a", "some text");
	holds("a", "some text");
	d = st("a");
	CHECK(d->length == 9, "length %lld", d->length);
	free(d);
	/* the file exists: made empty, its permissions stay */
	d = st("a");
	fd = mk("a", OWRITE, 0777);
	close(fd);
	holds("a", "");
	{
		Dir *e = st("a");

		CHECK(e->mode == d->mode, "create of an existing file: mode %luo, was %luo", e->mode, d->mode);
		CHECK(e->qid.path == d->qid.path, "create of an existing file: another qid.path");
		free(e);
	}
	free(d);
	CHECK(create(name("a"), OWRITE|OEXCL, 0666) < 0, "OEXCL of an existing file succeeded");
	fd = create(name("b"), OWRITE|OEXCL, 0666);
	CHECK(fd >= 0, "OEXCL of a new file: %r");
	close(fd);
	CHECK(open(name("none"), OREAD) < 0, "open of no file succeeded");
	CHECK(create(name("none/x"), OWRITE, 0666) < 0, "create in no directory succeeded");
	CHECK(create(name("a/x"), OWRITE, 0666) < 0, "create in a file succeeded");
}

static void
readwrite(void)
{
	uchar *b;
	int fd, i, n, sz;
	vlong o;
	static int size[] = {1, 511, 512, 4095, 4096, 8191, 8192, 8193, 65536, 100000};

	b = malloc(100000);
	fd = mk("big", ORDWR, 0666);
	/* writes of odd sizes, read back in other sizes */
	for(o = 0, n = 0; o < Big; o += sz, n++){
		sz = size[(n*7)%nelem(size)];
		if(o + sz > Big)
			sz = Big - o;
		for(i = 0; i < sz; i++)
			b[i] = pat(o+i);
		REQUIRE(pwrite(fd, b, sz, o) == sz, "write %d at %lld: %r", sz, o);
	}
	CHECK(pread(fd, b, 1, Big) == 0, "read at the end is not 0");
	CHECK(pread(fd, b, 100, Big+100000) == 0, "read past the end is not 0");
	close(fd);
	fd = open(name("big"), OREAD);
	REQUIRE(fd >= 0, "open: %r");
	for(o = 0, n = 0; o < Big; n++){
		sz = size[(n*3+1)%nelem(size)];
		i = pread(fd, b, sz, o);
		REQUIRE(i > 0, "read %d at %lld: %d %r", sz, o, i);
		for(sz = i, i = 0; i < sz; i++)
			REQUIRE(b[i] == pat(o+i), "byte %lld is %#x, not %#x", o+i, b[i], pat(o+i));
		o += sz;
	}
	CHECK(o == Big, "%lld bytes read of %d", o, Big);
	/* the offset of the descriptor */
	CHECK(seek(fd, -5, 2) == Big-5, "seek from the end: %r");
	CHECK(read(fd, b, 100) == 5, "read of the last 5 bytes");
	CHECK(seek(fd, 0, 1) == Big, "the offset after it");
	CHECK(write(fd, b, 1) < 0, "write to a file open for reading succeeded");
	close(fd);
	/* in the middle */
	fd = open(name("big"), ORDWR);
	REQUIRE(pwrite(fd, "XYZ", 3, 8191) == 3, "write: %r");
	REQUIRE(pread(fd, b, 5, 8190) == 5, "read: %r");
	CHECK(b[0] == pat(8190) && memcmp(b+1, "XYZ", 3) == 0 && b[4] == pat(8194), "bytes written across a block: %.5s", (char*)b);
	close(fd);
	fd = open(name("big"), OWRITE);
	CHECK(read(fd, b, 1) < 0, "read of a file open for writing succeeded");
	close(fd);
	free(b);
}

static void
hole(void)
{
	uchar b[256];
	int fd, i, n;
	vlong o;
	Dir *d;

	fd = mk("h", ORDWR, 0666);
	REQUIRE(write(fd, "begin", 5) == 5, "write: %r");
	REQUIRE(pwrite(fd, "end", 3, 200000) == 3, "write past the end: %r");
	d = dirfstat(fd);
	REQUIRE(d != nil, "fstat: %r");
	CHECK(d->length == 200003, "length %lld", d->length);
	free(d);
	for(o = 5; o < 200000; o += n){
		n = sizeof b;
		if(o + n > 200000)
			n = 200000 - o;
		n = pread(fd, b, n, o);
		REQUIRE(n > 0, "read at %lld: %r", o);
		for(i = 0; i < n; i++)
			REQUIRE(b[i] == 0, "byte %lld of the hole is %#x", o+i, b[i]);
	}
	CHECK(pread(fd, b, 10, 200000) == 3 && memcmp(b, "end", 3) == 0, "the end");
	close(fd);
}

static void
truncate(void)
{
	uchar b[64];
	int fd, i;
	Dir d, *s;

	put("t", "0123456789");
	fd = open(name("t"), OWRITE|OTRUNC);
	REQUIRE(fd >= 0, "OTRUNC: %r");
	close(fd);
	holds("t", "");
	put("t", "0123456789");
	nulldir(&d);
	d.length = 4;
	REQUIRE(dirwstat(name("t"), &d) >= 0, "wstat of a shorter length: %r");
	holds("t", "0123");
	/* longer again: what was cut off does not come back */
	fd = open(name("t"), ORDWR);
	REQUIRE(pwrite(fd, "x", 1, 9) == 1, "write: %r");
	REQUIRE(pread(fd, b, 10, 0) == 10, "read: %r");
	for(i = 4; i < 9; i++)
		CHECK(b[i] == 0, "byte %d after cut and growth: %#x", i, b[i]);
	close(fd);
	d.length = 5000;
	if(dirwstat(name("t"), &d) >= 0){
		s = st("t");
		CHECK(s->length == 5000, "wstat of a longer length: %lld", s->length);
		free(s);
	}else
		print("wstat of a longer length: %r\n");
}

static void
append(void)
{
	int a, b;

	a = mk("log", OWRITE, DMAPPEND|0666);
	b = open(name("log"), OWRITE);
	REQUIRE(b >= 0, "open: %r");
	CHECK(write(a, "1", 1) == 1 && write(b, "2", 1) == 1 && pwrite(a, "3", 1, 0) == 1, "write: %r");
	close(a);
	close(b);
	holds("log", "123");
	/* OTRUNC has no effect on it: open(5) */
	a = open(name("log"), OWRITE|OTRUNC);
	if(a >= 0){
		write(a, "4", 1);
		close(a);
		holds("log", "1234");
	}
}

static void
excl(void)
{
	int a, b;

	a = mk("lock", ORDWR, DMEXCL|0666);
	b = open(name("lock"), OREAD);
	CHECK(b < 0, "a second open of an exclusive file succeeded");
	close(b);
	close(a);
	b = open(name("lock"), OREAD);
	CHECK(b >= 0, "open after the close: %r");
	close(b);
}

static void
rclose(void)
{
	int fd, fd2;

	fd = mk("tmp", ORDWR|ORCLOSE, 0666);
	CHECK(access(name("tmp"), AEXIST) >= 0, "gone too early: %r");
	fd2 = dup(fd, -1);
	close(fd);
	CHECK(access(name("tmp"), AEXIST) >= 0, "gone with a copy still open: %r");
	close(fd2);
	CHECK(access(name("tmp"), AEXIST) < 0, "still there after the last close");
}

static void
frename(void)
{
	Dir d, *s;
	char buf[8];
	int fd;

	put("old", "text");
	put("other", "other");
	nulldir(&d);
	d.name = "new";
	REQUIRE(dirwstat(name("old"), &d) >= 0, "rename: %r");
	CHECK(access(name("old"), AEXIST) < 0, "the old name is still there");
	holds("new", "text");
	/* open meanwhile */
	fd = open(name("new"), ORDWR);
	REQUIRE(fd >= 0, "open: %r");
	d.name = "newer";
	REQUIRE(dirfwstat(fd, &d) >= 0, "rename of an open file: %r");
	CHECK(pread(fd, buf, 4, 0) == 4 && memcmp(buf, "text", 4) == 0, "read after the rename: %r");
	CHECK(pwrite(fd, "T", 1, 0) == 1, "write after the rename: %r");
	/* fstat's name is no check: the kernel puts the one it was opened by there */
	s = st("newer");
	CHECK(strcmp(s->name, "newer") == 0, "stat calls it %q", s->name);
	free(s);
	close(fd);
	holds("newer", "Text");
	/* onto another: refused, both stay */
	d.name = "other";
	CHECK(dirwstat(name("newer"), &d) < 0, "rename onto an existing file succeeded");
	holds("other", "other");
	holds("newer", "Text");
	d.name = "a/b";
	CHECK(dirwstat(name("newer"), &d) < 0, "a name with a slash succeeded");
	/* a directory */
	fd = mk("dir", OREAD, DMDIR|0777);
	close(fd);
	put("dir/f", "f");
	d.name = "dir2";
	REQUIRE(dirwstat(name("dir"), &d) >= 0, "rename of a directory: %r");
	holds("dir2/f", "f");
}

static void
setstat(void)
{
	Dir d, *s, *t;

	put("w", "w");
	nulldir(&d);
	d.mtime = 1000000000;
	REQUIRE(dirwstat(name("w"), &d) >= 0, "mtime: %r");
	nulldir(&d);
	d.mode = 0444;
	REQUIRE(dirwstat(name("w"), &d) >= 0, "mode: %r");
	s = st("w");
	CHECK(s->mtime == 1000000000, "mtime %lud", s->mtime);
	CHECK((s->mode & 0777) == 0444, "mode %luo", s->mode);
	if(atfvar("perms", "yes")[0] == 'y')	/* else it is served without them, for the test to be a user */
		CHECK(open(name("w"), OWRITE) < 0, "open of a read-only file for writing succeeded");
	/* nothing to change: only a sync */
	nulldir(&d);
	CHECK(dirwstat(name("w"), &d) >= 0, "null wstat: %r");
	t = st("w");
	CHECK(t->mtime == s->mtime && t->mode == s->mode && t->length == s->length && t->qid.path == s->qid.path, "null wstat changed something");
	free(t);
	/* the directory bit is not to be changed */
	nulldir(&d);
	d.mode = DMDIR|0777;
	CHECK(dirwstat(name("w"), &d) < 0, "a file made a directory by wstat");
	/* all or nothing: stat(5) */
	put("x", "x");
	nulldir(&d);
	d.name = "x";
	d.mtime = 5;
	CHECK(dirwstat(name("w"), &d) < 0, "rename onto x");
	t = st("w");
	CHECK(t->mtime == s->mtime, "a refused wstat changed the mtime: %lud", t->mtime);
	free(t);
	free(s);
}

static void
version(void)
{
	Dir *a, *b;
	int fd;

	put("v", "1");
	put("u", "1");
	a = st("v");
	b = st("u");
	CHECK(a->qid.path != b->qid.path, "two files with qid.path %#llux", a->qid.path);
	free(b);
	fd = open(name("v"), OWRITE);
	write(fd, "2", 1);
	close(fd);
	b = st("v");
	CHECK(a->qid.path == b->qid.path, "its qid.path changed by a write");
	CHECK(a->qid.vers != b->qid.vers, "its qid.vers did not change by a write");
	free(a);
	/* removed and made again: another file */
	remove(name("v"));
	put("v", "3");
	a = st("v");
	CHECK(a->qid.path != b->qid.path, "a new file of the same name has the old one's qid.path");
	free(a);
	free(b);
}

static void
fremove(void)
{
	int fd;

	put("r", "r");
	REQUIRE(remove(name("r")) >= 0, "remove: %r");
	CHECK(access(name("r"), AEXIST) < 0, "still there");
	CHECK(remove(name("r")) < 0, "removed twice");
	close(mk("d", OREAD, DMDIR|0777));
	put("d/f", "f");
	CHECK(remove(name("d")) < 0, "a directory with a file in it was removed");
	holds("d/f", "f");
	CHECK(remove(name("d/f")) >= 0 && remove(name("d")) >= 0, "remove: %r");
	fd = open(name("d"), OREAD);
	CHECK(fd < 0, "the directory is still there");
	close(fd);
}

/* dir's entries, each once */
static void
bigdir(void)
{
	enum { N = 500 };
	static uchar seen[N];
	char buf[64];
	Dir *d;
	int fd, i, n, k, extra;

	close(mk("many", OREAD, DMDIR|0777));
	for(i = 0; i < N; i++){
		snprint(buf, sizeof buf, "many/file-with-a-longer-name-%d", i);
		close(mk(buf, OWRITE, 0666));
	}
	for(k = 0; k < 2; k++){
		memset(seen, 0, sizeof seen);
		fd = open(name("many"), OREAD);
		REQUIRE(fd >= 0, "open: %r");
		extra = 0;
		while((n = dirread(fd, &d)) > 0){
			for(i = 0; i < n; i++)
				if(strncmp(d[i].name, "file-with-a-longer-name-", 24) == 0)
					seen[atoi(d[i].name+24)]++;
				else
					extra++;
			free(d);
		}
		REQUIRE(n == 0, "dirread: %r");
		close(fd);
		n = 0;
		for(i = 0; i < N; i++)
			if(seen[i] != (k == 0 || i%2 != 0))
				n++;
		CHECK(n == 0 && extra == 0, "%d names missing or twice, %d others%s", n, extra, k ? ", every other removed" : "");
		if(k == 0)
			for(i = 0; i < N; i += 2){
				snprint(buf, sizeof buf, "many/file-with-a-longer-name-%d", i);
				REQUIRE(remove(name(buf)) >= 0, "remove %s: %r", buf);
			}
	}
	fd = open(name("many"), OWRITE);
	CHECK(fd < 0, "a directory opened for writing");
	close(fd);
	d = st("many");
	CHECK((d->mode & DMDIR) && (d->qid.type & QTDIR) && d->length == 0, "mode %luo, qid type %x, length %lld", d->mode, d->qid.type, d->length);
	free(d);
}

static void
walk(void)
{
	close(mk("d1", OREAD, DMDIR|0777));
	close(mk("d1/d2", OREAD, DMDIR|0777));
	put("d1/d2/f", "deep");
	put("top", "top");
	holds("d1/d2/f", "deep");
	holds("d1/d2/../d2/./f", "deep");
	holds("d1/d2/../../top", "top");
	REQUIRE(chdir(name("d1/d2")) >= 0, "chdir: %r");
	CHECK(access("f", AEXIST) >= 0 && access("../d2/f", AEXIST) >= 0 && access("../../top", AEXIST) >= 0, "relative names: %r");
	CHECK(access(name("top/x"), AEXIST) < 0, "a walk through a file");
}

static void
names(void)
{
	char lng[101];
	static char *n[] = {"a b", "ünïcödé", "日本語", ".hidden", "trailing.", "quote'", "UPPER", nil};
	int i, m, fd;
	Dir *d;

	memset(lng, 'n', 100);
	lng[100] = 0;
	put(lng, "long");
	holds(lng, "long");
	for(i = 0; n[i] != nil; i++){
		put(n[i], n[i]);
		holds(n[i], n[i]);
	}
	fd = open(dir, OREAD);
	REQUIRE(fd >= 0, "open: %r");
	m = dirreadall(fd, &d);
	close(fd);
	for(i = 0; n[i] != nil; i++){
		int j;

		for(j = 0; j < m; j++)
			if(strcmp(d[j].name, n[i]) == 0)
				break;
		CHECK(j < m, "%q is not in the directory", n[i]);
	}
}

/* several processes, each with files of its own and one shared */
static void
concurrent(void)
{
	enum { P = 4, N = 60, Rec = 700 };
	char f[64], buf[Rec], *b;
	Waitmsg *w;
	int fd, i, j, k;

	close(mk("shared", OWRITE, 0666));
	for(i = 0; i < P; i++)
		if(fork() == 0){
			fd = open(name("shared"), OWRITE);
			REQUIRE(fd >= 0, "open: %r");
			memset(buf, 'a'+i, sizeof buf);
			for(j = 0; j < N; j++){
				REQUIRE(pwrite(fd, buf, Rec, (vlong)(j*P+i)*Rec) == Rec, "write: %r");
				snprint(f, sizeof f, "p%d.%d", i, j);
				put(f, f);
				if(j%2)
					REQUIRE(remove(name(f)) >= 0, "remove %s: %r", f);
			}
			exits(nil);
		}
	while((w = wait()) != nil){
		CHECK(w->msg[0] == 0, "a writer: %s", w->msg);
		free(w);
	}
	b = malloc(P*N*Rec);
	fd = open(name("shared"), OREAD);
	REQUIRE(readn(fd, b, P*N*Rec) == P*N*Rec, "read: %r");
	close(fd);
	k = 0;
	for(i = 0; i < P*N*Rec; i++)
		k += b[i] != 'a' + (i/Rec)%P;
	CHECK(k == 0, "%d bytes of the shared file are wrong", k);
	free(b);
	for(i = 0; i < P; i++)
		for(j = 0; j < N; j++){
			snprint(f, sizeof f, "p%d.%d", i, j);
			if(j%2)
				CHECK(access(name(f), AEXIST) < 0, "%s is still there", f);
			else
				holds(f, f);
		}
}

static Atfcase cases[] = {
	{"create", "create, OEXCL, an existing file", fcreate},
	{"readwrite", "300 KB in many sizes, offsets, wrong modes", readwrite},
	{"hole", "a write past the end", hole},
	{"truncate", "OTRUNC, wstat's length", truncate},
	{"append", "DMAPPEND", append},
	{"excl", "DMEXCL", excl},
	{"rclose", "ORCLOSE, with a dup", rclose},
	{"rename", "rename, of an open file, onto another", frename},
	{"wstat", "mode, mtime, nothing, all or nothing", setstat},
	{"version", "qid.path and qid.vers", version},
	{"remove", "remove, of a full directory", fremove},
	{"bigdir", "500 entries, half of them removed", bigdir},
	{"walk", "directories, dot and dot-dot", walk},
	{"names", "long names, UTF-8, blanks", names},
	{"concurrent", "four writers at once", concurrent, 120},
	{nil},
};

void
main(int argc, char **argv)
{
	int i;

	quotefmtinstall();
	/* before atfmain has them: the cases are run with -v dir=... */
	dir = "/tmp";
	for(i = 1; i < argc; i++)
		if(strncmp(argv[i], "dir=", 4) == 0)
			dir = argv[i]+4;
	atfmain(argc, argv, cases);
}
