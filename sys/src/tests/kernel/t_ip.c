/*
 * ip(3) and dial(2): tcp and udp over the loopback medium, in IP stacks of
 * the test's own (bind '#I101' ..), so that /net stays as it is
 */
#include <u.h>
#include <libc.h>
#include <atf.h>

enum
{
	Big	= 3*1024*1024+17,
};

static char net[64];
static int ifcfd = -1;

static int
ctl(int fd, char *s)
{
	return write(fd, s, strlen(s));
}

/* a small file's text */
static char*
text(char *dir, char *name)
{
	static char buf[8192];
	char path[128];
	int fd, n, m;

	snprint(path, sizeof path, "%s/%s", dir, name);
	fd = open(path, OREAD);
	REQUIRE(fd >= 0, "%s: %r", path);
	for(n = 0; n < sizeof buf-1 && (m = read(fd, buf+n, sizeof buf-1-n)) > 0; n += m)
		;
	close(fd);
	buf[n] = 0;
	return buf;
}

static void
cleanup(void)
{
	/* the stack stays in the kernel, its interface not */
	if(ifcfd >= 0)
		ctl(ifcfd, "unbind");
}

/* stack n with a loopback interface */
static void
stack(int n)
{
	char dev[16], path[64];
	int fd;

	snprint(dev, sizeof dev, "#I%d", n);
	strcpy(net, "/tmp/net");	/* short: dial's directories are of 40 bytes */
	fd = create(net, OREAD, DMDIR|0777);
	REQUIRE(fd >= 0, "mkdir %s: %r", net);
	close(fd);
	REQUIRE(bind(dev, net, MREPL) >= 0, "bind %s: %r", dev);
	snprint(path, sizeof path, "%s/ipifc/clone", net);
	ifcfd = open(path, ORDWR);
	REQUIRE(ifcfd >= 0, "%s: %r", path);
	REQUIRE(ctl(ifcfd, "bind loopback /dev/null") > 0, "bind loopback: %r");
	atexit(cleanup);
	REQUIRE(ctl(ifcfd, "add 127.0.0.1 255.0.0.0") > 0, "add 127.0.0.1: %r");
	REQUIRE(ctl(ifcfd, "add ::1 /128") > 0, "add ::1: %r");
}

static char*
addr(char *proto, char *rest)
{
	static char buf[4][128];
	static int i;

	i = (i+1) % nelem(buf);
	snprint(buf[i], sizeof buf[i], "%s/%s!%s", net, proto, rest);
	return buf[i];
}

/* the port of the connection in dir */
static int
port(char *dir, char *end)
{
	char *p;

	p = strchr(text(dir, end), '!');
	REQUIRE(p != nil, "%s/%s: %s", dir, end, text(dir, end));
	return atoi(p+1);
}

static void
fill(uchar *p, long n, int seed)
{
	ulong x;

	for(x = seed; n-- > 0; *p++ = x>>16)
		x = x*1103515245 + 12345;
}

static int
child(void)
{
	int pid;

	pid = fork();
	REQUIRE(pid >= 0, "fork: %r");
	return pid;
}

static void
childok(char *what)
{
	Waitmsg *w;

	w = wait();
	REQUIRE(w != nil, "wait: %r");
	CHECK(w->msg[0] == 0, "%s: %s", what, w->msg);
	free(w);
}

/* a pair of ends: *a called, *b was called */
static void
pair(char *where, int *a, int *b, char *adir, char *bdir)
{
	char dir[40], ldir[40], ad[80];
	int acfd, lcfd;

	snprint(ad, sizeof ad, "%s!0", where);
	acfd = announce(addr("tcp", ad), dir);
	REQUIRE(acfd >= 0, "announce %s: %r", ad);
	snprint(ad, sizeof ad, "%s!%d", where, port(dir, "local"));
	*a = dial(addr("tcp", ad), nil, adir, nil);
	REQUIRE(*a >= 0, "dial %s: %r", ad);
	lcfd = listen(dir, ldir);
	REQUIRE(lcfd >= 0, "listen: %r");
	*b = accept(lcfd, ldir);
	REQUIRE(*b >= 0, "accept: %r");
	if(bdir != nil)
		strcpy(bdir, ldir);
	close(lcfd);
	close(acfd);
}

