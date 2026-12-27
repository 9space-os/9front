/*
 * lib9p, 9p(2), 9pfile(2), 9pfid(2), 9pqueue(2), 9pcmdbuf(2): the messages
 * are written and read here one by one as section 5 has them, since the
 * kernel's mount driver would hide what a server does wrong; the cases
 * mount and listen go through the kernel.
 */
#include <u.h>
#include <libc.h>
#include <fcall.h>
#include <thread.h>
#include <9p.h>
#include <atf.h>

enum
{
	Msize	= 4096+IOHDRSZ,
	Bigmsg	= 128*1024,
};

typedef struct Cl Cl;
struct Cl
{
	int	fd;
	uchar	*buf;
	Fcall	r;	/* the last answer; points into buf */
};

/* what the servers count; their processes share the memory */
static Ref nfids, nreqs, nstart, nend;

static void
endall(char *s)
{
	threadexitsall(s);
}

/* the client */

static void
cinit(Cl *c, int fd)
{
	c->fd = fd;
	c->buf = mallocz(Bigmsg, 1);
	REQUIRE(c->buf != nil, "malloc: %r");
}

static void
csend(Cl *c, Fcall *t, int tag)
{
	static uchar buf[Bigmsg];
	int n;

	t->tag = tag;
	n = convS2M(t, buf, sizeof buf);
	REQUIRE(n > 0, "convS2M of type %d", t->type);
	REQUIRE(write(c->fd, buf, n) == n, "write: %r");
}

static Fcall*
crecv(Cl *c)
{
	int n;

	n = read9pmsg(c->fd, c->buf, Bigmsg);
	REQUIRE(n > 0, "the server hung up: %d %r", n);
	REQUIRE(convM2S(c->buf, n, &c->r) == n, "a bad message of %d bytes, type %d", n, c->buf[4]);
	return &c->r;
}

/* one transaction; nil and the error string set for Rerror */
static Fcall*
rpc(Cl *c, Fcall *t)
{
	Fcall *r;
	int tag;

	tag = t->type == Tversion ? NOTAG : 7;
	csend(c, t, tag);
	r = crecv(c);
	REQUIRE(r->tag == tag, "tag %d, want %d", r->tag, tag);
	if(r->type == Rerror){
		werrstr("%s", r->ename);
		return nil;
	}
	REQUIRE(r->type == t->type+1, "the answer to type %d is %d", t->type, r->type);
	return r;
}

static int
error(char *want)
{
	char e[ERRMAX];

	rerrstr(e, sizeof e);
	return strcmp(e, want) == 0;
}

static Fcall*
version(Cl *c, char *v, int msize)
{
	Fcall t;

	memset(&t, 0, sizeof t);
	t.type = Tversion;
	t.version = v;
	t.msize = msize;
	return rpc(c, &t);
}

static Fcall*
attach(Cl *c, int fid, char *user)
{
	Fcall t;

	memset(&t, 0, sizeof t);
	t.type = Tattach;
	t.fid = fid;
	t.afid = NOFID;
	t.uname = user;
	t.aname = "";
	return rpc(c, &t);
}

static Fcall*
walk(Cl *c, int fid, int newfid, char *path)
{
	static char buf[256];
	Fcall t;

	memset(&t, 0, sizeof t);
	t.type = Twalk;
	t.fid = fid;
	t.newfid = newfid;
	strecpy(buf, buf+sizeof buf, path);
	t.nwname = getfields(buf, t.wname, MAXWELEM, 1, "/");
	if(path[0] == 0)
		t.nwname = 0;
	return rpc(c, &t);
}

static Fcall*
topen(Cl *c, int fid, int mode)
{
	Fcall t;

	memset(&t, 0, sizeof t);
	t.type = Topen;
	t.fid = fid;
	t.mode = mode;
	return rpc(c, &t);
}

static Fcall*
tcreate(Cl *c, int fid, char *name, ulong perm, int mode)
{
	Fcall t;

	memset(&t, 0, sizeof t);
	t.type = Tcreate;
	t.fid = fid;
	t.name = name;
	t.perm = perm;
	t.mode = mode;
	return rpc(c, &t);
}

static Fcall*
tread(Cl *c, int fid, vlong off, int count)
{
	Fcall t;

	memset(&t, 0, sizeof t);
	t.type = Tread;
	t.fid = fid;
	t.offset = off;
	t.count = count;
	return rpc(c, &t);
}

static Fcall*
twrite(Cl *c, int fid, vlong off, char *s, int count)
{
	Fcall t;

	memset(&t, 0, sizeof t);
	t.type = Twrite;
	t.fid = fid;
	t.offset = off;
	t.data = s;
	t.count = count;
	return rpc(c, &t);
}

/* Tclunk, Tremove, Tstat */
static Fcall*
tfid(Cl *c, int type, int fid)
{
	Fcall t;

	memset(&t, 0, sizeof t);
	t.type = type;
	t.fid = fid;
	return rpc(c, &t);
}

static Fcall*
twstat(Cl *c, int fid, Dir *d)
{
	static uchar buf[1024];
	Fcall t;

	memset(&t, 0, sizeof t);
	t.type = Twstat;
	t.fid = fid;
	t.nstat = convD2M(d, buf, sizeof buf);
	t.stat = buf;
	return rpc(c, &t);
}

static int
isdata(Fcall *r, char *want)
{
	if(r == nil)
		return 0;
	if(r->count == strlen(want) && memcmp(r->data, want, r->count) == 0)
		return 1;
	werrstr("read %ud bytes '%.*s', want '%s'", r->count, (int)r->count, r->data, want);
	return 0;
}

/* the server of a file tree: a file's aux is its text, Max bytes */

enum { Max = 256 };

static void
fsread(Req *r)
{
	readstr(r, r->fid->file->aux);
	respond(r, nil);
}

static void
fswrite(Req *r)
{
	char *s;

	s = r->fid->file->aux;
	if(r->ifcall.offset + r->ifcall.count >= Max){
		respond(r, "too long");
		return;
	}
	memmove(s+r->ifcall.offset, r->ifcall.data, r->ifcall.count);
	r->fid->file->length = strlen(s);
	r->ofcall.count = r->ifcall.count;
	respond(r, nil);
}

static void
fscreate(Req *r)
{
	File *f;

	f = createfile(r->fid->file, r->ifcall.name, r->fid->uid, r->ifcall.perm, emalloc9p(Max));
	if(f == nil){
		responderror(r);
		return;
	}
	closefile(r->fid->file);
	r->fid->file = f;
	r->ofcall.qid = f->qid;
	respond(r, nil);
}

static void
fswstat(Req *r)
{
	File *f;

	f = r->fid->file;
	if(r->d.mode != ~0)
		f->mode = r->d.mode;
	if(r->d.name[0] != 0){
		free(f->name);
		f->name = estrdup9p(r->d.name);
	}
	respond(r, nil);
}

