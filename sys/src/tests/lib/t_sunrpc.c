/* libsunrpc: messages, a client and a server of a program of its own */
#include <u.h>
#include <libc.h>
#include <thread.h>
#include <sunrpc.h>
#include <atf.h>

enum
{
	Prog = 0x20001234,
	Vers = 3,
	TNull = 0, RNull, TEcho, REcho,
};

typedef struct Echo Echo;
struct Echo
{
	SunCall	call;
	char	*s;
	u32int	n;
	uchar	*o;
	u32int	no;
};

static void
endall(char *s)
{
	threadexitsall(s);
}

static int
nullpack(uchar *a, uchar *ea, uchar **pa, SunCall *c)
{
	USED(ea); USED(c);
	*pa = a;
	return 0;
}

static uint
nullsize(SunCall *c)
{
	USED(c);
	return 0;
}

static void
nullfmt(Fmt *f, SunCall *c)
{
	USED(c);
	fmtprint(f, "null");
}

static int
echopack(uchar *a, uchar *ea, uchar **pa, SunCall *c)
{
	Echo *e;

	e = (Echo*)c;
	if(sunStringPack(a, ea, &a, &e->s, 1000) < 0 || sunUint32Pack(a, ea, &a, &e->n) < 0
	|| sunVarOpaquePack(a, ea, &a, &e->o, &e->no, 5000) < 0)
		return -1;
	*pa = a;
	return 0;
}

static int
echounpack(uchar *a, uchar *ea, uchar **pa, SunCall *c)
{
	Echo *e;

	e = (Echo*)c;
	if(sunStringUnpack(a, ea, &a, &e->s, 1000) < 0 || sunUint32Unpack(a, ea, &a, &e->n) < 0
	|| sunVarOpaqueUnpack(a, ea, &a, &e->o, &e->no, 5000) < 0)
		return -1;
	*pa = a;
	return 0;
}

static uint
echosize(SunCall *c)
{
	Echo *e;

	e = (Echo*)c;
	return sunStringSize(e->s) + 4 + sunVarOpaqueSize(e->no);
}

static void
echofmt(Fmt *f, SunCall *c)
{
	fmtprint(f, "echo %s", ((Echo*)c)->s);
}

static SunProc procs[] = {
	{nullpack, nullpack, nullsize, nullfmt, sizeof(SunCall)},
	{nullpack, nullpack, nullsize, nullfmt, sizeof(SunCall)},
	{echopack, echounpack, echosize, echofmt, sizeof(Echo)},
	{echopack, echounpack, echosize, echofmt, sizeof(Echo)},
};
static SunProg prog = {Prog, Vers, procs, nelem(procs)};

static void
basic(void)
{
	uchar b[100], *p, op[3], oq[3];
	u32int u, v;
	u64int l, m;
	char *s, *t;

	p = b;
	u = 0xfedcba98;
	CHECK(sunUint32Pack(p, b+sizeof b, &p, &u) >= 0 && p == b+4 && memcmp(b, "\xfe\xdc\xba\x98", 4) == 0, "sunUint32Pack");
	l = 0xfedcba9876543210ULL;
	CHECK(sunUint64Pack(p, b+sizeof b, &p, &l) >= 0 && p == b+12 && memcmp(b+4, "\xfe\xdc\xba\x98\x76\x54\x32\x10", 8) == 0, "sunUint64Pack");
	s = "hello";
	CHECK(sunStringSize(s) == 12, "sunStringSize: %ud", sunStringSize(s));
	CHECK(sunStringPack(p, b+sizeof b, &p, &s, 100) >= 0 && p == b+24 && memcmp(b+12, "\0\0\0\5hello\0\0\0", 12) == 0, "sunStringPack");
	memmove(op, "xyz", 3);
	CHECK(sunFixedOpaquePack(p, b+sizeof b, &p, op, 3) >= 0 && p == b+28, "sunFixedOpaquePack");
	p = b;
	CHECK(sunUint32Unpack(p, b+28, &p, &v) >= 0 && v == u, "sunUint32Unpack: %ux", v);
	CHECK(sunUint64Unpack(p, b+28, &p, &m) >= 0 && m == l, "sunUint64Unpack: %llux", m);
	CHECK(sunStringUnpack(p, b+28, &p, &t, 100) >= 0 && strcmp(t, s) == 0, "sunStringUnpack");
	CHECK(sunFixedOpaqueUnpack(p, b+28, &p, oq, 3) >= 0 && memcmp(op, oq, 3) == 0 && p == b+28, "sunFixedOpaqueUnpack");
	p = b;
	CHECK(sunUint32Unpack(p, b+3, &p, &v) < 0, "4 of 3 bytes");
	/* a length that is larger than the message, and one near 2^32 */
	memmove(b, "\0\0\0\x40" "abcd", 8);
	p = b;
	CHECK(sunStringUnpack(p, b+8, &p, &t, 100) < 0, "a string of 64 in 4 bytes");
	memmove(b, "\xff\xff\xff\xfe" "abcd", 8);
	p = b;
	CHECK(sunStringUnpack(p, b+8, &p, &t, 0xffffffffU) < 0, "a string of 2^32-2 in 4 bytes");
}