static void
tpair(char *where)
{
	char adir[40], bdir[40], buf[64];
	int a, b, n;

	pair(where, &a, &b, adir, bdir);
	CHECK(strncmp(text(adir, "status"), "Established", 11) == 0, "status %s", text(adir, "status"));
	n = port(adir, "local");
	CHECK(port(bdir, "remote") == n, "the ports %d and %d", n, port(bdir, "remote"));
	n = port(bdir, "local");
	CHECK(port(adir, "remote") == n, "the ports %d and %d", n, port(adir, "remote"));

	REQUIRE(write(a, "hello", 5) == 5, "write: %r");
	CHECK(readn(b, buf, 5) == 5 && memcmp(buf, "hello", 5) == 0, "a to b: %r");
	REQUIRE(write(b, "back", 4) == 4, "write: %r");
	CHECK(readn(a, buf, 4) == 4 && memcmp(buf, "back", 4) == 0, "b to a: %r");

	/* what was sent before the end is read, then the end */
	REQUIRE(write(a, "last", 4) == 4, "write: %r");
	close(a);
	CHECK(readn(b, buf, sizeof buf) == 4 && memcmp(buf, "last", 4) == 0, "the last bytes: %r");
	CHECK(read(b, buf, sizeof buf) <= 0, "bytes after the end");
	close(b);
}

static void
tcp4(void)
{
	stack(101);
	tpair("127.0.0.1");
}

static void
tcp6(void)
{
	stack(102);
	tpair("::1");
}

/* 3 MB in both directions at the same time */
static void
tcpbig(void)
{
	uchar *p, *q;
	int a, b, n, m, i;
	static int sizes[] = {1, 1459, 1460, 8192, 65536, 100000, 7};

	stack(103);
	pair("127.0.0.1", &a, &b, nil, nil);
	p = malloc(Big);
	q = malloc(Big);
	REQUIRE(p != nil && q != nil, "malloc: %r");
	for(i = 0; i < 2; i++){
		if(child() == 0){
			fill(p, Big, i);
			for(n = 0; n < Big; n += m){
				m = sizes[(n/1000+i) % nelem(sizes)];
				if(m > Big-n)
					m = Big-n;
				if(write(i ? a : b, p+n, m) != m)
					exits("write");
			}
			exits(nil);
		}
	}
	if(child() == 0){
		fill(p, Big, 0);
		if(readn(a, q, Big) != Big)
			exits("short");
		exits(memcmp(p, q, Big) == 0 ? nil : "other bytes");
	}
	fill(p, Big, 1);
	n = readn(b, q, Big);
	CHECK(n == Big, "read %d: %r", n);
	CHECK(memcmp(p, q, Big) == 0, "other bytes");
	for(i = 0; i < 3; i++)
		childok("a process of three");
}

/* a reader that does not read stops the writer, and nothing is lost */
static void
tcpslow(void)
{
	uchar *p, *q;
	int a, b, n;

	stack(104);
	pair("127.0.0.1", &a, &b, nil, nil);
	p = malloc(Big);
	q = malloc(Big);
	REQUIRE(p != nil && q != nil, "malloc: %r");
	fill(p, Big, 5);
	if(child() == 0){
		close(b);
		n = write(a, p, Big);
		close(a);
		exits(n == Big ? nil : "write");
	}
	close(a);
	sleep(2000);
	n = readn(b, q, Big);
	CHECK(n == Big, "read %d: %r", n);
	CHECK(memcmp(p, q, Big) == 0, "other bytes");
	childok("the writer");
	CHECK(read(b, q, 1) <= 0, "bytes after the end");
}