static void
fsfile(File *f)
{
	free(f->aux);
}

static void
fidgone(Fid*)
{
	decref(&nfids);
}

static void
reqgone(Req*)
{
	incref(&nreqs);
}

static void
started(Srv*)
{
	incref(&nstart);
}

static void
ended(Srv*)
{
	incref(&nend);
}

static void
fsattach(Req *r)
{
	if(strcmp(r->ifcall.aname, "") != 0){
		respond(r, "no such tree");
		return;
	}
	incref(&nfids);
	respond(r, nil);
}

static Srv fs;

static void
addfile(File *d, char *name, ulong mode, char *s)
{
	File *f;
	char *aux;

	aux = nil;
	if(s != nil){
		aux = emalloc9p(Max);
		strecpy(aux, aux+Max, s);
	}
	f = createfile(d, name, "glenda", mode, aux);
	REQUIRE(f != nil, "createfile %s: %r", name);
	if(s != nil)
		f->length = strlen(s);
	closefile(f);
}

static void
mktree(void)
{
	File *d;

	fs.tree = alloctree("glenda", "glenda", DMDIR|0777, fsfile);
	REQUIRE(fs.tree != nil, "alloctree: %r");
	addfile(fs.tree->root, "hello", 0644, "hello, world");
	addfile(fs.tree->root, "secret", 0600, "for glenda");
	addfile(fs.tree->root, "dir", DMDIR|0755, nil);
	incref(fs.tree->root);
	d = walkfile(fs.tree->root, "dir");
	REQUIRE(d != nil, "walkfile dir");
	addfile(d, "sub", DMDIR|0755, nil);
	addfile(d, "file", 0666, "in dir");
	closefile(d);
	fs.read = fsread;
	fs.write = fswrite;
	fs.create = fscreate;
	fs.wstat = fswstat;
}

static void
serve(Cl *c, Srv *s)
{
	int fd;

	fd = threadpostsrv(s, nil);
	REQUIRE(fd >= 0, "threadpostsrv: %r");
	cinit(c, fd);
}

/* a client with the tree's root as fid 1 */
static void
start(Cl *c)
{
	mktree();
	serve(c, &fs);
	REQUIRE(version(c, "9P2000", Msize) != nil, "version: %r");
	REQUIRE(attach(c, 1, "glenda") != nil, "attach: %r");
}

/* version(5) */
static void
tversion(void)
{
	Cl c;
	Fcall *r;

	mktree();
	serve(&c, &fs);
	r = version(&c, "9P2000", 8192);
	REQUIRE(r != nil, "%r");
	CHECK(strcmp(r->version, "9P2000") == 0, "version %s", r->version);
	CHECK(r->msize == 8192, "msize %ud", r->msize);
	r = version(&c, "9P2000.x", 8192);
	REQUIRE(r != nil, "%r");
	CHECK(strcmp(r->version, "9P2000") == 0, "9P2000.x: %s", r->version);
	r = version(&c, "8P", 8192);
	REQUIRE(r != nil, "%r");
	CHECK(strcmp(r->version, "unknown") == 0, "8P: %s", r->version);
	r = version(&c, "9P2000", 0x7fffffff);
	REQUIRE(r != nil, "%r");
	CHECK(r->msize <= 0x7fffffff && r->msize >= 8192, "msize %ud", r->msize);
	CHECK(version(&c, "9P2000", 20) == nil, "a msize of 20 was taken");
	r = version(&c, "9P2000", Msize);
	REQUIRE(r != nil && r->msize == Msize, "a new version: %r");
	CHECK(attach(&c, 1, "glenda") != nil, "attach: %r");
}

/* attach(5) */
static void
tattach(void)
{
	Cl c;
	Fcall t, *r;

	fs.attach = fsattach;
	start(&c);
	CHECK(attach(&c, 1, "glenda") == nil && error("duplicate fid"), "fid 1 again: %r");
	r = attach(&c, 2, "mallory");
	REQUIRE(r != nil, "%r");
	CHECK((r->qid.type & QTDIR) != 0, "qid.type %#x", r->qid.type);

	memset(&t, 0, sizeof t);
	t.type = Tattach;
	t.fid = 3;
	t.afid = NOFID;
	t.uname = "glenda";
	t.aname = "other";
	CHECK(rpc(&c, &t) == nil && error("no such tree"), "the server's refusal: %r");
	t.aname = "";
	CHECK(rpc(&c, &t) != nil, "fid 3 after its failed attach: %r");
	t.fid = 4;
	t.afid = 99;
	CHECK(rpc(&c, &t) == nil && error("unknown fid"), "afid 99: %r");
	t.type = Tauth;
	t.afid = 5;
	CHECK(rpc(&c, &t) == nil, "a server without auth took Tauth");
	CHECK(tfid(&c, Tclunk, 5) == nil, "the failed Tauth left its fid");
}

/* walk(5) */
static void
twalk(void)
{
	Cl c;
	Fcall *r;
	Qid dir;

	start(&c);
	r = walk(&c, 1, 2, "");
	REQUIRE(r != nil, "clone: %r");
	CHECK(r->nwqid == 0, "clone: %d qids", r->nwqid);
	r = walk(&c, 2, 3, "dir/sub");
	REQUIRE(r != nil, "dir/sub: %r");
	REQUIRE(r->nwqid == 2, "dir/sub: %d qids", r->nwqid);
	dir = r->wqid[0];
	CHECK(dir.type == QTDIR && r->wqid[1].type == QTDIR, "types %#x %#x", dir.type, r->wqid[1].type);
	CHECK(dir.path != r->wqid[1].path, "both have the path %llud", dir.path);
	r = walk(&c, 3, 4, "../file");
	REQUIRE(r != nil && r->nwqid == 2, "../file: %r");
	CHECK(r->wqid[0].path == dir.path, ".. is %llud, want %llud", r->wqid[0].path, dir.path);
	CHECK(r->wqid[1].type == QTFILE, "type %#x", r->wqid[1].type);

	/* some elements: no error, no new fid */
	r = walk(&c, 1, 5, "dir/none/x");
	REQUIRE(r != nil, "dir/none/x: %r");
	CHECK(r->nwqid == 1, "dir/none/x: %d qids", r->nwqid);
	CHECK(tfid(&c, Tclunk, 5) == nil && error("unknown fid"), "a partial walk's fid: %r");
	/* the same with fid == newfid: it stays where it was */
	r = walk(&c, 2, 2, "dir/none");
	REQUIRE(r != nil && r->nwqid == 1, "dir/none: %r");
	CHECK(walk(&c, 2, 6, "hello") != nil, "a partial walk moved the fid: %r");
	CHECK(walk(&c, 1, 5, "none") == nil && error("file not found"), "none: %r");
	CHECK(tfid(&c, Tclunk, 5) == nil, "a failed walk made a fid");

	CHECK(walk(&c, 1, 2, "dir") == nil && error("duplicate fid"), "newfid in use: %r");
	CHECK(walk(&c, 99, 7, "") == nil && error("unknown fid"), "fid 99: %r");
	CHECK(walk(&c, 4, 7, "x") == nil && error("walk in non-directory"), "in a file: %r");
	CHECK(walk(&c, 4, 7, "") != nil, "clone of a file: %r");
	REQUIRE(topen(&c, 4, OREAD) != nil, "open: %r");
	CHECK(walk(&c, 4, 8, "") == nil, "an open fid was cloned");
	r = walk(&c, 1, 1, "dir/file");
	REQUIRE(r != nil && r->nwqid == 2, "fid 1 to dir/file: %r");
	CHECK(topen(&c, 1, OREAD) != nil && isdata(tread(&c, 1, 0, 100), "in dir"), "fid 1: %r");
}

