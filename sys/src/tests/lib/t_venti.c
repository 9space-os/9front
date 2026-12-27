/* libventi (venti(2)): packets, messages, a client and a server that keeps its blocks in memory */
#include <u.h>
#include <libc.h>
#include <thread.h>
#include <venti.h>
#include <libsec.h>
#include <atf.h>

static void
endall(char *s)
{
	threadexitsall(s);
}

static uchar*
bytes(int n)
{
	uchar *p;
	int i;

	p = malloc(n+1);
	REQUIRE(p != nil, "no memory");
	for(i = 0; i < n; i++)
		p[i] = i*i + i/251;
	return p;
}

static void
packets(void)
{
	Packet *p, *q, *r;
	uchar *d, *b, sha[20], want[20];
	int i, n, off, bad;

	d = bytes(100000);
	b = malloc(100000);
	p = packetalloc();
	for(i = 0; i < 100000; i += n){
		n = 1 + i%4096;
		if(n > 100000-i)
			n = 100000-i;
		packetappend(p, d+i, n);
	}
	CHECK(packetsize(p) == 100000, "size %ud", packetsize(p));
	CHECK(packetcopy(p, b, 0, 100000) >= 0 && memcmp(b, d, 100000) == 0, "packetcopy: %r");
	packetsha1(p, sha);
	sha1(d, 100000, want, nil);
	CHECK(memcmp(sha, want, 20) == 0, "packetsha1");
	srand(2);
	bad = 0;
	for(i = 0; i < 300; i++){
		off = nrand(99000);
		n = 1 + nrand(1000);
		q = packetdup(p, off, n);
		if(q == nil || packetsize(q) != n || packetcopy(q, b, 0, n) < 0 || memcmp(b, d+off, n) != 0)
			bad++;
		packetfree(q);
		if(packetpeek(p, b, off, n) == nil || memcmp(packetpeek(p, b, off, n), d+off, n) != 0)
			bad++;
	}
	CHECK(bad == 0, "%d of 600 parts", bad);
	q = packetsplit(p, 30000);
	CHECK(q != nil && packetsize(q) == 30000 && packetsize(p) == 70000, "packetsplit");
	packetconcat(q, p);
	CHECK(packetsize(q) == 100000 && packetsize(p) == 0, "packetconcat");
	CHECK(packettrim(q, 100, 50) >= 0 && packetsize(q) == 50, "packettrim");
	packetprefix(q, (uchar*)"head", 4);
	CHECK(packetconsume(q, b, 14) >= 0 && memcmp(b, "head", 4) == 0 && memcmp(b+4, d+100, 10) == 0, "packetprefix, packetconsume");
	CHECK(packetsize(q) == 40, "size %ud", packetsize(q));
	CHECK(packetconsume(q, b, 41) < 0, "consumed more than there is");
	r = packetdup(q, 0, 40);
	CHECK(packetcmp(q, r) == 0, "a copy is another");
	packetappend(r, (uchar*)"x", 1);
	CHECK(packetcmp(q, r) < 0 && packetcmp(r, q) > 0, "packetcmp");
	packetfree(r);
	packetfree(q);
	packetfree(p);
}

