/*
 * tlsClient and tlsServer of pushtls(2) with a pre-shared key, also with
 * someone between them; X.509 certificates. With a certificate and factotum:
 * cmd/t_tls
 */
#include <u.h>
#include <libc.h>
#include <mp.h>
#include <libsec.h>
#include <atf.h>

static uchar key[32] = "0123456789abcdef0123456789abcde";

static int
alarmed(void*, char *s)
{
	return strstr(s, "alarm") != nil || strstr(s, "write on closed pipe") != nil;
}

static void
nettls(void)
{
	if(access("/net/tls/clone", 0) < 0)
		bind("#a", "/net", MAFTER);
	atnotify(alarmed, 1);
}

static TLSconn*
newconn(char *id, uchar *psk, int n)
{
	TLSconn *c;

	c = mallocz(sizeof *c, 1);
	REQUIRE(c != nil, "malloc: %r");
	c->pskID = id;
	c->psk = psk;
	c->psklen = n;
	return c;
}

/* the server echoes, in a child; its exit status says how it went */
static void
server(int fd, TLSconn *c)
{
	static uchar buf[20000];
	int n;

	alarm(10*1000);
	fd = tlsServer(fd, c);
	if(fd < 0)
		exits(smprint("server: %r"));
	alarm(0);
	while((n = read(fd, buf, sizeof buf)) > 0)
		if(write(fd, buf, n) != n)
			exits("write");
	exits(nil);
}

static int
start(TLSconn *c)
{
	int p[2];

	nettls();
	REQUIRE(pipe(p) >= 0, "pipe: %r");
	switch(fork()){
	case -1:
		REQUIRE(0, "fork: %r");
	case 0:
		close(p[0]);
		server(p[1], c);
	}
	close(p[1]);
	return p[0];
}

static int
client(int fd, TLSconn *c)
{
	int d;

	alarm(10*1000);
	d = tlsClient(fd, c);
	alarm(0);
	if(d < 0)
		close(fd);
	return d;
}

static void
serverok(int ok, char *what)
{
	Waitmsg *w;

	w = wait();
	REQUIRE(w != nil, "wait: %r");
	CHECK((w->msg[0] == 0) == ok, "%s: the server's end: '%s'", what, w->msg);
	free(w);
}

static int
echoes(int fd, int size)
{
	static uchar out[20000], in[20000];
	int i;

	for(i = 0; i < size; i++)
		out[i] = i*7 + size;
	if(write(fd, out, size) != size || readn(fd, in, size) != size)
		return 0;
	return memcmp(in, out, size) == 0;
}

static void
psk(void)
{
	TLSconn *c;
	char buf[64];
	int fd, i;

	/* some times: keys and randoms with leading zeros */
	for(i = 0; i < 10; i++){
		fd = start(newconn("atf", key, sizeof key));
		c = newconn("atf", key, sizeof key);
		fd = client(fd, c);
		REQUIRE(fd >= 0, "tlsClient: %r");
		CHECK(echoes(fd, 1) && echoes(fd, 1000) && echoes(fd, 20000), "echo: %r");
		CHECK(c->cert == nil && c->certlen == 0, "a certificate of %d bytes", c->certlen);
		snprint(buf, sizeof buf, "%s/status", c->dir);
		CHECK(access(buf, 0) >= 0, "dir %s: %r", c->dir);
		close(fd);
		serverok(1, "psk");
	}
}

static void
refuse(char *what, char *id, uchar *k, int n)
{
	int fd;

	fd = start(newconn("atf", key, sizeof key));
	fd = client(fd, newconn(id, k, n));
	CHECK(fd < 0, "%s: the client is content", what);
	if(fd >= 0)
		close(fd);
	serverok(0, what);
}

static void
wrongpsk(void)
{
	uchar k[32];

	memmove(k, key, sizeof k);
	k[31] ^= 1;
	refuse("another key", "atf", k, sizeof k);
	refuse("half the key", "atf", key, 16);
	refuse("another name", "other", key, sizeof key);
	refuse("no key", nil, nil, 0);
}

/* the other side is no TLS */
static void
rubbish(void)
{
	static char *said[] = {
		"HTTP/1.1 400 Bad Request\r\n\r\n",
		"\x16\3\3\0\4\2\0\0\0",			/* a ServerHello of 0 bytes */
		"\x16\3\3\0\4\2\xff\xff\xff",		/* of 16 MB */
		"\x15\3\3\0\2\2\x28",			/* a fatal alert */
		"\x17\3\3\0\4data",
	};
	static int len[] = {28, 9, 9, 7, 9};
	int p[2], i, fd;

	nettls();
	for(i = 0; i < nelem(said); i++){
		REQUIRE(pipe(p) >= 0, "pipe: %r");
		REQUIRE(write(p[1], said[i], len[i]) == len[i], "write: %r");
		if(fork() == 0){
			/* read what it says until it gives up, then the end */
			char buf[1024];

			close(p[0]);
			alarm(1000);
			while(read(p[1], buf, sizeof buf) > 0)
				;
			_exits(nil);
		}
		close(p[1]);
		fd = client(p[0], newconn("atf", key, sizeof key));
		CHECK(fd < 0, "%d: the client is content", i);
		free(wait());
	}
}

/*
 * One between the two changes the last byte of record n (counted over both
 * directions): never may both sides be content, since each finished message
 * covers all before it. *seen: whether there was a record n, and whose.
 */