/* open(5): a tree's permissions, the modes */
static void
tperm(void)
{
	Cl c;

	start(&c);
	REQUIRE(attach(&c, 2, "mallory") != nil, "%r");
	REQUIRE(walk(&c, 2, 3, "secret") != nil, "%r");
	CHECK(topen(&c, 3, OREAD) == nil && error("permission denied"), "secret: %r");
	REQUIRE(walk(&c, 2, 4, "hello") != nil, "%r");
	CHECK(topen(&c, 4, OWRITE) == nil && error("permission denied"), "hello to write: %r");
	CHECK(topen(&c, 4, OREAD|OTRUNC) == nil && error("permission denied"), "hello, OTRUNC: %r");
	CHECK(topen(&c, 4, OEXEC) == nil && error("permission denied"), "hello, OEXEC: %r");
	CHECK(topen(&c, 4, OREAD) != nil, "hello to read, after the failures: %r");
	CHECK(topen(&c, 4, OREAD) == nil, "a second open of the fid");
	CHECK(twrite(&c, 4, 0, "x", 1) == nil, "a write to a fid open for reading");
	REQUIRE(walk(&c, 2, 5, "dir/file") != nil, "%r");
	CHECK(topen(&c, 5, OREAD|ORCLOSE) == nil && error("permission denied"), "ORCLOSE in dir: %r");
	CHECK(topen(&c, 5, OWRITE) != nil, "file to write: %r");
	CHECK(tread(&c, 5, 0, 1) == nil, "a read of a fid open for writing");
	REQUIRE(walk(&c, 1, 6, "dir") != nil, "%r");
	CHECK(topen(&c, 6, OWRITE) == nil, "a directory opened to write");
	CHECK(topen(&c, 6, ORDWR) == nil, "a directory opened ORDWR");
	CHECK(topen(&c, 6, OREAD|OTRUNC) == nil, "a directory truncated");
	CHECK(topen(&c, 6, OREAD) != nil, "dir: %r");
	CHECK(topen(&c, 99, OREAD) == nil && error("unknown fid"), "fid 99: %r");
	REQUIRE(walk(&c, 2, 7, "dir") != nil, "%r");
	CHECK(tcreate(&c, 7, "x", 0666, OWRITE) == nil && error("permission denied"), "create in dir: %r");
	CHECK(tfid(&c, Tremove, 5) == nil && error("permission denied"), "remove in dir: %r");
	CHECK(tfid(&c, Tclunk, 5) == nil && error("unknown fid"), "a failed remove clunks: %r");
}

/* read(5): the offsets and counts */
static void
trdwr(void)
{
	Cl c;
	Fcall *r;
	ulong vers;

	start(&c);
	REQUIRE(walk(&c, 1, 2, "hello") != nil, "%r");
	CHECK(tread(&c, 2, 0, 10) == nil, "a read before the open");
	r = topen(&c, 2, ORDWR);
	REQUIRE(r != nil, "%r");
	vers = r->qid.vers;
	CHECK(isdata(tread(&c, 2, 0, 100), "hello, world"), "%r");
	CHECK(isdata(tread(&c, 2, 7, 3), "wor"), "at 7: %r");
	CHECK(isdata(tread(&c, 2, 12, 3), ""), "at the end: %r");
	CHECK(isdata(tread(&c, 2, 1LL<<40, 3), ""), "far behind it: %r");
	CHECK(isdata(tread(&c, 2, 0, 0), ""), "no bytes: %r");
	CHECK(isdata(tread(&c, 2, 0, 1<<20), "hello, world"), "a count over the msize: %r");
	CHECK(tread(&c, 2, -1, 3) == nil, "a negative offset");
	r = twrite(&c, 2, 7, "there", 5);
	CHECK(r != nil && r->count == 5, "write: %r");
	CHECK(isdata(tread(&c, 2, 0, 100), "hello, there"), "%r");
	CHECK(twrite(&c, 2, 300, "x", 1) == nil && error("too long"), "the server's error: %r");
	CHECK(isdata(tread(&c, 2, 0, 5), "hello"), "after it: %r");
	REQUIRE(walk(&c, 1, 3, "hello") != nil, "%r");
	r = topen(&c, 3, OREAD);
	REQUIRE(r != nil, "%r");
	CHECK(r->qid.vers != vers, "a write leaves the version %lud", vers);
}

/* stat(5), intro(5): what a directory gives; entries are whole */
static int
entries(Cl *c, int fid, int count, char *seen, int nseen)
{
	Fcall *r;
	Dir d;
	vlong off;
	char strs[1024];
	int m, n, k;

	n = 0;
	memset(seen, 0, nseen);
	for(off = 0;; off += r->count){
		r = tread(c, fid, off, count);
		REQUIRE(r != nil, "read at %lld: %r", off);
		CHECK(r->count <= count, "%ud bytes of %d", r->count, count);
		if(r->count == 0)
			return n;
		for(m = 0; m < r->count; m += k){
			REQUIRE(r->count-m > BIT16SZ, "a part of an entry at %d of %ud", m, r->count);
			k = GBIT16((uchar*)r->data+m) + BIT16SZ;
			REQUIRE(m+k <= r->count, "an entry of %d at %d of %ud", k, m, r->count);
			REQUIRE(convM2D((uchar*)r->data+m, k, &d, strs) == k, "a bad entry");
			k = atoi(d.name+1);
			REQUIRE(k >= 0 && k < nseen, "the name %s", d.name);
			CHECK(seen[k] == 0, "%s twice", d.name);
			seen[k] = 1;
			CHECK(d.qid.type == QTFILE && d.mode == 0640, "%s: %#x %luo", d.name, d.qid.type, d.mode);
			k = GBIT16((uchar*)r->data+m) + BIT16SZ;
			n++;
		}
	}
}

