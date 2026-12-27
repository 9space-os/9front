/* libhttpd: requests, headers, replies, chunks */
#include <u.h>
#include <libc.h>
#include <bin.h>
#include <httpd.h>
#include <atf.h>

/* a connection that reads text; its answers go to the file out */
static HConnect*
conn(char *text)
{
	HConnect *c;
	int fd, n;

	hmydomain = "test.example";
	fmtinstall('D', hdatefmt);
	fmtinstall('H', httpfmt);
	fmtinstall('U', hurlfmt);
	n = strlen(text);
	fd = create("in", ORDWR, 0666);
	REQUIRE(fd >= 0 && write(fd, text, n) == n && seek(fd, 0, 0) == 0, "in: %r");
	c = mallocz(sizeof *c, 1);
	c->hpos = c->hstop = c->header;
	c->scheme = "http";
	c->port = "80";
	hinit(&c->hin, fd, Hread);
	fd = create("out", ORDWR, 0666);
	REQUIRE(fd >= 0, "out: %r");
	hinit(&c->hout, fd, Hwrite);
	return c;
}

static char*
answer(HConnect *c)
{
	static char buf[8192];
	int n;

	hflush(&c->hout);
	n = pread(c->hout.fd, buf, sizeof buf-1, 0);
	buf[n < 0 ? 0 : n] = 0;
	return buf;
}

static void
request(void)
{
	HConnect *c;
	HSPairs *p;
	HContent *ct;

	c = conn("GET /dir/%61%20b/../c.html?x=1&name=a%26b+c HTTP/1.1\r\nHost: www.example:8080\r\n"
		"Content-Length: 5\r\nIf-Modified-Since: Sun, 06 Nov 1994 08:49:37 GMT\r\n"
		"Accept: text/html;q=0.5, image/*\r\nConnection: close\r\nCookie: a=b\r\n\r\nhello");
	REQUIRE(hparsereq(c, 0) > 0, "hparsereq: %s", answer(c));
	CHECK(strcmp(c->req.meth, "GET") == 0, "%s", c->req.meth);
	CHECK(strcmp(c->req.uri, "/dir/c.html") == 0, "uri %s", c->req.uri);
	CHECK(c->req.vermaj == 1 && c->req.vermin == 1 && http11(c), "version %d.%d", c->req.vermaj, c->req.vermin);
	p = c->req.searchpairs;
	/* the last one first */
	CHECK(p != nil && strcmp(p->s, "name") == 0 && strcmp(p->t, "a&b c") == 0, "the second: %s", p != nil ? p->t : "");
	p = p != nil ? p->next : nil;
	CHECK(p != nil && strcmp(p->s, "x") == 0 && strcmp(p->t, "1") == 0, "the first pair");
	REQUIRE(hparseheaders(c, 0) > 0, "hparseheaders: %s", answer(c));
	CHECK(c->head.host != nil && strcmp(c->head.host, "www.example:8080") == 0, "host %s", c->head.host);
	CHECK(c->head.contlen == 5, "contlen %lud", c->head.contlen);
	CHECK(c->head.ifmodsince == 784111777, "ifmodsince %lud", c->head.ifmodsince);
	CHECK(c->head.closeit, "closeit");
	for(ct = c->head.oktype; ct != nil; ct = ct->next)
		if(strcmp(ct->generic, "text") == 0)
			break;
	CHECK(ct != nil && strcmp(ct->specific, "html") == 0 && ct->q == 0.5, "accept");
	CHECK(hbodypush(&c->hin, c->head.contlen, nil) != nil, "hbodypush");
	hreqcleanup(c);

	c = conn("GET /old\r\n");
	CHECK(hparsereq(c, 0) > 0 && c->req.vermaj == 0 && c->req.vermin == 9, "http/0.9");
	c = conn("GET http://other.example/path?q HTTP/1.1\r\nHost: x\r\n\r\n");
	CHECK(hparsereq(c, 0) > 0 && strcmp(c->req.uri, "/path") == 0 && strcmp(c->req.urihost, "other.example") == 0,
		"an absolute uri: %s of %s", c->req.uri, c->req.urihost);
}

static void
bad(void)
{
	static struct { char *req, *code; } t[] = {
		"GET / HTTP/2.0\r\n\r\n", " 505 ",
		"GET / HTTP/1.1 more\r\n\r\n", " 400 ",
		"GET / HTTP/1.x\r\n\r\n", " 505 ",
		"POST /\r\n\r\n", " 501 ",
		"\r\n", " 400 ",
	};
	HConnect *c;
	char *s, *big;
	int i;

	for(i = 0; i < nelem(t); i++){
		c = conn(t[i].req);
		CHECK(hparsereq(c, 0) < 0, "taken: %s", t[i].req);
		s = answer(c);
		CHECK(strncmp(s, "HTTP/1.1", 8) == 0 && strstr(s, t[i].code) == s+8, "for %s: %.40s", t[i].req, s);
	}
	/* .. does not leave the root */
	c = conn("GET /../../etc/x%2f..%2f..%2f../y HTTP/1.0\r\n\r\n");
	if(hparsereq(c, 0) > 0)
		CHECK(c->req.uri[0] == '/' && strstr(c->req.uri, "..") == nil, "uri %s", c->req.uri);
	/* a line longer than the buffer */
	big = malloc(100001);
	memset(big, 'a', 100000);
	big[100000] = 0;
	memmove(big, "GET /", 5);
	c = conn(big);
	CHECK(hparsereq(c, 0) < 0, "a line of 100000 bytes was taken");
}

