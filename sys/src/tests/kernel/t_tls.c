/*
 * tls(3), the record layer: against records made by other code (tlsvec.py),
 * against itself with each algorithm, and with records changed on their way;
 * pushtls(2)
 */
#include <u.h>
#include <libc.h>
#include <mp.h>
#include <libsec.h>
#include <atf.h>

typedef struct Vec Vec;
struct Vec
{
	int	vers;
	char	*hash;
	char	*enc;
	char	*secret;	/* base 64 */
	char	*rec;		/* change cipher spec, "finished", two of data */
};
#include "tlsvec.h"

typedef struct Tls Tls;
struct Tls
{
	int	ctl;
	int	hand;
	int	data;
	char	dir[40];
};

enum
{
	RCipher	= 20,
	RAlert	= 21,
	RData	= 23,
	Hdr	= 5,
	Max	= 1<<14,
};

static char fin[] = "\x14\0\0\x0c" "finished 012";	/* 16 bytes */
static char hello[] = "hello, tls";

/* a close notify to an end that is gone */
static int
closedpipe(void*, char *s)
{
	return strstr(s, "write on closed pipe") != nil;
}

static void
newtls(Tls *t)
{
	char buf[64];
	int n;

	if(access("/net/tls/clone", 0) < 0)
		bind("#a", "/net", MAFTER);
	t->ctl = open("/net/tls/clone", ORDWR);
	REQUIRE(t->ctl >= 0, "/net/tls/clone: %r");
	n = read(t->ctl, buf, 20);
	REQUIRE(n > 0, "read of ctl: %r");
	buf[n] = 0;
	snprint(t->dir, sizeof t->dir, "/net/tls/%s", buf);
	snprint(buf, sizeof buf, "%s/hand", t->dir);
	t->hand = open(buf, ORDWR);
	REQUIRE(t->hand >= 0, "%s: %r", buf);
	snprint(buf, sizeof buf, "%s/data", t->dir);
	t->data = open(buf, ORDWR);
	REQUIRE(t->data >= 0, "%s: %r", buf);
}

static void
closetls(Tls *t)
{
	close(t->hand);
	close(t->ctl);
	close(t->data);
}

/* the value behind "tag: " in status or stats */
static char*
field(Tls *t, char *file, char *tag)
{
	static char buf[1024];
	char *p, *e;
	int fd, n;

	snprint(buf, sizeof buf, "%s/%s", t->dir, file);
	fd = open(buf, OREAD);
	REQUIRE(fd >= 0, "%s: %r", buf);
	n = read(fd, buf, sizeof buf-1);
	close(fd);
	buf[n < 0 ? 0 : n] = 0;
	for(p = buf; p != nil && *p; p = e){
		e = strchr(p, '\n');
		if(e != nil)
			*e++ = 0;
		n = strlen(tag);
		if(strncmp(p, tag, n) == 0 && p[n] == ':')
			return p+n+2;
	}
	return "none";
}

static int
command(Tls *t, char *fmt, ...)
{
	char buf[1024];
	va_list arg;
	int n;

	va_start(arg, fmt);
	n = vsnprint(buf, sizeof buf, fmt, arg);
	va_end(arg);
	return write(t->ctl, buf, n);
}

/* up to changecipher; what comes in is still plain */
static void
setup(Tls *t, int fd, int vers, char *hash, char *enc, int isclient, char *secret)
{
	newtls(t);
	REQUIRE(command(t, "fd %d %#x", fd, vers) > 0, "fd: %r");
	REQUIRE(command(t, "version %#x", vers) > 0, "version: %r");
	REQUIRE(command(t, "secret %s %s %d %s", hash, enc, isclient, secret) > 0, "secret %s %s: %r", hash, enc);
	REQUIRE(command(t, "changecipher") > 0, "changecipher: %r");
}

static void
opened(Tls *t)
{
	uchar buf[64];
	int n;

	n = read(t->hand, buf, sizeof buf);
	REQUIRE(n == 16 && memcmp(buf, fin, 16) == 0, "%s: the finished message: %d %r", t->dir, n);
	REQUIRE(command(t, "opened") > 0, "opened: %r");
}

static int
reclen(uchar *p)
{
	return Hdr + (p[3]<<8 | p[4]);
}