static void
tcperr(void)
{
	char dir[40], ldir[40], ad[64], e[ERRMAX], buf[8];
	int acfd, fd, lcfd, n;

	stack(105);
	fd = dial(addr("tcp", "127.0.0.1!9"), nil, nil, nil);
	rerrstr(e, sizeof e);
	CHECK(fd < 0 && strstr(e, "refused") != nil, "a port nobody listens on: %d %s", fd, e);

	acfd = announce(addr("tcp", "*!0"), dir);
	REQUIRE(acfd >= 0, "announce: %r");
	n = port(dir, "local");
	CHECK(n > 0, "port 0 stays %d", n);
	CHECK(strncmp(text(dir, "status"), "Listen", 6) == 0, "status %s", text(dir, "status"));
	snprint(ad, sizeof ad, "*!%d", n);
	CHECK(announce(addr("tcp", ad), ldir) < 0, "port %d announced twice", n);

	/* a chosen local port, once */
	snprint(ad, sizeof ad, "127.0.0.1!%d", n);
	fd = dial(addr("tcp", ad), "12345", ldir, nil);
	REQUIRE(fd >= 0, "from port 12345: %r");
	CHECK(port(ldir, "local") == 12345, "local %s", text(ldir, "local"));
	CHECK(dial(addr("tcp", ad), "12345", nil, nil) < 0, "the same two ports twice");
	lcfd = listen(dir, ldir);
	REQUIRE(lcfd >= 0, "listen: %r");
	CHECK(port(ldir, "remote") == 12345, "remote %s", text(ldir, "remote"));
	reject(lcfd, ldir, "no");
	close(lcfd);
	CHECK(read(fd, buf, sizeof buf) <= 0, "read after a reject");
	close(fd);
	close(acfd);
	CHECK(dial(addr("tcp", ad), nil, nil, nil) < 0, "a call after the announcement's end");
}

/* the other end closes with bytes unread: the writer gets an error, not a hang */
static void
tcphangup(void)
{
	char buf[1024], adir[40];
	int a, b, i, cfd;

	stack(106);
	pair("127.0.0.1", &a, &b, adir, nil);
	REQUIRE(write(a, "x", 1) == 1, "write: %r");
	close(b);
	memset(buf, 0, sizeof buf);
	for(i = 0; i < 10000 && write(a, buf, sizeof buf) == sizeof buf; i++)
		;
	CHECK(i < 10000, "10 MB written to a closed connection");
	print("%d writes\n", i);
	close(a);

	/* hangup(2) */
	pair("127.0.0.1", &a, &b, adir, nil);
	snprint(buf, sizeof buf, "%s/ctl", adir);
	cfd = open(buf, ORDWR);
	REQUIRE(cfd >= 0, "%s: %r", buf);
	CHECK(hangup(cfd) >= 0, "hangup: %r");
	CHECK(read(b, buf, sizeof buf) <= 0, "read after the hangup");
	CHECK(write(a, "x", 1) < 0, "written after the hangup");
}

/* many connections at once, each with its own bytes */
static void
tcpmany(void)
{
	enum { N = 40 };
	char dir[40], ldir[40], ad[64], buf[64], want[64];
	int acfd, lcfd, fd, i, n;

	stack(107);
	acfd = announce(addr("tcp", "127.0.0.1!0"), dir);
	REQUIRE(acfd >= 0, "announce: %r");
	snprint(ad, sizeof ad, "127.0.0.1!%d", port(dir, "local"));
	if(child() == 0){
		for(i = 0; i < N; i++){
			lcfd = listen(dir, ldir);
			if(lcfd < 0)
				exits("listen");
			switch(fork()){
			case -1:
				exits("fork");
			case 0:
				fd = accept(lcfd, ldir);
				while((n = read(fd, buf, sizeof buf)) > 0)
					write(fd, buf, n);
				_exits(nil);
			}
			close(lcfd);
		}
		while(waitpid() > 0)
			;
		exits(nil);
	}
	for(i = 0; i < N; i++)
		if(child() == 0){
			fd = dial(addr("tcp", ad), nil, nil, nil);
			if(fd < 0)
				exits("dial");
			for(n = 0; n < 20; n++){
				snprint(want, sizeof want, "%d of %d", n, i);
				if(write(fd, want, strlen(want)+1) != strlen(want)+1)
					exits("write");
				if(readn(fd, buf, strlen(want)+1) != strlen(want)+1 || strcmp(buf, want) != 0)
					exits("another answer");
			}
			exits(nil);
		}
	for(i = 0; i < N+1; i++)
		childok("a process of 41");
}