static void
replies(void)
{
	HConnect *c;
	char *s;

	c = conn("GET /x HTTP/1.1\r\nHost: h\r\n\r\n");
	hparsereq(c, 0);
	hparseheaders(c, 0);
	hokheaders(c);
	hprint(&c->hout, "\r\n");
	s = answer(c);
	CHECK(strncmp(s, "HTTP/1.1 200 OK\r\n", 17) == 0 && strstr(s, "\r\nDate: ") != nil, "%s", s);

	c = conn("GET /x HTTP/1.1\r\nHost: h\r\n\r\n");
	hparsereq(c, 0);
	hparseheaders(c, 0);
	hmoved(c, "/new/<place>");
	s = answer(c);
	CHECK(strstr(s, " 301 ") == s+8 && strstr(s, "\r\nLocation: ") != nil && strstr(s, "/new/") != nil, "%s", s);
	CHECK(strstr(s, "/new/<place>") == nil && strstr(s, "/new/%3cplace%3e") != nil, "< in the page is not escaped: %s", s);

	c = conn("GET /x HTTP/1.1\r\nHost: h\r\n\r\n");
	hparsereq(c, 0);
	hparseheaders(c, 0);
	hfail(c, HNotFound, "/x");
	s = answer(c);
	CHECK(strstr(s, " 404 ") == s+8 && strstr(s, "Content-Length: ") != nil, "%s", s);
}

/* what is written in chunks is read back from chunks */
static void
chunks(void)
{
	Hio h, in, *b;
	int fd, i, n, bad;
	char s[64];
	HFields te;

	fd = create("c", ORDWR, 0666);
	REQUIRE(fd >= 0, "c: %r");
	hinit(&h, fd, Hwrite);
	hxferenc(&h, 1);
	for(i = 0; i < 20000; i++)
		hputc(&h, i*3);
	hxferenc(&h, 0);
	hflush(&h);
	n = pread(fd, s, sizeof s-1, 0);
	REQUIRE(n > 0, "nothing was written");
	s[n] = 0;
	CHECK(strtoul(s, nil, 16) > 0 && strstr(s, "\r\n") != nil, "the first chunk: %.10s", s);
	seek(fd, 0, 0);
	hinit(&in, fd, Hread);
	memset(&te, 0, sizeof te);
	te.s = "chunked";
	b = hbodypush(&in, ~0U, &te);
	REQUIRE(b != nil, "hbodypush");
	bad = 0;
	for(i = 0; i < 20000; i++)
		if(hgetc(b) != (i*3 & 0xff))
			bad++;
	CHECK(bad == 0, "%d of 20000 bytes", bad);
	CHECK(hgetc(b) < 0, "more after the last chunk");
}

static void
format(void)
{
	char s[100], *t;
	HConnect *c;

	c = conn("");
	snprint(s, sizeof s, "%D", 784111777L);
	CHECK(strcmp(s, "Sun, 06 Nov 1994 08:49:37 GMT") == 0, "%s", s);
	CHECK(hdate2sec("Sun, 06 Nov 1994 08:49:37 GMT") == 784111777, "RFC 1123: %lud", hdate2sec("Sun, 06 Nov 1994 08:49:37 GMT"));
	CHECK(hdate2sec("Sunday, 06-Nov-94 08:49:37 GMT") == 784111777, "RFC 850: %lud", hdate2sec("Sunday, 06-Nov-94 08:49:37 GMT"));
	CHECK(hdate2sec("Sun Nov  6 08:49:37 1994") == 784111777, "asctime: %lud", hdate2sec("Sun Nov  6 08:49:37 1994"));
	CHECK(hdate2sec("nonsense") == 0, "nonsense: %lud", hdate2sec("nonsense"));
	snprint(s, sizeof s, "%H", "a<b>&\"c");
	CHECK(strcmp(s, "a&lt;b&gt;&amp;&quot;c") == 0, "%%H: %s", s);
	snprint(s, sizeof s, "%U", "a b%ä");
	t = hurlunesc(c, s);
	CHECK(strcmp(t, "a b%ä") == 0 && strchr(s, ' ') == nil, "%%U: %s, back %s", s, t);
	t = hstrdup(c, "MiXed");
	CHECK(strcmp(hlower(t), "mixed") == 0, "hlower");
	t = httpunesc(c, hstrdup(c, "a&lt;b&amp;c"));
	CHECK(strcmp(t, "a<b&c") == 0, "httpunesc: %s", t);
}

static Atfcase cases[] = {
	{"request", "hparsereq, hparseheaders", request},
	{"bad", "requests that are refused", bad},
	{"replies", "ok, moved, fail", replies},
	{"chunks", "chunked transfer", chunks},
	{"format", "dates, html, urls", format},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