static void
rpcs(void)
{
	uchar b[300], *p, *e;
	SunRpc r, q;
	SunAuthUnix a, c;
	uint n;

	memset(&r, 0, sizeof r);
	r.xid = 0x1234;
	r.iscall = 1;
	r.prog = Prog;
	r.vers = Vers;
	r.proc = 1;
	n = sunRpcSize(&r);
	p = b;
	CHECK(sunRpcPack(p, b+sizeof b, &p, &r) == SunSuccess && p == b+n, "sunRpcPack: %d of %ud bytes", (int)(p-b), n);
	e = p;
	p = b;
	CHECK(sunRpcUnpack(p, e, &p, &q) == SunSuccess && q.iscall && q.xid == r.xid && q.prog == Prog && q.vers == Vers && q.proc == 1, "a call back");
	p = b;
	CHECK(sunRpcUnpack(p, e-5, &p, &q) != SunSuccess, "a call cut short");
	r.iscall = 0;
	r.status = SunProgMismatch;
	r.low = 2;
	r.high = 5;
	p = b;
	CHECK(sunRpcPack(p, b+sizeof b, &p, &r) == SunSuccess, "a reply");
	e = p;
	p = b;
	CHECK(sunRpcUnpack(p, e, &p, &q) == SunSuccess && !q.iscall && q.status == SunProgMismatch && q.low == 2 && q.high == 5, "a reply back: %ux", q.status);

	memset(&a, 0, sizeof a);
	a.stamp = 5;
	a.sysname = "system";
	a.uid = 100;
	a.gid = 200;
	a.g[0] = 1;
	a.g[1] = 2;
	a.ng = 2;
	n = sunAuthUnixSize(&a);
	p = b;
	CHECK(sunAuthUnixPack(p, b+sizeof b, &p, &a) >= 0 && p == b+n, "sunAuthUnixPack: %d of %ud", (int)(p-b), n);
	e = p;
	p = b;
	CHECK(sunAuthUnixUnpack(p, e, &p, &c) >= 0 && c.uid == 100 && c.gid == 200 && c.ng == 2 && c.g[1] == 2 && strcmp(c.sysname, "system") == 0, "an auth back");
}

static void
server(void *a)
{
	Channel *c;
	SunMsg *m;
	Echo rx, *tx;

	c = a;
	while((m = recvp(c)) != nil){
		memset(&rx, 0, sizeof rx);
		if((int)m->call->type == TEcho){
			tx = (Echo*)m->call;
			rx.s = tx->s;
			rx.n = tx->n+1;
			rx.o = tx->o;
			rx.no = tx->no;
		}
		sunMsgReply(m, &rx.call);
	}
}

/* records a client of ours does not send: the server takes the next connection */
static void
badrecords(char *addr)
{
	static char *rec[] = {
		"\0\0\0\0",		/* an empty fragment, not the last */
		"\x80\0\0\0",		/* an empty message */
		"\x7f\xff\xff\xff",	/* 2 GB */
		"\0\0\0\0\xff\xff\xff\xff",
	};
	static int len[] = {4, 4, 4, 8};
	char b[4];
	int i, j, fd;

	for(i = 0; i < 200; i++){
		j = i%nelem(rec);
		fd = dial(addr, nil, nil, nil);
		if(fd < 0){
			atffail("connection %d: %r", i);
			return;
		}
		write(fd, rec[j], len[j]);
		if(j >= 2)
			CHECK(read(fd, b, 4) <= 0, "record %d: an answer", j);
		close(fd);
	}
}