/* the device as the server of v's records; *recs is behind the finished message */
static int
server(Tls *t, Vec *v, uchar **recs, int *nrec)
{
	static uchar buf[4096];
	int p[2], n, m;

	REQUIRE(pipe(p) >= 0, "pipe: %r");
	n = dec64(buf, sizeof buf, v->rec, strlen(v->rec));
	REQUIRE(n > 0, "dec64");
	setup(t, p[1], v->vers, v->hash, v->enc, 0, v->secret);
	close(p[1]);
	m = reclen(buf);
	m += reclen(buf+m);
	REQUIRE(write(p[0], buf, m) == m, "write: %r");
	opened(t);
	*recs = buf+m;
	*nrec = n-m;
	return p[0];
}

static void
reference(void)
{
	uchar buf[1024], *rec;
	Vec *v;
	Tls t;
	int fd, n, i;

	for(v = vecs; v < vecs+nelem(vecs); v++){
		print("%#x %s %s\n", v->vers, v->hash, v->enc);
		fd = server(&t, v, &rec, &n);
		REQUIRE(write(fd, rec, n) == n, "write: %r");
		n = read(t.data, buf, sizeof buf);
		CHECK(n == 10 && memcmp(buf, hello, 10) == 0, "%#x %s %s: %d %r", v->vers, v->hash, v->enc, n);
		n = read(t.data, buf, sizeof buf);
		CHECK(n == 768, "%#x %s %s: %d %r", v->vers, v->hash, v->enc, n);
		for(i = 0; i < n && buf[i] == (i & 0xff); i++)
			;
		CHECK(i == n, "%#x %s %s: byte %d", v->vers, v->hash, v->enc, i);
		CHECK(strcmp(field(&t, "status", "EncIn"), v->enc) == 0, "EncIn: %s", field(&t, "status", "EncIn"));
		CHECK(strcmp(field(&t, "status", "HashOut"), v->hash) == 0, "HashOut: %s", field(&t, "status", "HashOut"));
		closetls(&t);
		close(fd);
	}
}

static void
fill(uchar *p, long n, int seed)
{
	ulong x;

	for(x = seed; n-- > 0; *p++ = x>>16)
		x = x*1103515245 + 12345;
}

/* two filters on the ends of a pipe */
static void
both(Tls *a, Tls *b, int vers, char *hash, char *enc)
{
	static uchar raw[256];
	char secret[512];
	int p[2];

	fill(raw, sizeof raw, vers);
	enc64(secret, sizeof secret, raw, sizeof raw);
	REQUIRE(pipe(p) >= 0, "pipe: %r");
	setup(a, p[0], vers, hash, enc, 1, secret);
	setup(b, p[1], vers, hash, enc, 0, secret);
	close(p[0]);
	close(p[1]);
	REQUIRE(write(a->hand, fin, 16) == 16, "hand: %r");
	REQUIRE(write(b->hand, fin, 16) == 16, "hand: %r");
	opened(a);
	opened(b);
}

static void
pass(char *what, int from, int to, int size)
{
	static uchar out[40000], in[40000];
	Waitmsg *w;
	int n, m;

	fill(out, size, size);
	/* of its own process: the pipe may not hold it all */
	switch(fork()){
	case -1:
		REQUIRE(0, "fork: %r");
	case 0:
		_exits(write(from, out, size) == size ? nil : "write");
	}
	/* a read gives one record, 16384 bytes at the most */
	for(n = 0; n < size; n += m){
		m = read(to, in+n, sizeof in-n);
		REQUIRE(m > 0, "%s: read at %d of %d: %r", what, n, size);
		CHECK(m == (size-n > Max ? Max : size-n), "%s: a record of %d at %d of %d", what, m, n, size);
	}
	CHECK(n == size && memcmp(in, out, size) == 0, "%s: %d other bytes", what, size);
	w = wait();
	CHECK(w != nil && w->msg[0] == 0, "%s: write of %d", what, size);
	free(w);
}