static void
tconninfo(void)
{
	NetConnInfo *nc;
	char adir[40];
	int a, b;

	stack(108);
	pair("127.0.0.1", &a, &b, adir, nil);
	nc = getnetconninfo(adir, -1);
	REQUIRE(nc != nil, "getnetconninfo: %r");
	CHECK(strcmp(nc->lsys, "127.0.0.1") == 0 && strcmp(nc->rsys, "127.0.0.1") == 0, "%s %s", nc->lsys, nc->rsys);
	CHECK(atoi(nc->lserv) == port(adir, "local"), "lserv %s", nc->lserv);
	CHECK(atoi(nc->rserv) == port(adir, "remote"), "rserv %s", nc->rserv);
	freenetconninfo(nc);
	nc = getnetconninfo(nil, b);
	REQUIRE(nc != nil, "by its fd: %r");
	CHECK(atoi(nc->rserv) == port(adir, "local"), "rserv %s", nc->rserv);
	freenetconninfo(nc);
}

/* udp: a write is a datagram, a read one */
static void
udp(void)
{
	static int sizes[] = {1, 100, 1472, 1473, 8192, 30000};
	uchar *p, *q;
	char dir[40], cdir[40], ad[64];
	int s, sfd, c, cfd, n, i;

	stack(109);
	/* the server's end: announce and headers, ip(3) */
	cfd = announce(addr("udp", "127.0.0.1!0"), dir);
	REQUIRE(cfd >= 0, "announce: %r");
	snprint(ad, sizeof ad, "127.0.0.1!%d", port(dir, "local"));
	CHECK(ctl(cfd, "headers") > 0, "headers: %r");
	s = open(smprint("%s/data", dir), ORDWR);
	REQUIRE(s >= 0, "%s/data: %r", dir);
	c = dial(addr("udp", ad), nil, cdir, nil);
	REQUIRE(c >= 0, "dial %s: %r", ad);
	p = malloc(65536);
	q = malloc(65536);
	REQUIRE(p != nil && q != nil, "malloc: %r");
	alarm(20*1000);
	for(i = 0; i < nelem(sizes); i++){
		fill(p, sizes[i], i);
		n = write(c, p, sizes[i]);
		CHECK(n == sizes[i], "write of %d: %d %r", sizes[i], n);
		n = read(s, q, 65536);
		CHECK(n == 52+sizes[i], "%d bytes: read %d, want a header of 52 more: %r", sizes[i], n);
		CHECK(n < 52 || memcmp(p, q+52, n-52) == 0, "%d bytes: others", sizes[i]);
		/* raddr[16] laddr[16] ifcaddr[16] rport[2] lport[2] */
		CHECK((q[48]<<8|q[49]) == port(cdir, "local"), "rport %d", q[48]<<8|q[49]);
		CHECK((q[50]<<8|q[51]) == port(cdir, "remote"), "lport %d", q[50]<<8|q[51]);
		CHECK(q[10] == 0xff && q[11] == 0xff && q[12] == 127 && q[15] == 1, "raddr %d.%d.%d.%d", q[12], q[13], q[14], q[15]);
		/* the same header sends it back */
		CHECK(write(s, q, n) == n, "back: %r");
		n = read(c, q, 65536);
		CHECK(n == sizes[i] && memcmp(p, q, n) == 0, "%d bytes back: %d %r", sizes[i], n);
	}
	/* two stay two, and a short read drops the rest */
	CHECK(write(c, "first", 5) == 5 && write(c, "2nd", 3) == 3, "write: %r");
	n = read(s, q, 52+2);
	CHECK(n == 54 && memcmp(q+52, "fi", 2) == 0, "a short read: %d", n);
	n = read(s, q, 65536);
	CHECK(n == 55 && memcmp(q+52, "2nd", 3) == 0, "the second: %d", n);
	alarm(0);
	sfd = announce(addr("udp", ad), cdir);
	CHECK(sfd < 0, "the port announced twice");
}

/* ipifc's ctl, ipselftab, iproute */
static int
hasline(char *file, char *a, char *b)
{
	char *p, *e;

	for(p = text(net, file); *p; p = e){
		e = strchr(p, '\n');
		if(e == nil)
			e = p+strlen(p);
		else
			*e++ = 0;
		if(strstr(p, a) != nil && strstr(p, b) != nil)
			return 1;
	}
	return 0;
}