static void
treaddir(void)
{
	Cl c;
	File *d;
	char name[16], seen[200];
	int i, n;

	mktree();
	incref(fs.tree->root);
	d = walkfile(fs.tree->root, "dir/sub");
	REQUIRE(d != nil, "dir/sub");
	for(i = 0; i < nelem(seen); i++){
		snprint(name, sizeof name, "f%d", i);
		addfile(d, name, 0640, "");
	}
	closefile(d);
	serve(&c, &fs);
	REQUIRE(version(&c, "9P2000", Msize) != nil, "%r");
	REQUIRE(attach(&c, 1, "glenda") != nil, "%r");
	REQUIRE(walk(&c, 1, 2, "dir/sub") != nil, "%r");
	REQUIRE(topen(&c, 2, OREAD) != nil, "%r");
	n = entries(&c, 2, 4096, seen, sizeof seen);
	CHECK(n == nelem(seen), "%d entries", n);
	n = entries(&c, 2, 100, seen, sizeof seen);
	CHECK(n == nelem(seen), "%d entries, 100 bytes each", n);
	CHECK(tread(&c, 2, 3, 100) == nil && error("bad offset"), "offset 3: %r");
	CHECK(twrite(&c, 2, 0, "x", 1) == nil, "a write to a directory");
	/* a file removed while it is read is not seen again */
	REQUIRE(tread(&c, 2, 0, 100) != nil, "%r");
	REQUIRE(walk(&c, 1, 3, "dir/sub/f199") != nil, "%r");
	REQUIRE(tfid(&c, Tremove, 3) != nil, "remove: %r");
	n = entries(&c, 2, 4096, seen, sizeof seen);
	CHECK(n == nelem(seen)-1 && seen[199] == 0, "%d entries after a remove", n);
}

static void
tcreat(void)
{
	Cl c;
	Fcall *r;
	uvlong path;

	start(&c);
	REQUIRE(walk(&c, 1, 2, "") != nil, "%r");
	r = tcreate(&c, 2, "new", 0644, ORDWR);
	REQUIRE(r != nil, "create: %r");
	path = r->qid.path;
	r = twrite(&c, 2, 0, "news", 4);
	CHECK(r != nil && r->count == 4, "the fid is the open file: %r");
	r = walk(&c, 1, 3, "new");
	REQUIRE(r != nil && r->nwqid == 1, "%r");
	CHECK(r->wqid[0].path == path, "path %llud, created %llud", r->wqid[0].path, path);
	REQUIRE(topen(&c, 3, OREAD) != nil, "%r");
	CHECK(isdata(tread(&c, 3, 0, 10), "news"), "%r");
	REQUIRE(walk(&c, 1, 4, "") != nil, "%r");
	CHECK(tcreate(&c, 4, "new", 0644, OWRITE) == nil, "created twice");
	CHECK(tcreate(&c, 4, "d", DMDIR|0755, OREAD) != nil, "a directory: %r");
	REQUIRE(walk(&c, 1, 5, "d") != nil, "%r");
	CHECK(tcreate(&c, 5, "f", 0644, OWRITE) != nil, "in it: %r");
	REQUIRE(walk(&c, 1, 6, "d") != nil, "%r");
	CHECK(tfid(&c, Tremove, 6) == nil, "a directory with a file was removed");
	CHECK(walk(&c, 1, 6, "d/f") != nil, "d/f is gone: %r");
	CHECK(tfid(&c, Tremove, 6) != nil, "remove d/f: %r");
	REQUIRE(walk(&c, 1, 6, "d") != nil, "%r");
	CHECK(tfid(&c, Tremove, 6) != nil, "the empty directory: %r");
	CHECK(walk(&c, 1, 6, "d") == nil, "d is still there");
	/* a removed file stays for who has it open */
	REQUIRE(walk(&c, 1, 6, "new") != nil, "%r");
	CHECK(tfid(&c, Tremove, 6) != nil, "remove new: %r");
	CHECK(isdata(tread(&c, 3, 0, 10), "news"), "the removed file: %r");
	CHECK(tfid(&c, Tremove, 1) == nil, "the root was removed");
	REQUIRE(attach(&c, 1, "glenda") != nil, "after it: %r");
	REQUIRE(walk(&c, 1, 7, "hello") != nil, "%r");
	CHECK(tcreate(&c, 7, "x", 0644, OWRITE) == nil && error("create in non-directory"), "in a file: %r");
}

static void
tstat(void)
{
	Cl c;
	Fcall *r;
	Dir d;
	char strs[1024];

	start(&c);
	REQUIRE(walk(&c, 1, 2, "hello") != nil, "%r");
	r = tfid(&c, Tstat, 2);
	REQUIRE(r != nil, "%r");
	REQUIRE(convM2D(r->stat, r->nstat, &d, strs) == r->nstat, "a bad stat of %d", r->nstat);
	CHECK(strcmp(d.name, "hello") == 0, "name %s", d.name);
	CHECK(strcmp(d.uid, "glenda") == 0 && strcmp(d.gid, "glenda") == 0, "uid %s gid %s", d.uid, d.gid);
	CHECK(d.mode == 0644, "mode %luo", d.mode);
	CHECK(d.length == 12, "length %lld", d.length);
	CHECK(d.qid.type == QTFILE, "type %#x", d.qid.type);
	CHECK(time(0)-d.mtime < 600, "mtime %lud", d.mtime);

	nulldir(&d);
	d.name = "hi";
	d.mode = 0600;
	CHECK(twstat(&c, 2, &d) != nil, "wstat: %r");
	CHECK(walk(&c, 1, 3, "hi") != nil, "the new name: %r");
	CHECK(walk(&c, 1, 4, "hello") == nil, "the old name");
	r = tfid(&c, Tstat, 2);
	REQUIRE(r != nil && convM2D(r->stat, r->nstat, &d, strs) == r->nstat, "%r");
	CHECK(d.mode == 0600 && strcmp(d.name, "hi") == 0, "%s %luo", d.name, d.mode);

	/* what no wstat may change */
	nulldir(&d);
	d.mode = DMDIR|0755;
	CHECK(twstat(&c, 2, &d) == nil, "a file became a directory");
	nulldir(&d);
	d.qid.path = 12345;
	CHECK(twstat(&c, 2, &d) == nil, "qid.path was changed");
	nulldir(&d);
	d.qid.vers = 12345;
	CHECK(twstat(&c, 2, &d) == nil, "qid.vers was changed");
	nulldir(&d);
	CHECK(twstat(&c, 2, &d) != nil, "a wstat of nothing: %r");
	fs.wstat = nil;
	CHECK(twstat(&c, 2, &d) == nil && error("wstat prohibited"), "without Srv.wstat: %r");
	CHECK(tfid(&c, Tstat, 99) == nil && error("unknown fid"), "fid 99: %r");
}