static void
formats(void)
{
	uchar b[1000], sc[VtScoreSize];
	VtEntry e, f;
	VtRoot r, s;
	char *pre, str[100];
	int i;

	for(i = 0; i < VtScoreSize; i++)
		sc[i] = i*13;
	fmtinstall('V', vtscorefmt);
	snprint(str, sizeof str, "vac:%V", sc);
	memset(b, 0, sizeof b);
	CHECK(vtparsescore(str, &pre, b) == 0 && pre != nil && strcmp(pre, "vac") == 0 && memcmp(b, sc, VtScoreSize) == 0, "vtparsescore of %s", str);
	CHECK(vtparsescore(str+4, &pre, b) == 0 && pre == nil, "without a prefix");
	CHECK(vtparsescore("vac:1234", &pre, b) < 0, "a short score was taken");
	str[10] = 'g';
	CHECK(vtparsescore(str, &pre, b) < 0, "a score with a g was taken");

	memset(&e, 0, sizeof e);
	e.gen = 7;
	e.psize = 8192;
	e.dsize = 4096;
	e.type = VtDirType+2;
	e.flags = VtEntryActive;
	e.size = 0x123456789aULL;
	memmove(e.score, sc, VtScoreSize);
	memset(b, 0, sizeof b);
	vtentrypack(&e, b, 3);
	CHECK(vtentryunpack(&f, b, 3) == 0, "vtentryunpack: %r");
	CHECK(f.gen == 7 && f.psize == 8192 && f.dsize == 4096 && f.type == e.type && f.size == e.size && memcmp(f.score, sc, VtScoreSize) == 0,
		"another entry: %lud %d %d %d %llux", f.gen, f.psize, f.dsize, f.type, f.size);
	memset(&r, 0, sizeof r);
	strcpy(r.name, "a name");
	strcpy(r.type, "vac");
	r.blocksize = 8192;
	memmove(r.score, sc, VtScoreSize);
	memmove(r.prev, sc, VtScoreSize);
	vtrootpack(&r, b);
	CHECK(vtrootunpack(&s, b) == 0 && strcmp(s.name, r.name) == 0 && strcmp(s.type, r.type) == 0 && s.blocksize == 8192
		&& memcmp(s.score, sc, VtScoreSize) == 0 && memcmp(s.prev, sc, VtScoreSize) == 0, "another root: %r");
	b[1] = 99;
	CHECK(vtrootunpack(&s, b) < 0, "a root of version 99 was taken");

	memset(b, 0, sizeof b);
	b[99] = 1;
	CHECK(vtzerotruncate(VtDataType, b, sizeof b) == 100, "vtzerotruncate: %ud", vtzerotruncate(VtDataType, b, sizeof b));
	memset(b, 0xee, sizeof b);
	vtzeroextend(VtDataType, b, 100, 1000);
	CHECK(b[99] == 0xee && b[100] == 0 && b[999] == 0, "vtzeroextend");
	/* on the disk a pointer block does not tell data from directory */
	for(i = 0; i <= VtRootType; i++)
		if(vtfromdisktype(vttodisktype(i)) != (i > VtDataType && i < VtDirType ? VtDirType+i : i))
			break;
	CHECK(i == VtRootType+1, "disk type of %d: %d", i, vtfromdisktype(vttodisktype(i)));
}

static void
messages(void)
{
	VtFcall f, g;
	Packet *p;
	int i, n;
	uchar *d;

	d = bytes(5000);
	for(i = 0; i < 6; i++){
		memset(&f, 0, sizeof f);
		f.tag = 9;
		switch(i){
		case 0: f.msgtype = VtRerror; f.error = "an error"; break;
		case 1: f.msgtype = VtThello; f.version = "02"; f.uid = "me"; f.strength = 1; f.crypto = (uchar*)"c"; f.ncrypto = 1; f.codec = (uchar*)"de"; f.ncodec = 2; break;
		case 2: f.msgtype = VtTread; f.blocktype = VtDirType; f.count = 5000; memset(f.score, 7, VtScoreSize); break;
		case 3: f.msgtype = VtRread; f.data = packetalloc(); packetappend(f.data, d, 5000); break;
		case 4: f.msgtype = VtTwrite; f.blocktype = VtDataType+3; f.data = packetalloc(); packetappend(f.data, d, 5000); break;
		case 5: f.msgtype = VtTsync; break;
		}
		p = vtfcallpack(&f);
		REQUIRE(p != nil, "vtfcallpack %d: %r", f.msgtype);
		n = packetsize(p);
		REQUIRE(vtfcallunpack(&g, p) == 0, "vtfcallunpack %d: %r", f.msgtype);
		CHECK(g.msgtype == f.msgtype && g.tag == 9, "type %d tag %d", g.msgtype, g.tag);
		switch(i){
		case 0: CHECK(strcmp(g.error, "an error") == 0, "error %s", g.error); break;
		case 1: CHECK(strcmp(g.version, "02") == 0 && strcmp(g.uid, "me") == 0 && g.ncodec == 2 && memcmp(g.codec, "de", 2) == 0, "hello"); break;
		case 2: CHECK(g.blocktype == VtDirType && g.count == 5000 && g.score[19] == 7, "read"); break;
		case 3:
		case 4: CHECK(packetsize(g.data) == 5000, "%d bytes of %d", packetsize(g.data), n); break;
		}
		vtfcallclear(&g);
	}
	p = packetalloc();
	packetappend(p, (uchar*)"\x0c\x01\x02", 3);
	CHECK(vtfcallunpack(&g, p) < 0, "a read cut short was taken");
	packetfree(p);
}