static int
passrecord(int from, int to, int flip)
{
	static uchar buf[20000];
	int n;

	if(readn(from, buf, 5) != 5)
		return -1;
	n = buf[3]<<8 | buf[4];
	if(n+5 > sizeof buf || readn(from, buf+5, n) != n)
		return -1;
	if(flip)
		buf[5+n-1] ^= 1;
	return write(to, buf, n+5) == n+5 ? buf[0] : -1;
}

static void
middle(int c, int s, int nc, int ns)
{
	int i, fd, to, flip;

	switch(rfork(RFPROC|RFFDG)){
	case -1:
		_exits("fork");
	case 0:
		fd = s; to = c; flip = ns;
		break;
	default:
		fd = c; to = s; flip = nc;
		break;
	}
	for(i = 0; passrecord(fd, to, i == flip) >= 0; i++)
		;
	/* one end is gone: so is the other */
	postnote(PNGROUP, getpid(), "kill");
	_exits(nil);
}

static int
between(int nc, int ns, int *cok, int *sok)
{
	TLSconn *c;
	Waitmsg *w;
	int p[2], q[2], fd, i, pid, spid;

	REQUIRE(pipe(p) >= 0 && pipe(q) >= 0, "pipe: %r");
	pid = rfork(RFPROC|RFFDG|RFNOTEG);
	REQUIRE(pid >= 0, "fork: %r");
	if(pid == 0){
		close(p[0]);
		close(q[0]);
		middle(p[1], q[1], nc, ns);
	}
	close(p[1]);
	close(q[1]);
	spid = fork();
	REQUIRE(spid >= 0, "fork: %r");
	if(spid == 0){
		close(p[0]);
		server(q[0], newconn("atf", key, sizeof key));
	}
	close(q[0]);
	c = newconn("atf", key, sizeof key);
	alarm(5*1000);
	fd = tlsClient(p[0], c);
	*cok = fd >= 0;
	if(fd >= 0){
		/* the server's own state shows in an answer */
		*sok = echoes(fd, 10);
		close(fd);
	}else{
		*sok = 0;
		close(p[0]);
	}
	alarm(0);
	for(i = 0; i < 2; i++){
		w = wait();
		REQUIRE(w != nil, "wait: %r");
		if(w->pid == spid && fd < 0)
			*sok = w->msg[0] == 0;
		free(w);
	}
	return *cok && *sok;
}

static void
inthemiddle(void)
{
	int i, c, s;

	nettls();
	CHECK(between(-1, -1, &c, &s), "nothing changed: client %d server %d", c, s);
	/* the client's records: hello, key exchange, change cipher, finished */
	for(i = 0; i < 4; i++){
		CHECK(!between(i, -1, &c, &s), "record %d of the client changed, and nobody saw it", i);
		CHECK(!c, "record %d of the client changed: the client is content", i);
	}
	/* hello, (key exchange, hello done), change cipher, finished */
	for(i = 0; i < 4; i++)
		CHECK(!between(-1, i, &c, &s), "record %d of the server changed, and nobody saw it", i);
}

static void
x509(void)
{
	RSApriv *priv, *other;
	RSApub *pub;
	uchar *cert, d[SHA2_256dlen];
	ulong valid[2];
	char name[256], *e;
	int n, i;

	priv = rsagen(1024, 17, 0);
	other = rsagen(1024, 17, 0);
	REQUIRE(priv != nil && other != nil, "rsagen: %r");
	valid[0] = time(0);
	valid[1] = valid[0] + 24*3600;
	cert = X509rsagen(priv, "C=NZ O=atf CN=test.example", valid, &n);
	REQUIRE(cert != nil && n > 0, "X509rsagen: %r");
	memset(name, 0, sizeof name);
	pub = X509toRSApub(cert, n, name, sizeof name);
	REQUIRE(pub != nil, "X509toRSApub: %r");
	CHECK(mpcmp(pub->n, priv->pub.n) == 0 && mpcmp(pub->ek, priv->pub.ek) == 0, "another key");
	CHECK(strstr(name, "test.example") != nil, "the name %s", name);
	e = X509rsaverify(cert, n, pub);
	CHECK(e == nil, "its signature: %s", e);
	CHECK(X509rsaverify(cert, n, &other->pub) != nil, "signed by another key too");
	CHECK(X509digestSPKI(cert, n, sha2_256, d) >= 0, "X509digestSPKI: %r");
	for(i = 40; i < n; i += 37){
		cert[i] ^= 4;
		CHECK(X509rsaverify(cert, n, &priv->pub) != nil, "byte %d of %d changed, and it verifies", i, n);
		cert[i] ^= 4;
	}
	for(i = 0; i < n; i += 13)
		CHECK(X509toRSApub(cert, i, nil, 0) == nil, "a certificate of %d bytes of %d", i, n);
}

static Atfcase cases[] = {
	{"psk", "a pre-shared key", psk, 120},
	{"wrongpsk", "another key, another name, none", wrongpsk, 60},
	{"rubbish", "a server that is none", rubbish, 60},
	{"middle", "one between them changes records", inthemiddle, 120},
	{"x509", "certificates: make, read, verify", x509, 120},
	{nil},
};

void
main(int argc, char **argv)
{
	fmtinstall('H', encodefmt);
	atfmain(argc, argv, cases);
}