/* what is not 9P, and tags */
static void
tbotch(void)
{
	Cl c;
	Fcall t;
	uchar buf[64];
	Fcall *r;
	int n;

	start(&c);
	memset(&t, 0, sizeof t);
	t.type = Tclunk;
	t.fid = 77;
	t.tag = 3;
	n = convS2M(&t, buf, sizeof buf);
	REQUIRE(n > 0 && write(c.fd, buf, n) == n, "write: %r");
	r = crecv(&c);
	CHECK(r->type == Rerror && r->tag == 3 && strcmp(r->ename, "unknown fid") == 0, "clunk 77: type %d tag %d", r->type, r->tag);

	/* the last fids and tags there are */
	CHECK(walk(&c, 1, 0x7fffffff, "") != nil, "fid 0x7fffffff: %r");
	CHECK(walk(&c, 1, 0xfffffffe, "") != nil, "fid 0xfffffffe: %r");
	CHECK(tfid(&c, Tclunk, 0xfffffffe) != nil, "clunk of it: %r");
	t.fid = 0x7fffffff;
	csend(&c, &t, 0xfffe);
	r = crecv(&c);
	CHECK(r->type == Rclunk && r->tag == 0xfffe, "tag 0xfffe: type %d tag %ud", r->type, r->tag);

	/* a message the server cannot take apart ends the connection */
	PBIT32(buf, 11);
	buf[4] = Topen;		/* without its mode */
	PBIT16(buf+5, 1);
	PBIT32(buf+7, 1);
	REQUIRE(write(c.fd, buf, 11) == 11, "write: %r");
	CHECK(read(c.fd, buf, sizeof buf) <= 0, "an answer to half a Topen");
}

/* destroyfid, destroyreq, start, end */
static int
becomes(Ref *r, int n)
{
	int i;

	for(i = 0; i < 100 && r->ref != n; i++)
		sleep(50);
	werrstr("%ld, want %d", r->ref, n);
	return r->ref == n;
}

static char*
countclone(Fid*, Fid*)
{
	incref(&nfids);
	return nil;
}

static char*
stay(Fid *f, char *name, Qid *q)
{
	if(strcmp(name, "x") != 0)
		return "no such file";
	*q = f->qid;
	return nil;
}

static void
dirattach(Req *r)
{
	incref(&nfids);
	r->fid->qid = (Qid){1, 0, QTDIR};
	r->ofcall.qid = r->fid->qid;
	respond(r, nil);
}

static void
tdestroy(void)
{
	Cl c;
	Srv s;
	Fcall *r;
	int i;

	memset(&s, 0, sizeof s);
	s.attach = dirattach;
	s.walk1 = stay;
	s.clone = countclone;
	s.destroyfid = fidgone;
	s.destroyreq = reqgone;
	s.start = started;
	s.end = ended;
	serve(&c, &s);
	REQUIRE(version(&c, "9P2000", Msize) != nil, "%r");
	CHECK(nstart.ref == 1, "start: %ld times", nstart.ref);
	REQUIRE(attach(&c, 1, "glenda") != nil, "%r");
	for(i = 2; i < 50; i++)
		CHECK(walk(&c, 1, i, i&1 ? "x/x" : "") != nil, "walk %d: %r", i);
	CHECK(becomes(&nfids, 49), "fids: %r");
	r = walk(&c, 1, 60, "x/none");
	CHECK(r != nil && r->nwqid == 1, "x/none: %r");
	CHECK(walk(&c, 1, 60, "none") == nil && error("no such file"), "walk1's error: %r");
	CHECK(becomes(&nfids, 49), "fids after failed walks: %r");
	for(i = 2; i < 20; i++)
		CHECK(tfid(&c, Tclunk, i) != nil, "clunk %d: %r", i);
	CHECK(becomes(&nfids, 31), "fids after 18 clunks: %r");
	CHECK(tfid(&c, Tremove, 20) == nil && error("remove prohibited"), "without Srv.remove: %r");
	CHECK(becomes(&nfids, 30), "a remove that fails: %r");
	CHECK(tfid(&c, Tstat, 21) == nil && error("stat prohibited"), "without Srv.stat: %r");
	CHECK(tcreate(&c, 21, "f", 0644, OREAD) == nil && error("create prohibited"), "without Srv.create: %r");
	CHECK(becomes(&nreqs, 1+1+48+2+18+3), "requests: %r");
	CHECK(nend.ref == 0, "end before the end");
	close(c.fd);
	CHECK(becomes(&nend, 1), "end: %r");
	CHECK(becomes(&nfids, 0), "fids after the connection's end: %r");
}

/* flush(5): the answer to the old request comes before Rflush, if at all */

static Req *held;	/* the read not yet answered */
static int nflush, answers;

static void
holdopen(Req *r)
{
	respond(r, nil);
}

static void
holdread(Req *r)
{
	if(r->ifcall.offset == 0){
		held = r;
		return;
	}
	readstr(r, "xthe rest");
	respond(r, nil);
}

static void
holdflush(Req *r)
{
	nflush++;
	if(r->oldreq == held && answers){
		held = nil;
		respond(r->oldreq, "interrupted");
	}
	respond(r, nil);
}

static void
releaseheld(Req *r)
{
	Req *h;

	h = held;
	held = nil;
	if(h != nil){
		h->ofcall.count = 4;
		memmove(h->ofcall.data, "held", 4);
		respond(h, nil);
	}
	r->ofcall.count = r->ifcall.count;
	respond(r, nil);
}

static void
holdsrv(Srv *s)
{
	memset(s, 0, sizeof *s);
	s->attach = dirattach;
	s->open = holdopen;
	s->read = holdread;
	s->write = releaseheld;
	s->flush = holdflush;
}

static void
fileattach(Req *r)
{
	r->fid->qid = (Qid){1, 0, QTFILE};
	r->ofcall.qid = r->fid->qid;
	respond(r, nil);
}