/* the server's blocks */
typedef struct Blk Blk;
struct Blk
{
	Blk	*next;
	uchar	score[VtScoreSize];
	int	type;
	Packet	*p;
};
static Blk *blks;

static void
serve(void *a)
{
	VtSrv *s;
	VtReq *r;
	Blk *b;

	s = a;
	while((r = vtgetreq(s)) != nil){
		r->rx.msgtype = r->tx.msgtype+1;
		switch(r->tx.msgtype){
		case VtTread:
			for(b = blks; b != nil; b = b->next)
				if(b->type == r->tx.blocktype && memcmp(b->score, r->tx.score, VtScoreSize) == 0)
					break;
			if(b == nil){
				r->rx.msgtype = VtRerror;
				r->rx.error = vtstrdup("no such block");
			}else
				r->rx.data = packetdup(b->p, 0, packetsize(b->p));
			break;
		case VtTwrite:
			b = vtmallocz(sizeof *b);
			b->type = r->tx.blocktype;
			b->p = packetdup(r->tx.data, 0, packetsize(r->tx.data));
			packetsha1(b->p, b->score);
			memmove(r->rx.score, b->score, VtScoreSize);
			b->next = blks;
			blks = b;
			break;
		}
		vtrespond(r);
	}
}

static VtConn*
connect(void)
{
	char addr[64];
	VtSrv *s;
	VtConn *z;
	int i;

	for(i = 0; i < 20; i++){
		snprint(addr, sizeof addr, "tcp!127.0.0.1!%d", 20000+(getpid()*7+i)%20000);
		s = vtlisten(addr);
		if(s != nil)
			break;
	}
	REQUIRE(s != nil, "vtlisten: %r");
	proccreate(serve, s, 64*1024);
	z = vtdial(addr);
	REQUIRE(z != nil, "vtdial: %r");
	REQUIRE(vtconnect(z) >= 0, "vtconnect: %r");
	return z;
}

static void
client(void)
{
	VtConn *z;
	uchar *d, *b, score[VtScoreSize], want[VtScoreSize];
	int i, n, r, bad;

	z = connect();
	CHECK(vtping(z) >= 0, "vtping: %r");
	d = bytes(VtMaxLumpSize);
	b = malloc(VtMaxLumpSize);
	bad = 0;
	for(i = 0; i < 60; i++){
		n = i == 59 ? VtMaxLumpSize : 1 + i*900;
		d[0] = i;
		if(vtwrite(z, score, VtDataType, d, n) < 0){
			atffail("vtwrite of %d: %r", n);
			break;
		}
		vtsha1(want, d, n);
		if(memcmp(score, want, VtScoreSize) != 0)
			bad++;
		r = vtread(z, score, VtDataType, b, VtMaxLumpSize);
		if(r != n || memcmp(b, d, n) != 0)
			bad++;
	}
	CHECK(bad == 0, "%d wrong of 120", bad);
	CHECK(vtread(z, score, VtDirType, b, VtMaxLumpSize) < 0, "a block of another type was read");
	score[3]++;
	CHECK(vtread(z, score, VtDataType, b, VtMaxLumpSize) < 0, "a block that is not there was read");
	CHECK(vtsync(z) >= 0, "vtsync: %r");
	vthangup(z);
	CHECK(vtread(z, score, VtDataType, b, 100) < 0, "read after vthangup");
}