static void
loop(void)
{
	static struct { int vers; char *hash, *enc; } alg[] = {
		{0x300, "md5", "rc4_128"},
		{0x300, "sha1", "3des_ede_cbc"},
		{0x300, "sha1", "aes_128_cbc"},
		{0x301, "md5", "rc4_128"},
		{0x301, "sha1", "3des_ede_cbc"},
		{0x301, "sha1", "aes_128_cbc"},
		{0x302, "sha1", "aes_256_cbc"},
		{0x302, "sha1", "clear"},
		{0x303, "sha256", "aes_128_cbc"},
		{0x303, "sha256", "aes_256_cbc"},
		{0x303, "clear", "aes_128_gcm_aead"},
		{0x303, "clear", "aes_256_gcm_aead"},
		{0x303, "clear", "ccpoly96_aead"},
		{0x303, "clear", "ccpoly64_aead"},
	};
	static int sizes[] = {1, 15, 16, 17, 1000, Max-1, Max, Max+1, 40000};
	char what[64];
	Tls a, b;
	int i, j;

	for(i = 0; i < nelem(alg); i++){
		snprint(what, sizeof what, "%#x %s %s", alg[i].vers, alg[i].hash, alg[i].enc);
		print("%s\n", what);
		both(&a, &b, alg[i].vers, alg[i].hash, alg[i].enc);
		for(j = 0; j < nelem(sizes); j++){
			pass(what, a.data, b.data, sizes[j]);
			pass(what, b.data, a.data, sizes[j]);
		}
		closetls(&a);
		closetls(&b);
	}
}

/* the raw end sees an alert, encrypted or not */
static int
alerted(int fd)
{
	static uchar buf[Max+2048];
	int n;

	for(;;){
		if(readn(fd, buf, Hdr) != Hdr)
			return 0;
		n = reclen(buf)-Hdr;
		if(readn(fd, buf+Hdr, n) != n)
			return 0;
		if(buf[0] == RAlert)
			return 1;
	}
}

static void
refused(Tls *t, int fd, char *what)
{
	char buf[1024];
	int n;

	n = read(t->data, buf, sizeof buf);
	CHECK(n < 0, "%s: a read of %d", what, n);
	CHECK(strcmp(field(t, "status", "State"), "Errored") == 0, "%s: %s", what, field(t, "status", "State"));
	CHECK(read(t->data, buf, sizeof buf) < 0, "%s: a read after the error", what);
	CHECK(write(t->data, "x", 1) < 0, "%s: a write after the error", what);
	closetls(t);
	CHECK(alerted(fd), "%s: no alert", what);
	close(fd);
}

/* one bit changed: of the type, the first, a middle and the last byte */
static void
tamper(void)
{
	char what[64];
	uchar *rec;
	Vec *v;
	Tls t;
	int fd, n, len, i, at;

	for(v = vecs; v < vecs+nelem(vecs); v++)
		for(i = 0; i < 4; i++){
			fd = server(&t, v, &rec, &n);
			len = reclen(rec);
			switch(i){
			case 0:	at = 0; break;
			case 1:	at = Hdr; break;
			case 2:	at = (Hdr+len)/2; break;
			default: at = len-1; break;
			}
			rec[at] ^= 1;
			snprint(what, sizeof what, "%#x %s %s, byte %d of %d", v->vers, v->hash, v->enc, at, len);
			REQUIRE(write(fd, rec, len) == len, "write: %r");
			refused(&t, fd, what);
		}
}

/* a record left out, and one sent twice */
static void
replay(void)
{
	char what[64], buf[64];
	uchar *rec;
	Vec *v;
	Tls t;
	int fd, n, len;

	for(v = vecs; v < vecs+nelem(vecs); v++){
		fd = server(&t, v, &rec, &n);
		len = reclen(rec);
		snprint(what, sizeof what, "%#x %s %s, left out", v->vers, v->hash, v->enc);
		REQUIRE(write(fd, rec+len, n-len) == n-len, "write: %r");
		refused(&t, fd, what);

		fd = server(&t, v, &rec, &n);
		snprint(what, sizeof what, "%#x %s %s, twice", v->vers, v->hash, v->enc);
		REQUIRE(write(fd, rec, len) == len && write(fd, rec, len) == len, "write: %r");
		CHECK(read(t.data, buf, sizeof buf) == 10, "%s: the first: %r", what);
		refused(&t, fd, what);
	}
}