static void
tflush(void)
{
	Cl c;
	Srv s;
	Fcall t, f, *r;

	holdsrv(&s);
	s.attach = fileattach;
	serve(&c, &s);
	REQUIRE(version(&c, "9P2000", Msize) != nil, "%r");
	REQUIRE(attach(&c, 1, "glenda") != nil, "%r");
	REQUIRE(topen(&c, 1, ORDWR) != nil, "%r");
	memset(&t, 0, sizeof t);
	t.type = Tread;
	t.fid = 1;
	t.count = 100;
	memset(&f, 0, sizeof f);
	f.type = Tflush;

	/* the server answers the flushed request */
	answers = 1;
	csend(&c, &t, 20);
	CHECK(isdata(tread(&c, 1, 1, 100), "the rest"), "a read beside the held one: %r");
	f.oldtag = 20;
	csend(&c, &f, 21);
	r = crecv(&c);
	CHECK(r->tag == 20 && r->type == Rerror && strcmp(r->ename, "interrupted") == 0, "first tag %d type %d", r->tag, r->type);
	r = crecv(&c);
	CHECK(r->tag == 21 && r->type == Rflush, "then tag %d type %d", r->tag, r->type);
	CHECK(nflush == 1, "Srv.flush: %d times", nflush);

	/* a tag nobody has: at once, the server is not asked */
	f.oldtag = 20;
	csend(&c, &f, 22);
	r = crecv(&c);
	CHECK(r->tag == 22 && r->type == Rflush, "tag %d type %d", r->tag, r->type);
	CHECK(nflush == 1, "Srv.flush: %d times", nflush);

	/* it answers later: two Rflush wait for it, in their order */
	answers = 0;
	csend(&c, &t, 30);
	f.oldtag = 30;
	csend(&c, &f, 31);
	csend(&c, &f, 32);
	memset(&f, 0, sizeof f);
	f.type = Twrite;
	f.fid = 1;
	f.data = "x";
	f.count = 1;
	csend(&c, &f, 33);
	r = crecv(&c);
	CHECK(r->tag == 30 && r->type == Rread, "first tag %d type %d", r->tag, r->type);
	CHECK(isdata(r, "held"), "%r");
	r = crecv(&c);
	CHECK(r->tag == 31 && r->type == Rflush, "then tag %d type %d", r->tag, r->type);
	r = crecv(&c);
	CHECK(r->tag == 32 && r->type == Rflush, "then tag %d type %d", r->tag, r->type);
	r = crecv(&c);
	CHECK(r->tag == 33 && r->type == Rwrite, "then tag %d type %d", r->tag, r->type);

	/* a tag in use */
	csend(&c, &t, 40);
	csend(&c, &t, 40);
	r = crecv(&c);
	CHECK(r->tag == 40 && r->type == Rerror && strcmp(r->ename, "duplicate tag") == 0, "tag %d type %d", r->tag, r->type);
	csend(&c, &f, 41);
	r = crecv(&c);
	CHECK(r->tag == 40 && isdata(r, "held"), "the first 40: tag %d type %d", r->tag, r->type);
	r = crecv(&c);
	CHECK(r->tag == 41 && r->type == Rwrite, "tag %d type %d", r->tag, r->type);
}

/* srvrelease, srvacquire: others are served while one waits */

static QLock gate;

static void
slowread(Req *r)
{
	Srv *s;

	if(r->ifcall.offset == 0){
		s = r->srv;
		srvrelease(s);
		qlock(&gate);
		qunlock(&gate);
		srvacquire(s);
	}
	readstr(r, "0123456789");
	respond(r, nil);
}

static void
trelease(void)
{
	Cl c;
	Srv s;
	Fcall t, *r;
	int i, seen;

	holdsrv(&s);
	s.attach = fileattach;
	s.flush = nil;
	s.read = slowread;
	serve(&c, &s);
	REQUIRE(version(&c, "9P2000", Msize) != nil, "%r");
	REQUIRE(attach(&c, 1, "glenda") != nil, "%r");
	REQUIRE(topen(&c, 1, OREAD) != nil, "%r");
	memset(&t, 0, sizeof t);
	t.type = Tread;
	t.fid = 1;
	t.count = 100;
	qlock(&gate);
	for(i = 0; i < 20; i++)
		csend(&c, &t, 100+i);
	for(i = 0; i < 50; i++)
		CHECK(isdata(tread(&c, 1, 5, 100), "56789"), "%r");
	qunlock(&gate);
	seen = 0;
	for(i = 0; i < 20; i++){
		r = crecv(&c);
		CHECK(isdata(r, "0123456789"), "%r");
		if(r->tag >= 100 && r->tag < 120)
			seen |= 1<<(r->tag-100);
	}
	CHECK(seen == (1<<20)-1, "the answers' tags: %#x", seen);
	CHECK(isdata(tread(&c, 1, 9, 100), "9"), "after them: %r");
}

/* dirread9p */

static int
gen(int n, Dir *d, void *aux)
{
	if(n >= *(int*)aux)
		return -1;
	d->name = smprint("f%d", n);
	d->uid = estrdup9p("glenda");
	d->gid = estrdup9p("glenda");
	d->muid = estrdup9p("");
	d->mode = 0640;
	d->qid.path = n+2;
	return 0;
}

static int ngen = 150;

static void
genread(Req *r)
{
	dirread9p(r, gen, &ngen);
	respond(r, nil);
}

static void
tdirread(void)
{
	Cl c;
	Srv s;
	char seen[150];
	int n;

	memset(&s, 0, sizeof s);
	s.attach = dirattach;
	s.read = genread;
	serve(&c, &s);
	REQUIRE(version(&c, "9P2000", Msize) != nil, "%r");
	REQUIRE(attach(&c, 1, "glenda") != nil, "%r");
	REQUIRE(topen(&c, 1, OREAD) != nil, "%r");
	n = entries(&c, 1, 4096, seen, sizeof seen);
	CHECK(n == ngen, "%d entries", n);
	n = entries(&c, 1, 128, seen, sizeof seen);
	CHECK(n == ngen, "%d entries, 128 bytes each", n);
	ngen = 0;
	n = entries(&c, 1, 4096, seen, sizeof seen);
	CHECK(n == 0, "%d entries of none", n);
}

/* through the kernel: a name in /srv, a mount, many processes at once */

static void
worker(void *v)
{
	char name[32], buf[32], want[32];
	Channel *c;
	int i, n, fd, bad;

	c = v;
	bad = 0;
	for(i = 0; i < 30; i++){
		snprint(name, sizeof name, "mnt/w%d", getpid());
		snprint(want, sizeof want, "%d of %d", i, getpid());
		fd = create(name, ORDWR, 0666);
		if(fd < 0){
			bad++;
			continue;
		}
		n = strlen(want);
		if(write(fd, want, n) != n || pread(fd, buf, sizeof buf, 0) != n || memcmp(buf, want, n) != 0)
			bad++;
		close(fd);
		if(remove(name) < 0)
			bad++;
	}
	sendul(c, bad);
}

