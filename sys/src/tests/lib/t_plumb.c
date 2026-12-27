/* libplumb (plumb(2), plumb(6)) without a plumber */
#include <u.h>
#include <libc.h>
#include <plumb.h>
#include <atf.h>

static int
eq(char *a, char *b)
{
	if(a == nil || b == nil)
		return a == b;
	return strcmp(a, b) == 0;
}

static void
pack(void)
{
	Plumbmsg m, *r;
	char *s, want[] = "src\nedit\n/tmp\ntext\naddr=3 quoted='it''s = me'\n5\nab\0\nc";
	int n;

	memset(&m, 0, sizeof m);
	m.src = "src";
	m.dst = "edit";
	m.wdir = "/tmp";
	m.type = "text";
	m.attr = plumbunpackattr("addr=3 quoted='it''s = me'");
	m.data = "ab\0\nc";
	m.ndata = 5;
	s = plumbpack(&m, &n);
	REQUIRE(s != nil, "plumbpack: %r");
	CHECK(n == sizeof want-1 && memcmp(s, want, n) == 0, "%d bytes: %.*s", n, n, s);
	r = plumbunpack(s, n);
	REQUIRE(r != nil, "plumbunpack: %r");
	CHECK(eq(r->src, "src") && eq(r->dst, "edit") && eq(r->wdir, "/tmp") && eq(r->type, "text"), "the header");
	CHECK(eq(plumblookup(r->attr, "quoted"), "it's = me"), "quoted: %s", plumblookup(r->attr, "quoted"));
	CHECK(r->ndata == 5 && memcmp(r->data, "ab\0\nc", 6) == 0, "the data");
	plumbfree(r);
	CHECK(plumbunpack(s, n-1) == nil, "a message cut short");
	CHECK(plumbunpack(s, 10) == nil, "a header cut short");
	free(s);

	/* nothing in it */
	memset(&m, 0, sizeof m);
	s = plumbpack(&m, &n);
	REQUIRE(s != nil, "plumbpack of an empty one: %r");
	CHECK(n == 7 && memcmp(s, "\n\n\n\n\n0\n", 7) == 0, "an empty one: %d", n);
	r = plumbunpack(s, n);
	CHECK(r != nil && r->ndata == 0, "an empty one back");
	plumbfree(r);
	CHECK(plumbunpack("\n\n\n\n\n-1\n", 8) == nil, "a negative length");
}

static void
attrs(void)
{
	Plumbattr *a;
	char *s;

	a = plumbunpackattr("one=1 empty= two='2 2'  three=x'y z'");
	CHECK(eq(plumblookup(a, "one"), "1"), "one");
	CHECK(eq(plumblookup(a, "empty"), ""), "empty");
	CHECK(eq(plumblookup(a, "two"), "2 2"), "two: %s", plumblookup(a, "two"));
	CHECK(eq(plumblookup(a, "three"), "xy z"), "three: %s", plumblookup(a, "three"));
	CHECK(plumblookup(a, "four") == nil, "four");
	a = plumbdelattr(a, "one");
	CHECK(plumblookup(a, "one") == nil, "one was deleted");
	a = plumbdelattr(a, "none");
	a = plumbdelattr(a, "three");
	a = plumbaddattr(a, plumbunpackattr("new=n more=m"));
	s = plumbpackattr(a);
	CHECK(eq(s, "empty= two='2 2' new=n more=m"), "%s", s);
	free(s);
	CHECK(plumbunpackattr("") == nil, "attributes of nothing");
	CHECK(plumbpackattr(nil) == nil, "nil");
	a = plumbunpackattr("q=''''''");
	CHECK(eq(plumblookup(a, "q"), "''"), "q: %s", plumblookup(a, "q"));
	s = plumbpackattr(a);
	CHECK(eq(s, "q=''''''"), "%s", s);
}

static void
partial(void)
{
	static char s[] = "a\nb\nc\nd\n\n10\n0123456789";
	Plumbmsg *m;
	int more, n;

	n = sizeof s-1;
	CHECK(plumbunpackpartial(s, n-10, &more) == nil && more == 10, "no data yet: %d", more);
	CHECK(plumbunpackpartial(s, n-3, &more) == nil && more == 3, "three missing: %d", more);
	m = plumbunpackpartial(s, n, &more);
	CHECK(m != nil && more == 0 && m->ndata == 10, "all of it");
	plumbfree(m);
	CHECK(plumbunpackpartial("nonsense", 8, &more) == nil && more == 0, "nonsense: %d", more);
	CHECK(plumbunpackpartial(s, n-1, nil) == nil, "without morep");
}

static void
send(void)
{
	Plumbmsg *m;
	char *big;
	int p[2], i;

	REQUIRE(pipe(p) == 0, "pipe: %r");
	CHECK(plumbsendtext(p[0], "me", "you", "/here", "some text") > 0, "plumbsendtext: %r");
	m = plumbrecv(p[1]);
	REQUIRE(m != nil, "plumbrecv: %r");
	CHECK(eq(m->src, "me") && eq(m->dst, "you") && eq(m->wdir, "/here") && eq(m->type, "text")
		&& m->attr == nil && m->ndata == 9 && eq(m->data, "some text"), "another message");
	plumbfree(m);
	/* longer than plumbrecv's buffer and a pipe's block */
	big = malloc(100001);
	for(i = 0; i < 100000; i++)
		big[i] = 'a' + i%26;
	big[i] = 0;
	if(fork() == 0){
		plumbsendtext(p[0], "me", nil, nil, big);
		_exits(nil);
	}
	close(p[0]);
	m = plumbrecv(p[1]);
	CHECK(m != nil && m->ndata == 100000 && strcmp(m->data, big) == 0, "100000 bytes: %d", m != nil ? m->ndata : -1);
	plumbfree(m);
	CHECK(plumbrecv(p[1]) == nil, "a message at the end");
	waitpid();
	CHECK(plumbopen("/no/such/port", OREAD) < 0, "a port that is not there");
}

static Atfcase cases[] = {
	{"pack", "plumbpack, plumbunpack", pack},
	{"attrs", "attributes", attrs},
	{"partial", "plumbunpackpartial", partial},
	{"send", "plumbsend, plumbrecv over a pipe", send},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