/* headers no record may have */
static void
badrecord(void)
{
	static uchar bad[][Hdr+3] = {
		{RData, 3, 3, 0xff, 0xff, 1, 2, 3},	/* too long */
		{RData, 3, 3, 0, 0, 1, 2, 3},		/* no bytes, not even a MAC */
		{RData, 3, 1, 0, 3, 1, 2, 3},		/* another version */
		{RData, 3, 3, 0, 3, 1, 2, 3},		/* shorter than its MAC */
		{99, 3, 3, 0, 3, 1, 2, 3},
		{RData, 9, 9, 0, 3, 1, 2, 3},
	};
	char what[64];
	uchar *rec;
	Vec *v;
	Tls t;
	int fd, n, i;

	for(v = vecs; v < vecs+nelem(vecs); v++){
		if(v->vers != 0x303)
			continue;
		for(i = 0; i < nelem(bad); i++){
			fd = server(&t, v, &rec, &n);
			snprint(what, sizeof what, "%s, record %d", v->enc, i);
			REQUIRE(write(fd, bad[i], sizeof bad[i]) == sizeof bad[i], "write: %r");
			refused(&t, fd, what);
		}
	}
}

/* the order of the commands, and what they do not take */
static void
commands(void)
{
	static uchar early[] = {RData, 3, 3, 0, 3, 1, 2, 3};
	char buf[64], *s;
	int p[2], n;
	Tls t;

	s = "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA";
	REQUIRE(pipe(p) >= 0, "pipe: %r");
	newtls(&t);
	CHECK(strcmp(field(&t, "status", "State"), "none") != 0, "status has no State");
	CHECK(command(&t, "version 0x303") < 0, "version before fd");
	CHECK(command(&t, "secret clear aes_128_gcm_aead 1 %s", s) < 0, "secret before fd");
	CHECK(command(&t, "changecipher") < 0, "changecipher before all");
	CHECK(command(&t, "opened") < 0, "opened before all");
	CHECK(write(t.data, "x", 1) < 0, "data before all");
	CHECK(command(&t, "fd 99 0x303") < 0, "an fd that is not open");
	CHECK(command(&t, "fd %d 0x200", p[0]) < 0, "SSL 2");
	REQUIRE(command(&t, "fd %d 0x303", p[0]) > 0, "fd: %r");
	CHECK(command(&t, "fd %d 0x303", p[0]) < 0, "fd twice");
	CHECK(strcmp(field(&t, "status", "State"), "Handshaking") == 0, "State %s", field(&t, "status", "State"));
	CHECK(command(&t, "secret clear aes_128_gcm_aead 1 %s", s) < 0, "secret before version");
	REQUIRE(command(&t, "version 0x303") > 0, "version: %r");
	CHECK(command(&t, "version 0x303") < 0, "version twice");
	CHECK(strcmp(field(&t, "status", "Version"), "0x303") == 0, "Version %s", field(&t, "status", "Version"));
	CHECK(command(&t, "secret clear none 1 %s", s) < 0, "an unknown cipher");
	CHECK(command(&t, "secret none aes_128_cbc 1 %s", s) < 0, "an unknown hash");
	CHECK(command(&t, "secret clear aes_128_gcm_aead 1 AAAA") < 0, "3 bytes of secrets");
	CHECK(command(&t, "changecipher") < 0, "changecipher without a secret");
	CHECK(command(&t, "rubbish") < 0, "a rubbish command");
	CHECK(command(&t, "secret clear aes_128_gcm_aead 1 %s", s) > 0, "secret: %r");
	CHECK(strcmp(field(&t, "status", "NewEncOut"), "aes_128_gcm_aead") == 0, "NewEncOut %s", field(&t, "status", "NewEncOut"));
	CHECK(command(&t, "opened") < 0, "opened before changecipher");
	CHECK(command(&t, "changecipher") > 0, "changecipher: %r");
	CHECK(command(&t, "changecipher") < 0, "changecipher without a new secret");
	CHECK(write(t.data, "x", 1) < 0, "data before opened");
	n = read(p[1], buf, sizeof buf);
	CHECK(n == 6 && memcmp(buf, "\x14\3\3\0\1\1", 6) == 0, "the change cipher spec: %d bytes %.*H", n, n, buf);
	/* data that comes before it is an error, not for the reader */
	REQUIRE(write(p[1], early, sizeof early) == sizeof early, "write: %r");
	CHECK(read(t.hand, buf, sizeof buf) < 0, "early data went to hand");
	CHECK(strcmp(field(&t, "status", "State"), "Errored") == 0, "State %s", field(&t, "status", "State"));
}