static void
tmount(void)
{
	Channel *c;
	Dir *d;
	char name[32], buf[64];
	int fd, i, n;

	mktree();
	fs.end = ended;
	fd = create("mnt", OREAD, DMDIR|0777);
	REQUIRE(fd >= 0, "mkdir: %r");
	close(fd);
	snprint(name, sizeof name, "t_9p.%d", getpid());
	threadpostmountsrv(&fs, name, "mnt", MREPL|MCREATE);
	fd = open("mnt/hello", OREAD);
	REQUIRE(fd >= 0, "mnt/hello: %r");
	n = read(fd, buf, sizeof buf);
	CHECK(n == 12 && memcmp(buf, "hello, world", 12) == 0, "read %d", n);
	CHECK(read(fd, buf, sizeof buf) == 0, "no end of file");
	close(fd);
	d = dirstat("mnt/dir/file");
	REQUIRE(d != nil, "dirstat: %r");
	CHECK(strcmp(d->name, "file") == 0 && d->mode == 0666, "%s %luo", d->name, d->mode);
	free(d);
	CHECK(access("mnt/none", 0) < 0, "mnt/none is there");

	c = chancreate(sizeof(ulong), 0);
	for(i = 0; i < 8; i++)
		proccreate(worker, c, 16*1024);
	for(i = 0; i < 8; i++){
		n = recvul(c);
		CHECK(n == 0, "a process of 8: %d errors, %r", n);
	}
	fd = open("mnt", OREAD);
	REQUIRE(fd >= 0, "mnt: %r");
	n = dirreadall(fd, &d);
	CHECK(n == 3, "%d files, want 3: %r", n);
	free(d);
	close(fd);
	CHECK(unmount(nil, "mnt") >= 0, "unmount: %r");

	/* the name in /srv keeps the server, and gives the same files */
	snprint(buf, sizeof buf, "/srv/%s", name);
	fd = open(buf, ORDWR);
	REQUIRE(fd >= 0, "%s: %r", buf);
	CHECK(nend.ref == 0, "the server ended with its name in /srv");
	CHECK(mount(fd, -1, "mnt", MREPL, "") >= 0, "mount: %r");
	CHECK(access("mnt/hello", 0) >= 0, "mnt/hello: %r");
	CHECK(unmount(nil, "mnt") >= 0, "unmount: %r");
	CHECK(remove(buf) >= 0, "remove %s: %r", buf);
	CHECK(becomes(&nend, 1), "the server's end: %r");
}

/* listensrv: a connection each */
static void
tlisten(void)
{
	Cl c[5];
	char addr[64];
	int fd, i;

	mktree();
	/* the port is not known before: some are tried */
	snprint(addr, sizeof addr, "tcp!127.0.0.1!%d", 20000 + getpid()%20000);
	threadlistensrv(&fs, addr);
	for(i = 0; i < nelem(c); i++){
		fd = -1;
		while((fd = dial(addr, nil, nil, nil)) < 0 && i == 0)
			sleep(100);	/* until it listens; atfrun's timeout */
		REQUIRE(fd >= 0, "dial %s: %r", addr);
		cinit(&c[i], fd);
	}
	for(i = 0; i < nelem(c); i++){
		REQUIRE(version(&c[i], "9P2000", Msize) != nil, "%d: %r", i);
		REQUIRE(attach(&c[i], 1, "glenda") != nil, "%d: the same fid on each: %r", i);
	}
	for(i = nelem(c)-1; i >= 0; i--){
		REQUIRE(walk(&c[i], 1, 2, "dir/file") != nil, "%d: %r", i);
		REQUIRE(topen(&c[i], 2, OREAD) != nil, "%d: %r", i);
		CHECK(isdata(tread(&c[i], 2, 0, 100), "in dir"), "%d: %r", i);
		close(c[i].fd);
	}
}

/* 9pfid(2) */
static void
pfid(Fid*)
{
	incref(&nend);
}

static void
preq(Req*)
{
	incref(&nend);
}

static void
tpool(void)
{
	Fidpool *p;
	Reqpool *q;
	Fid *f, *g;
	Req *r;
	int i;

	p = allocfidpool(pfid);
	f = allocfid(p, 1);
	REQUIRE(f != nil, "allocfid");
	CHECK(f->fid == 1 && f->omode == -1, "fid %lud omode %d", f->fid, f->omode);
	CHECK(allocfid(p, 1) == nil, "fid 1 twice");
	nend.ref = 0;		/* the second one is destroyed */
	g = lookupfid(p, 1);
	CHECK(g == f, "lookupfid");
	closefid(g);
	CHECK(lookupfid(p, 2) == nil, "fid 2");
	closefid(f);
	CHECK(nend.ref == 0, "destroyed, but in the pool");
	g = removefid(p, 1);
	CHECK(g == f, "removefid");
	CHECK(lookupfid(p, 1) == nil, "it is still there");
	CHECK(removefid(p, 1) == nil, "removed twice");
	CHECK(nend.ref == 0, "destroyed before the last closefid");
	closefid(g);
	CHECK(nend.ref == 1, "destroyed %ld times", nend.ref);
	for(i = 0; i < 1000; i++){
		f = allocfid(p, i*65537);
		REQUIRE(f != nil, "fid %d", i*65537);
		closefid(f);
	}
	for(i = 0; i < 1000; i++){
		f = lookupfid(p, i*65537);
		CHECK(f != nil && f->fid == (ulong)(i*65537), "fid %d", i*65537);
		if(f != nil)
			closefid(f);
	}
	freefidpool(p);
	CHECK(nend.ref == 1001, "freefidpool: %ld destroyed", nend.ref);

	nend.ref = 0;
	q = allocreqpool(preq);
	r = allocreq(q, 5);
	REQUIRE(r != nil && r->tag == 5, "allocreq");
	CHECK(allocreq(q, 5) == nil, "tag 5 twice");
	nend.ref = 0;
	CHECK(lookupreq(q, 6) == nil, "tag 6");
	closereq(r);
	r = removereq(q, 5);
	REQUIRE(r != nil, "removereq");
	CHECK(nend.ref == 0, "destroyed before the last closereq");
	freereqpool(q);
}

/* 9pfile(2) */
static void
gone(File*)
{
	incref(&nend);
}

static void
tfile(void)
{
	Tree *t;
	File *d, *f, *g;

	t = alloctree("u", "g", DMDIR|0755, gone);
	REQUIRE(t != nil, "alloctree: %r");
	CHECK(strcmp(t->root->uid, "u") == 0 && strcmp(t->root->gid, "g") == 0, "the root is %s's, %s", t->root->uid, t->root->gid);
	CHECK(t->root->mode == (DMDIR|0755), "mode %luo", t->root->mode);
	d = createfile(t->root, "d", "v", DMDIR|0750, nil);
	REQUIRE(d != nil, "%r");
	CHECK(strcmp(d->uid, "v") == 0 && strcmp(d->gid, "g") == 0, "d is %s's, %s", d->uid, d->gid);
	f = createfile(d, "f", nil, 0640, "aux");
	REQUIRE(f != nil, "%r");
	CHECK(f->aux != nil && strcmp(f->aux, "aux") == 0, "aux");
	CHECK(createfile(d, "f", nil, 0640, nil) == nil, "f twice");
	CHECK(createfile(f, "x", nil, 0640, nil) == nil, "in a file");

	incref(t->root);
	g = walkfile(t->root, "d/f");
	CHECK(g == f, "walkfile d/f");
	if(g != nil)
		closefile(g);
	incref(t->root);
	CHECK(walkfile(t->root, "d/none") == nil, "d/none");
	incref(f);
	g = walkfile(f, "..");
	CHECK(g == d, "f/..");
	if(g != nil)
		closefile(g);
	incref(t->root);
	g = walkfile(t->root, "..");
	CHECK(g == t->root, "the root's ..");
	if(g != nil)
		closefile(g);

	CHECK(hasperm(d, "v", AREAD|AWRITE|AEXEC), "v in d");
	CHECK(hasperm(d, "g", AREAD|AEXEC), "g in d");
	CHECK(!hasperm(d, "g", AWRITE), "g writes d");
	CHECK(!hasperm(d, "w", AREAD), "w reads d");
	CHECK(hasperm(t->root, "w", AREAD|AEXEC), "w reads the root");

	incref(d);
	CHECK(removefile(d) < 0, "removed with a file in it");
	CHECK(nend.ref == 0, "destroyed: %ld", nend.ref);
	CHECK(removefile(f) == 0, "removefile: %r");
	CHECK(nend.ref == 1, "destroyed: %ld", nend.ref);
	CHECK(removefile(d) == 0, "the empty directory: %r");
	CHECK(nend.ref == 2, "destroyed: %ld", nend.ref);
	incref(t->root);
	CHECK(removefile(t->root) < 0, "the root was removed");
	incref(t->root);
	CHECK(walkfile(t->root, "d") == nil, "d is still there");
}

