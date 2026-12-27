/* libndb (ndb(2), ndb(6)) on files of its own */
#include <u.h>
#include <libc.h>
#include <bio.h>
#include <ctype.h>
#include <ndb.h>
#include <atf.h>

static char db1[] =
"# a comment\n"
"ipnet=big ip=10.0.0.0\n"
"	dns=dns.big.com\n"
"	smtp=smtp.big.com\n"
"ipnet=dept ip=10.1.1.0 ipmask=255.255.255.0\n"
"	smtp=smtp1.big.com\n"
"ip=10.1.1.4 dom=x.big.com sys=x\n"
"	bootf=/386/9pc\n"
"dom=dns.big.com ip=10.0.0.53\n"
"\n"
"sys=two ip=10.1.1.5 ip=10.1.1.6\n"
"	dom=two.big.com	dom=deux.big.com # behind\n"
"	txt=\"a text with blanks\" empty=\n"
"sys=twin ip=1.1.1.1\n"
"sys=twin ip=2.2.2.2\n"
"sys=twin ip=3.3.3.3\n";
static char db2[] = "sys=other ip=10.9.9.9\nsys=twin ip=4.4.4.4\n";

static void
file(char *name, char *s)
{
	int fd, n;

	n = strlen(s);
	fd = create(name, OWRITE, 0666);
	REQUIRE(fd >= 0 && write(fd, s, n) == n, "%s: %r", name);
	close(fd);
}

static Ndb*
open1(void)
{
	Ndb *db;

	file("db1", db1);
	db = ndbopen("/tmp/db1");
	REQUIRE(db != nil, "ndbopen: %r");
	return db;
}

/* a=b c=d; e=f, with ; between the lines */
static char*
show(Ndbtuple *t)
{
	static char buf[1024];
	char *p;
	Ndbtuple *nt, *first;

	p = buf;
	*p = 0;
	first = t;
	for(nt = t; nt != nil; nt = nt->entry){
		p = seprint(p, buf+sizeof buf, "%s%s=%s", nt == t ? "" : " ", nt->attr, nt->val);
		if(nt->line == first){
			first = nt->entry;
			if(first != nil)
				p = seprint(p, buf+sizeof buf, ";");
		}
	}
	return buf;
}

static void
is(Ndbtuple *t, char *want)
{
	CHECK(strcmp(show(t), want) == 0, "'%s', not '%s'", show(t), want);
}

static void
parse(void)
{
	Ndb *db;
	Ndbtuple *t;
	int n;

	db = open1();
	t = ndbparse(db);
	is(t, "ipnet=big ip=10.0.0.0; dns=dns.big.com; smtp=smtp.big.com");
	ndbfree(t);
	for(n = 1; (t = ndbparse(db)) != nil; n++){
		if(strcmp(t->val, "two") == 0)
			is(t, "sys=two ip=10.1.1.5 ip=10.1.1.6; dom=two.big.com dom=deux.big.com; txt=a text with blanks empty=");
		ndbfree(t);
	}
	CHECK(n == 8, "%d entries", n);
	ndbclose(db);
	CHECK(ndbopen("/no/such/db") == nil, "a database that is not there");
}

static void
twins(Ndb *db, char *want)
{
	Ndbs s;
	Ndbtuple *t;
	char got[128], *p;

	p = got;
	*p = 0;
	for(t = ndbsearch(db, &s, "sys", "twin"); t != nil; t = ndbsnext(&s, "sys", "twin")){
		CHECK(s.t != nil && strcmp(s.t->val, "twin") == 0, "the pair found");
		p = seprint(p, got+sizeof got, "%s ", t->entry->val);
		ndbfree(t);
	}
	CHECK(strcmp(got, want) == 0, "found %s, not %s", got, want);
}

static void
search(void)
{
	Ndb *db, *o;
	Ndbs s;
	Ndbtuple *t;
	char *v;

	db = open1();
	twins(db, "1.1.1.1 2.2.2.2 3.3.3.3 ");
	CHECK(ndbsearch(db, &s, "sys", "none") == nil, "sys=none");
	CHECK(ndbsearch(db, &s, "none", "twin") == nil, "none=twin");
	v = ndbgetvalue(db, &s, "sys", "x", "bootf", &t);
	CHECK(v != nil && strcmp(v, "/386/9pc") == 0, "bootf of x: %s", v);
	CHECK(t != nil, "no entry");
	free(v);
	ndbfree(t);
	CHECK(ndbgetvalue(db, &s, "sys", "x", "none", nil) == nil, "x has no none");
	file("db2", db2);
	o = ndbopen("/tmp/db2");
	db = ndbcat(db, o);
	twins(db, "1.1.1.1 2.2.2.2 3.3.3.3 4.4.4.4 ");
	v = ndbgetvalue(db, &s, "sys", "other", "ip", nil);
	CHECK(v != nil && strcmp(v, "10.9.9.9") == 0, "ip of other: %s", v);
	free(v);
	CHECK(ndbcat(nil, db) == db && ndbcat(db, nil) == db, "ndbcat with nil");
	ndbclose(db);
}