static void
closing(void)
{
	char buf[64], e[ERRMAX];
	Tls a, b;

	/* close notify; what was sent before it is read */
	both(&a, &b, 0x303, "clear", "aes_128_gcm_aead");
	REQUIRE(write(a.data, "last", 4) == 4, "write: %r");
	CHECK(command(&a, "alert 0") > 0, "alert: %r");
	CHECK(write(a.data, "x", 1) < 0, "a write after the close notify");
	CHECK(read(b.data, buf, sizeof buf) == 4 && memcmp(buf, "last", 4) == 0, "the last bytes: %r");
	CHECK(read(b.data, buf, sizeof buf) < 0, "bytes after the end");
	rerrstr(e, sizeof e);
	CHECK(strstr(e, "hungup") != nil, "the error is %s", e);
	CHECK(strcmp(field(&b, "status", "State"), "RemoteClosed") == 0, "State %s", field(&b, "status", "State"));
	CHECK(strcmp(field(&a, "status", "State"), "LocalClosed") == 0, "State %s", field(&a, "status", "State"));
	closetls(&a);
	closetls(&b);

	/* the last close says it too: the reader tells an end from a cut */
	both(&a, &b, 0x303, "clear", "ccpoly96_aead");
	closetls(&a);
	CHECK(read(b.data, buf, sizeof buf) < 0, "bytes after the end");
	CHECK(strcmp(field(&b, "status", "State"), "RemoteClosed") == 0, "State %s", field(&b, "status", "State"));
	closetls(&b);

	/* a fatal one */
	both(&a, &b, 0x303, "sha256", "aes_128_cbc");
	CHECK(command(&a, "alert 40") > 0, "alert 40: %r");
	CHECK(write(a.data, "x", 1) < 0, "a write after a fatal alert");
	CHECK(read(b.data, buf, sizeof buf) < 0, "a read after a fatal alert");
	rerrstr(e, sizeof e);
	CHECK(strcmp(e, "tls error") == 0, "the error is %s", e);
	CHECK(read(b.hand, buf, sizeof buf) < 0, "a read of hand");
	rerrstr(e, sizeof e);
	CHECK(strstr(e, "negotiate") != nil, "hand's error is %s", e);
	CHECK(strcmp(field(&b, "status", "State"), "Errored") == 0, "State %s", field(&b, "status", "State"));
}

static void
stats(void)
{
	char buf[1024];
	Tls a, b;
	int i;

	both(&a, &b, 0x303, "clear", "aes_256_gcm_aead");
	memset(buf, 0, sizeof buf);
	for(i = 0; i < 10; i++){
		CHECK(write(a.data, buf, 1000) == 1000, "write: %r");
		CHECK(read(b.data, buf, sizeof buf) == 1000, "read: %r");
	}
	CHECK(write(b.data, buf, 7) == 7 && read(a.data, buf, sizeof buf) == 7, "back: %r");
	CHECK(atoi(field(&a, "stats", "DataOut")) == 10000, "DataOut %s", field(&a, "stats", "DataOut"));
	CHECK(atoi(field(&b, "stats", "DataIn")) == 10000, "DataIn %s", field(&b, "stats", "DataIn"));
	CHECK(atoi(field(&a, "stats", "DataIn")) == 7, "DataIn %s", field(&a, "stats", "DataIn"));
	CHECK(atoi(field(&a, "stats", "HandOut")) == 16, "HandOut %s", field(&a, "stats", "HandOut"));
	CHECK(atoi(field(&a, "stats", "HandIn")) == 16, "HandIn %s", field(&a, "stats", "HandIn"));
	/* a read smaller than the record leaves the rest */
	CHECK(write(a.data, "abcdef", 6) == 6, "write: %r");
	CHECK(read(b.data, buf, 2) == 2 && memcmp(buf, "ab", 2) == 0, "two bytes: %r");
	CHECK(read(b.data, buf, 100) == 4 && memcmp(buf, "cdef", 4) == 0, "the rest: %r");
}