/* 9pcmdbuf(2) */
static void
tcmd(void)
{
	static Cmdtab tab[] = {
		{1, "one", 1},
		{2, "two", 2},
		{3, "any", 0},
	};
	static Cmdtab star[] = {
		{1, "one", 1},
		{9, "*", 0},
	};
	Cmdbuf *cb;
	Cmdtab *ct;

	cb = parsecmd("two 'a b'\nrubbish", 10);
	REQUIRE(cb != nil && cb->nf == 2, "nf %d", cb->nf);
	CHECK(strcmp(cb->f[0], "two") == 0 && strcmp(cb->f[1], "a b") == 0, "%q %q", cb->f[0], cb->f[1]);
	ct = lookupcmd(cb, tab, nelem(tab));
	CHECK(ct != nil && ct->index == 2, "two: %r");
	ct = lookupcmd(cb, star, nelem(star));
	CHECK(ct != nil && ct->index == 9, "*: %r");
	free(cb);
	cb = parsecmd("two", 3);
	CHECK(lookupcmd(cb, tab, nelem(tab)) == nil, "two without its argument");
	free(cb);
	cb = parsecmd("any 1 2 3 4", 11);
	ct = lookupcmd(cb, tab, nelem(tab));
	CHECK(cb->nf == 5 && ct != nil && ct->index == 3, "any: nf %d, %r", cb->nf);
	free(cb);
	cb = parsecmd("none", 4);
	CHECK(lookupcmd(cb, tab, nelem(tab)) == nil, "none");
	free(cb);
	cb = parsecmd("\n", 1);
	CHECK(cb->nf == 0 && lookupcmd(cb, tab, nelem(tab)) == nil, "nothing: nf %d", cb->nf);
	free(cb);
}

/* 9pqueue(2) */

static Reqqueue *rq;
static int inqueue;

static void
qdo(Req *r)
{
	inqueue = 1;
	if(r->ifcall.offset == 0){
		/* until a flush interrupts it */
		if(sleep(60*1000) < 0){
			respond(r, "interrupted");
			return;
		}
	}
	readstr(r, "0123456789");
	respond(r, nil);
}

static void
qread(Req *r)
{
	reqqueuepush(rq, r, qdo);
}

static void
qflush(Req *r)
{
	reqqueueflush(rq, r->oldreq);
	respond(r, nil);
}

static void
tqueue(void)
{
	Cl c;
	Srv s;
	Fcall t, f, *r;
	int i;

	rq = reqqueuecreate();
	REQUIRE(rq != nil, "reqqueuecreate: %r");
	holdsrv(&s);
	s.attach = fileattach;
	s.read = qread;
	s.flush = qflush;
	serve(&c, &s);
	REQUIRE(version(&c, "9P2000", Msize) != nil, "%r");
	REQUIRE(attach(&c, 1, "glenda") != nil, "%r");
	REQUIRE(topen(&c, 1, OREAD) != nil, "%r");
	memset(&t, 0, sizeof t);
	t.type = Tread;
	t.fid = 1;
	t.count = 1;
	for(i = 1; i < 10; i++){
		t.offset = i;
		csend(&c, &t, 100+i);
	}
	for(i = 1; i < 10; i++){
		r = crecv(&c);
		CHECK(r->tag == 100+i && r->type == Rread && r->count == 1 && r->data[0] == '0'+i, "%d: tag %d type %d", i, r->tag, r->type);
	}

	/* 200 sleeps, 201 waits behind it */
	print("ordered\n");
	inqueue = 0;
	t.offset = 0;
	csend(&c, &t, 200);
	while(!inqueue)
		sleep(10);
	t.offset = 1;
	csend(&c, &t, 201);
	memset(&f, 0, sizeof f);
	f.type = Tflush;
	f.oldtag = 201;
	csend(&c, &f, 202);
	r = crecv(&c);
	CHECK(r->tag == 201 && r->type == Rerror, "tag %d type %d", r->tag, r->type);
	r = crecv(&c);
	CHECK(r->tag == 202 && r->type == Rflush, "tag %d type %d", r->tag, r->type);
	print("flushed\n");
	f.oldtag = 200;
	csend(&c, &f, 203);
	r = crecv(&c);
	CHECK(r->tag == 200 && r->type == Rerror, "the one at work: tag %d type %d", r->tag, r->type);
	r = crecv(&c);
	CHECK(r->tag == 203 && r->type == Rflush, "tag %d type %d", r->tag, r->type);
	CHECK(isdata(tread(&c, 1, 9, 10), "9"), "the queue after it: %r");
	print("interrupted\n");
	reqqueuefree(rq);
	sleep(200);
}

static Atfcase cases[] = {
	{"version", "Tversion: versions and sizes", tversion},
	{"attach", "Tattach, Tauth without auth", tattach},
	{"walk", "Twalk: clone, part of a path, errors", twalk},
	{"perm", "a tree's permissions and open modes", tperm},
	{"rdwr", "Tread and Twrite: offsets, counts, the version", trdwr},
	{"readdir", "a tree's directory in pieces", treaddir},
	{"create", "Tcreate, Tremove", tcreat},
	{"stat", "Tstat, Twstat", tstat},
	{"botch", "bad messages, the largest fids and tags", tbotch},
	{"destroy", "destroyfid, destroyreq, start and end", tdestroy},
	{"flush", "Tflush: the order of the answers", tflush},
	{"release", "srvrelease and srvacquire", trelease, 60},
	{"dirread", "dirread9p", tdirread},
	{"mount", "threadpostmountsrv, 8 processes", tmount, 60},
	{"listen", "threadlistensrv", tlisten, 60, "net=loopback"},
	{"pool", "Fidpool, Reqpool", tpool},
	{"file", "Tree and File", tfile},
	{"cmdbuf", "parsecmd, lookupcmd", tcmd},
	{"queue", "Reqqueue", tqueue, 60},
	{nil},
};

void
threadmain(int argc, char **argv)
{
	quotefmtinstall();
	atfexits = endall;
	atfmain(argc, argv, cases);
}