static void
call(char *net)
{
	SunSrv *srv;
	SunClient *cl;
	Channel *c;
	SunCall tx, rx;
	Echo te, re;
	uchar *tofree, data[4000];
	char addr[64];
	int i, bad;

	sunFmtInstall(&prog);
	srv = sunSrv();
	c = chancreate(sizeof(SunMsg*), 4);
	sunSrvProg(srv, &prog, c);
	for(i = 0; i < 20; i++){
		snprint(addr, sizeof addr, "%s!127.0.0.1!%d", net, 20000+(getpid()*7+i)%20000);
		if(sunSrvAnnounce(srv, addr) >= 0)
			break;
	}
	REQUIRE(i < 20, "sunSrvAnnounce %s: %r", addr);
	sunSrvThreadCreate(srv, server, c);
	if(strcmp(net, "tcp") == 0)
		badrecords(addr);
	cl = sunDial(addr);
	REQUIRE(cl != nil, "sunDial %s: %r", addr);
	sunClientProg(cl, &prog);
	memset(&tx, 0, sizeof tx);
	sunCallSetup(&tx, &prog, 0);
	memset(&rx, 0, sizeof rx);
	CHECK(sunClientRpc(cl, 0, &tx, &rx, nil) >= 0, "%s: the null call: %r", net);
	bad = 0;
	for(i = 0; i < sizeof data; i++)
		data[i] = i*3;
	for(i = 0; i < 100; i++){
		memset(&te, 0, sizeof te);
		sunCallSetup(&te.call, &prog, TEcho);
		te.s = "a string";
		te.n = i;
		te.o = data;
		te.no = i*40;
		memset(&re, 0, sizeof re);
		tofree = nil;
		if(sunClientRpc(cl, 0, &te.call, &re.call, &tofree) < 0){
			atffail("%s: call %d: %r", net, i);
			break;
		}
		if(strcmp(re.s, te.s) != 0 || re.n != i+1 || re.no != i*40 || memcmp(re.o, data, re.no) != 0)
			bad++;
		free(tofree);
	}
	CHECK(bad == 0, "%s: %d of 100 answers", net, bad);
	/* a procedure the program does not have */
	tx.rpc.proc = 7;
	CHECK(sunClientRpc(cl, 0, &tx, &rx, nil) < 0, "%s: procedure 7 answers", net);
	sunClientClose(cl);
}

/* a server that hangs up: an error, no wait without end */
static void
hanger(void *a)
{
	char ldir[40], b[4];
	int l, fd;

	l = listen(a, ldir);
	fd = accept(l, ldir);
	close(l);
	read(fd, b, 4);
	close(fd);
}

static void
hungup(void)
{
	SunClient *cl;
	SunCall tx, rx;
	char addr[64], dir[40];
	int i;

	sunFmtInstall(&prog);
	for(i = 0; i < 20; i++){
		snprint(addr, sizeof addr, "tcp!127.0.0.1!%d", 20000+(getpid()*7+i)%20000);
		if(announce(addr, dir) >= 0)
			break;
	}
	REQUIRE(i < 20, "announce %s: %r", addr);
	proccreate(hanger, dir, 32*1024);
	cl = sunDial(addr);
	REQUIRE(cl != nil, "sunDial %s: %r", addr);
	sunClientProg(cl, &prog);
	memset(&tx, 0, sizeof tx);
	sunCallSetup(&tx, &prog, TNull);
	memset(&rx, 0, sizeof rx);
	CHECK(sunClientRpc(cl, 0, &tx, &rx, nil) < 0, "an answer of a server that hung up");
	CHECK(sunClientRpc(cl, 0, &tx, &rx, nil) < 0, "another one");
	sunClientClose(cl);
}

static void
tcp(void)
{
	call("tcp");
}

static void
udp(void)
{
	call("udp");
}

static Atfcase cases[] = {
	{"basic", "integers, strings, opaque data", basic},
	{"rpcs", "the call and the reply", rpcs},
	{"tcp", "client and server over TCP", tcp, 60, "net=loopback"},
	{"udp", "client and server over UDP", udp, 60, "net=loopback"},
	{"hungup", "a server that hangs up", hungup, 60, "net=loopback"},
	{nil},
};

void
threadmain(int argc, char **argv)
{
	atfexits = endall;
	atfmain(argc, argv, cases);
}