static void
algs(void)
{
	static char *enc[] = {"clear", "rc4_128", "3des_ede_cbc", "aes_128_cbc", "aes_256_cbc",
		"ccpoly64_aead", "ccpoly96_aead", "aes_128_gcm_aead", "aes_256_gcm_aead"};
	static char *hash[] = {"clear", "md5", "sha1", "sha256"};
	char buf[512], *f[32];
	int fd, n, i, j;
	Tls t;

	newtls(&t);
	fd = open("/net/tls/encalgs", OREAD);
	REQUIRE(fd >= 0, "encalgs: %r");
	n = read(fd, buf, sizeof buf-1);
	REQUIRE(n > 0, "encalgs: %r");
	buf[n] = 0;
	n = tokenize(buf, f, nelem(f));
	for(i = 0; i < nelem(enc); i++){
		for(j = 0; j < n && strcmp(f[j], enc[i]) != 0; j++)
			;
		CHECK(j < n, "encalgs has no %s", enc[i]);
	}
	fd = open("/net/tls/hashalgs", OREAD);
	REQUIRE(fd >= 0, "hashalgs: %r");
	n = read(fd, buf, sizeof buf-1);
	REQUIRE(n > 0, "hashalgs: %r");
	buf[n] = 0;
	n = tokenize(buf, f, nelem(f));
	for(i = 0; i < nelem(hash); i++){
		for(j = 0; j < n && strcmp(f[j], hash[i]) != 0; j++)
			;
		CHECK(j < n, "hashalgs has no %s", hash[i]);
	}
}

/* pushtls(2) at both ends of a pipe, the client in a child */
static int
push(char *hash, char *enc, char *csecret, char *ssecret, char *dir)
{
	int p[2], fd, n;
	char buf[64];

	if(access("/net/tls/clone", 0) < 0)
		bind("#a", "/net", MAFTER);
	REQUIRE(pipe(p) >= 0, "pipe: %r");
	switch(fork()){
	case -1:
		REQUIRE(0, "fork: %r");
	case 0:
		close(p[1]);
		fd = pushtls(p[0], hash, enc, 1, csecret, nil);
		if(fd < 0)
			exits("pushtls");
		while((n = read(fd, buf, sizeof buf)) > 0)
			write(fd, buf, n);
		exits(nil);
	}
	close(p[0]);
	fd = pushtls(p[1], hash, enc, 0, ssecret, dir);
	if(fd < 0)
		close(p[1]);
	return fd;
}

static void
tpush(void)
{
	uchar raw[144];
	char s1[256], s2[256], dir[40], buf[64];
	Waitmsg *w;
	int fd;

	fill(raw, sizeof raw, 1);
	enc64(s1, sizeof s1, raw, sizeof raw);
	fd = push("sha1", "rc4_128", s1, s1, dir);
	REQUIRE(fd >= 0, "pushtls: %r");
	CHECK(strncmp(dir, "/net/tls/", 9) == 0 && access(dir, 0) >= 0, "dir %s: %r", dir);
	CHECK(write(fd, "echo", 4) == 4 && read(fd, buf, sizeof buf) == 4 && memcmp(buf, "echo", 4) == 0, "echo: %r");
	close(fd);
	w = wait();
	CHECK(w != nil && w->msg[0] == 0, "the client: %s", w ? w->msg : "none");

	fd = push("sha1", "aes_256_cbc", s1, s1, nil);
	REQUIRE(fd >= 0, "without dir: %r");
	close(fd);
	free(wait());

	/* other secrets at the ends */
	raw[3] ^= 1;
	enc64(s2, sizeof s2, raw, sizeof raw);
	fd = push("sha1", "aes_128_cbc", s1, s2, nil);
	CHECK(fd < 0, "the secrets differ, and it is open");
	w = wait();
	CHECK(w != nil && w->msg[0] != 0, "the client did not see it");
	fd = push("sha1", "aes_128_cbc", "AAAA", "AAAA", nil);
	CHECK(fd < 0, "a secret of 3 bytes");
	free(wait());
}

static Atfcase cases[] = {
	{"reference", "records made by OpenSSL", reference},
	{"loop", "each algorithm both ways, 1 to 40000 bytes", loop, 60},
	{"tamper", "one bit changed", tamper, 60},
	{"replay", "records left out or sent twice", replay, 60},
	{"badrecord", "impossible headers", badrecord, 60},
	{"commands", "ctl: the order, bad arguments", commands},
	{"closing", "alerts and the end", closing},
	{"stats", "stats, short reads", stats},
	{"algs", "encalgs, hashalgs", algs},
	{"pushtls", "pushtls(2)", tpush, 60},
	{nil},
};

void
main(int argc, char **argv)
{
	fmtinstall('H', encodefmt);
	atnotify(closedpipe, 1);
	atfmain(argc, argv, cases);
}