static void
ifc(void)
{
	char ad[64];
	int fd, a, b;

	stack(110);
	CHECK(hasline("ipselftab", "127.0.0.1", ""), "ipselftab:\n%s", text(net, "ipselftab"));
	CHECK(!hasline("ipselftab", "10.9.8.7", ""), "10.9.8.7 is there");
	CHECK(dial(addr("tcp", "10.9.8.7!7"), nil, nil, nil) < 0, "a call without a route");
	REQUIRE(ctl(ifcfd, "add 10.9.8.7 255.255.255.0") > 0, "add: %r");
	CHECK(hasline("ipselftab", "10.9.8.7", ""), "ipselftab:\n%s", text(net, "ipselftab"));
	CHECK(hasline("iproute", "10.9.8.0", "/120"), "iproute:\n%s", text(net, "iproute"));
	pair("10.9.8.7", &a, &b, nil, nil);
	close(a);
	close(b);

	snprint(ad, sizeof ad, "%s/iproute", net);
	fd = open(ad, ORDWR);
	REQUIRE(fd >= 0, "%s: %r", ad);
	CHECK(ctl(fd, "tag atf") > 0, "tag: %r");
	CHECK(ctl(fd, "add 192.0.2.0 255.255.255.0 10.9.8.1") > 0, "add: %r");
	CHECK(hasline("iproute", "192.0.2.0", "atf"), "iproute:\n%s", text(net, "iproute"));
	CHECK(hasline("iproute", "192.0.2.0", "10.9.8.1"), "iproute:\n%s", text(net, "iproute"));
	CHECK(ctl(fd, "del 192.0.2.0 255.255.255.0") > 0, "del: %r");
	CHECK(!hasline("iproute", "192.0.2.0", ""), "the route stays:\n%s", text(net, "iproute"));
	CHECK(ctl(fd, "rubbish 1 2 3") < 0, "a rubbish command was taken");
	close(fd);

	CHECK(ctl(ifcfd, "remove 10.9.8.7 255.255.255.0") > 0 || ctl(ifcfd, "del 10.9.8.7 255.255.255.0") > 0, "del: %r");
	CHECK(!hasline("ipselftab", "10.9.8.7", ""), "it stays:\n%s", text(net, "ipselftab"));
	CHECK(!hasline("iproute", "10.9.8.0", ""), "its route stays:\n%s", text(net, "iproute"));
	CHECK(ctl(ifcfd, "rubbish") < 0, "a rubbish command was taken");
}

/* a stack is one of its own */
static void
stacks(void)
{
	char dir[40], ad[64], first[64];
	int fd, acfd;

	stack(111);
	acfd = announce(addr("tcp", "*!0"), dir);
	REQUIRE(acfd >= 0, "announce: %r");
	snprint(ad, sizeof ad, "127.0.0.1!%d", port(dir, "local"));
	strcpy(first, net);
	fd = create("/tmp/other", OREAD, DMDIR|0777);
	REQUIRE(fd >= 0, "mkdir: %r");
	close(fd);
	REQUIRE(bind("#I112", "/tmp/other", MREPL) >= 0, "bind: %r");
	strcpy(net, "/tmp/other");
	CHECK(!hasline("ipselftab", "127.0.0.1", ""), "127.0.0.1 is in the other too");
	CHECK(dial(addr("tcp", ad), nil, nil, nil) < 0, "a call from one stack to the other");
	strcpy(net, first);
	fd = dial(addr("tcp", ad), nil, nil, nil);
	CHECK(fd >= 0, "in its own: %r");
}

static Atfcase cases[] = {
	{"tcp", "a connection over IPv4", tcp4},
	{"tcp6", "a connection over IPv6", tcp6},
	{"tcpbig", "3 MB both ways at once", tcpbig, 120},
	{"tcpslow", "flow control", tcpslow, 120},
	{"tcperr", "refused, announced twice, rejected, local ports", tcperr, 60},
	{"tcphangup", "writing to a closed connection, hangup", tcphangup, 60},
	{"tcpmany", "40 connections at once", tcpmany, 60},
	{"conninfo", "getnetconninfo", tconninfo},
	{"udp", "datagrams, headers", udp, 60},
	{"ifc", "ipifc's commands, ipselftab, iproute", ifc, 60},
	{"stacks", "two stacks", stacks},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