static void
changed(void)
{
	Ndb *db;
	Ndbs s;
	char *v;

	db = open1();
	CHECK(ndbchanged(db) == 0, "changed at once");
	sleep(1100);
	file("db1", "sys=x bootf=new\n");
	CHECK(ndbchanged(db) != 0, "a changed file is not");
	CHECK(ndbreopen(db) == 0, "ndbreopen: %r");
	CHECK(ndbchanged(db) == 0, "changed after ndbreopen");
	v = ndbgetvalue(db, &s, "sys", "x", "bootf", nil);
	CHECK(v != nil && strcmp(v, "new") == 0, "bootf of x: %s", v);
	ndbclose(db);
}

/* with the hash files of ndb/mkhash the same answers */
static void
hash(void)
{
	Ndb *db;
	Ndbs s;
	Waitmsg *w;
	char *v, *big, *p, *e, sys[16], ip[32];
	int i, bad;

	big = malloc(200000);
	p = big;
	e = big+200000;
	for(i = 0; i < 2000; i++)
		p = seprint(p, e, "sys=s%d ip=10.2.%d.%d\n\tdom=s%d.test\n", i, i/250, i%250, i);
	seprint(p, e, "%s", db1);
	file("db1", big);
	if(fork() == 0){
		execl("/bin/ndb/mkhash", "mkhash", "/tmp/db1", "sys", nil);
		exits("exec");
	}
	w = wait();
	REQUIRE(w != nil && w->msg[0] == 0, "mkhash: %s", w->msg);
	REQUIRE(access("/tmp/db1.sys", AREAD) == 0, "db1.sys: %r");
	db = ndbopen("/tmp/db1");
	REQUIRE(db != nil, "ndbopen: %r");
	twins(db, "1.1.1.1 2.2.2.2 3.3.3.3 ");
	bad = 0;
	for(i = 0; i < 2000; i++){
		snprint(sys, sizeof sys, "s%d", i);
		snprint(ip, sizeof ip, "10.2.%d.%d", i/250, i%250);
		v = ndbgetvalue(db, &s, "sys", sys, "ip", nil);
		if(v == nil || strcmp(v, ip) != 0)
			bad++;
		free(v);
	}
	CHECK(bad == 0, "%d of 2000 not found by the hash", bad);
	CHECK(ndbsearch(db, &s, "sys", "s2000") == nil, "s2000");
	ndbclose(db);
	for(i = 0; i < 100; i++)
		if(ndbhash(big+i, 97) >= 97)
			bad++;
	CHECK(bad == 0, "ndbhash past the table");
}

static void
ipinfo(void)
{
	static char *attrs[] = {"bootf", "smtp", "dns", "@dns"};
	Ndb *db;
	Ndbtuple *t, *nt;

	db = open1();
	t = ndbipinfo(db, "dom", "x.big.com", attrs, 3);
	nt = ndbfindattr(t, t, "bootf");
	CHECK(nt != nil && strcmp(nt->val, "/386/9pc") == 0, "bootf: %s", show(t));
	nt = ndbfindattr(t, t, "smtp");
	CHECK(nt != nil && strcmp(nt->val, "smtp1.big.com") == 0, "smtp: %s", show(t));
	nt = ndbfindattr(t, t, "dns");
	CHECK(nt != nil && strcmp(nt->val, "dns.big.com") == 0, "dns: %s", show(t));
	ndbfree(t);
	t = ndbipinfo(db, "ip", "10.1.1.4", attrs+3, 1);
	nt = ndbfindattr(t, t, "dns");
	CHECK(nt != nil && strcmp(nt->val, "10.0.0.53") == 0, "@dns: %s", show(t));
	ndbfree(t);
	t = ndbgetipaddr(db, "two");
	CHECK(t != nil && t->entry != nil && t->entry->entry == nil, "the addresses of two: %s", show(t));
	ndbfree(t);
	t = ndbgetipaddr(db, "two.big.com");
	CHECK(t != nil && strcmp(t->val, "10.1.1.5") == 0, "the addresses of two.big.com: %s", show(t));
	ndbfree(t);
	t = ndbgetipaddr(db, "10.7.7.7");
	is(t, "ip=10.7.7.7");
	ndbfree(t);
	CHECK(ndbgetipaddr(db, "none") == nil, "an address of none");
	ndbclose(db);
}