/* a file in a tree of blocks */
static void
files(void)
{
	VtConn *z;
	VtCache *c;
	VtFile *root, *f;
	VtEntry e;
	uchar *d, *b;
	int i, n, bad;

	z = connect();
	c = vtcachealloc(z, 1024, 100);
	REQUIRE(c != nil, "vtcachealloc: %r");
	vtcachesetwrite(c, vtwrite);
	root = vtfilecreateroot(c, 1024, 1024, VtDirType);
	REQUIRE(root != nil, "vtfilecreateroot: %r");
	REQUIRE(vtfilelock(root, VtORDWR) >= 0, "vtfilelock: %r");
	f = vtfilecreate(root, 1024, 1024, VtDataType);
	REQUIRE(f != nil, "vtfilecreate: %r");
	vtfileunlock(root);	/* f's lock is on root's block */
	REQUIRE(vtfilelock(f, VtORDWR) >= 0, "vtfilelock: %r");
	d = bytes(300000);
	b = malloc(300000);
	for(i = 0; i < 300000; i += n){
		n = 7000;
		if(n > 300000-i)
			n = 300000-i;
		n = vtfilewrite(f, d+i, n, i);
		REQUIRE(n > 0, "vtfilewrite at %d: %r", i);
		/* what is not written stays in the cache */
		if(i/50000 != (i+n)/50000)
			REQUIRE(vtfileflushbefore(f, i) >= 0, "vtfileflushbefore %d: %r", i);
	}
	REQUIRE(vtfileflush(f) >= 0, "vtfileflush: %r");
	CHECK(vtfilegetsize(f) == 300000, "size %llud", vtfilegetsize(f));
	vtfileunlock(f);
	vtfileclose(f);
	REQUIRE(vtfilelock(root, VtORDWR) >= 0, "vtfilelock: %r");
	REQUIRE(vtfileflush(root) >= 0, "vtfileflush of the root: %r");
	REQUIRE(vtfilegetentry(root, &e) >= 0, "vtfilegetentry: %r");
	vtfileunlock(root);
	vtfileclose(root);
	vtcachefree(c);

	/* with an empty cache: from the server */
	c = vtcachealloc(z, 1024, 100);
	root = vtfileopenroot(c, &e);
	REQUIRE(root != nil, "vtfileopenroot: %r");
	vtfilelock(root, VtOREAD);
	f = vtfileopen(root, 0, VtOREAD);
	REQUIRE(f != nil, "vtfileopen: %r");
	vtfileunlock(root);
	vtfilelock(f, VtOREAD);
	bad = 0;
	for(i = 0; i < 300000; i += n){
		n = vtfileread(f, b+i, 8192, i);
		if(n <= 0)
			break;
	}
	CHECK(i == 300000 && memcmp(b, d, 300000) == 0, "%d of 300000 bytes read: %r", i);
	n = vtfileread(f, b, 100, 123456);
	CHECK(n == 100 && memcmp(b, d+123456, 100) == 0, "read in the middle: %d", n);
	CHECK(vtfileread(f, b, 100, 300000) == 0, "read at the end");
	USED(bad);
	vtfileunlock(f);
	vtfileclose(f);
	vtfileclose(root);
}

static Atfcase cases[] = {
	{"packets", "packets", packets},
	{"formats", "scores, entries, roots, zeros", formats},
	{"messages", "vtfcallpack, vtfcallunpack", messages},
	{"client", "blocks written and read over TCP", client, 60, "net=loopback"},
	{"files", "a file as a tree of blocks", files, 120, "net=loopback"},
	{nil},
};

void
threadmain(int argc, char **argv)
{
	atfexits = endall;
	atfmain(argc, argv, cases);
}