static Ndbtuple*
tuple(void)
{
	Ndb *db;
	Ndbtuple *t;

	file("t", "a=1 b=2\n\tc=3 d=4\n\te=5\n");
	db = ndbopen("/tmp/t");
	REQUIRE(db != nil, "ndbopen: %r");
	t = ndbparse(db);
	ndbclose(db);
	return t;
}

static void
tuples(void)
{
	Ndbtuple *t, *u;
	char big[200], *s;

	t = tuple();
	is(t, "a=1 b=2; c=3 d=4; e=5");
	u = ndbfindattr(t, t, "d");
	REQUIRE(u != nil, "ndbfindattr");
	CHECK(ndbfindattr(t, u, "a") == t, "around the end");
	CHECK(ndbfindattr(t, t, "z") == nil, "z");
	/* the lines before go behind the others */
	t = ndbreorder(t, u);
	is(t, "d=4 c=3; e=5; a=1 b=2");
	t = ndbdiscard(t, ndbfindattr(t, t, "a"));
	is(t, "d=4 c=3; e=5; b=2");
	t = ndbdiscard(t, t);
	is(t, "c=3; e=5; b=2");
	u = ndbnew("x", "8");
	u = ndbconcatenate(u, ndbnew("y", "9"));
	is(u, "x=8 y=9");
	t = ndbsubstitute(t, ndbfindattr(t, t, "b"), u);
	is(t, "c=3; e=5; x=8 y=9");
	t = ndbconcatenate(t, ndbnew("c", "3"));
	t = ndbconcatenate(t, ndbnew("c", "4"));
	t = ndbdedup(t);
	is(t, "c=3; e=5; x=8 y=9; c=4");
	CHECK(ndbconcatenate(nil, t) == t && ndbconcatenate(t, nil) == t, "ndbconcatenate with nil");
	memset(big, 'v', sizeof big);
	big[199] = 0;
	ndbsetval(t, big, 199);
	CHECK(strcmp(t->val, big) == 0, "a value longer than valbuf");
	ndbsetval(t, "short", 5);
	CHECK(strcmp(t->val, "short") == 0, "a short one again: %s", t->val);
	fmtinstall('$', ndbvalfmt);
	s = smprint("%$ %$", "plain", "two words");
	CHECK(strcmp(s, "plain \"two words\"") == 0, "%%$: %s", s);
	ndbfree(t);
	ndbfree(nil);
}

static void
names(void)
{
	char b[100];

	CHECK(strcmp(ipattr("1.2.3.4"), "ip") == 0, "1.2.3.4: %s", ipattr("1.2.3.4"));
	CHECK(strcmp(ipattr("fe80::1"), "ip") == 0, "fe80::1: %s", ipattr("fe80::1"));
	CHECK(strcmp(ipattr("x.y"), "dom") == 0, "x.y: %s", ipattr("x.y"));
	CHECK(strcmp(ipattr("sys"), "sys") == 0, "sys: %s", ipattr("sys"));
	mkptrname("10.1.2.3", b, sizeof b);
	CHECK(strcmp(b, "3.2.1.10.in-addr.arpa") == 0, "%s", b);
	mkptrname("2001:db8::1", b, sizeof b);
	CHECK(strcmp(b, "1.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.0.8.b.d.0.1.0.0.2.ip6.arpa") == 0, "%s", b);
	mkptrname("3.2.1.10.in-addr.arpa", b, sizeof b);
	CHECK(strcmp(b, "3.2.1.10.in-addr.arpa") == 0, "%s", b);
	mkptrname("what", b, sizeof b);
	CHECK(strcmp(b, "what") == 0, "%s", b);
	mkptrname("10.1.2.3", b, 8);
	CHECK(strcmp(b, "3.2.1.1") == 0, "cut at 8: %s", b);
}

static Atfcase cases[] = {
	{"parse", "entries, lines, quotes, comments", parse},
	{"search", "ndbsearch, ndbsnext, ndbgetvalue, ndbcat", search},
	{"changed", "ndbchanged, ndbreopen", changed},
	{"hash", "hash files", hash, 60, "progs=ndb/mkhash"},
	{"ipinfo", "ndbipinfo, ndbgetipaddr", ipinfo},
	{"tuples", "reorder, discard, substitute, dedup", tuples},
	{"names", "ipattr, mkptrname", names},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
