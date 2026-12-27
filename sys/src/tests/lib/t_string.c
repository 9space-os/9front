/* libString (string(2)) */
#include <u.h>
#include <libc.h>
#include <bio.h>
#include <String.h>
#include <atf.h>

static void
file(char *name, char *s)
{
	int fd, n;

	n = strlen(s);
	fd = create(name, OWRITE, 0666);
	REQUIRE(fd >= 0 && write(fd, s, n) == n, "%s: %r", name);
	close(fd);
}

static void
is(String *s, char *want)
{
	CHECK(strcmp(s_to_c(s), want) == 0 && s_len(s) == strlen(want), "'%s' (%d), not '%s'",
		s_to_c(s), (int)s_len(s), want);
}

static void
append(void)
{
	String *s;
	int i;

	s = s_new();
	is(s, "");
	s_append(s, "one");
	s_nappend(s, " two three", 4);
	s_nappend(s, "\0x", 2);
	is(s, "one two");
	s_putc(s, '!');
	s_terminate(s);
	is(s, "one two!");
	s_reset(s);
	is(s, "");
	s_memappend(s, "a\0b", 3);
	CHECK(s_len(s) == 3 && memcmp(s_to_c(s), "a\0b", 4) == 0, "s_memappend");
	s_reset(s);
	for(i = 0; i < 10000; i++)
		s_putc(s, 'a'+i%26);
	s_terminate(s);
	CHECK(s_len(s) == 10000 && strlen(s_to_c(s)) == 10000 && s_to_c(s)[9999] == 'a'+9999%26, "10000 letters");
	s_free(s);
	s = s_append(nil, "from nil");
	is(s, "from nil");
	s_restart(s);
	CHECK(strcmp(s_to_c(s), "from nil") == 0 && s_len(s) == 0, "s_restart");
	s_free(s);
	s_free(nil);
	/* exactly the first allocation */
	s = s_new();
	for(i = 0; i < 127; i++)
		s_putc(s, 'x');
	s_terminate(s);
	s_append(s, "y");
	CHECK(s_len(s) == 128 && strlen(s_to_c(s)) == 128, "at the allocation's end");
	s_free(s);
}

static void
copies(void)
{
	String *s, *t, *u;
	char a[8];

	s = s_copy("Hello, World");
	is(s, "Hello, World");
	t = s_clone(s);
	s_append(t, "!");
	is(s, "Hello, World");
	is(t, "Hello, World!");
	s_tolower(t);
	is(t, "hello, world!");
	s_free(t);

	t = s_incref(s);
	CHECK(t == s, "s_incref is another string");
	u = s_unique(t);
	CHECK(u != s && strcmp(s_to_c(u), s_to_c(s)) == 0, "s_unique of a shared string");
	CHECK(s_unique(u) == u, "s_unique of one's own");
	s_append(u, "?");
	is(s, "Hello, World");
	s_free(u);
	s_free(s);

	strcpy(a, "abc");
	s = s_array(a, sizeof a);
	CHECK(s_to_c(s) == a, "s_array copied");
	s_free(s);
	CHECK(strcmp(a, "abc") == 0, "s_free of an array");
}

static void
parse(void)
{
	String *s, *t;
	int i;
	static char *want[] = {"plain", "single 'quoted", "double \"quoted", "a'b", "", "last"};

	s = s_copy("plain  \t'single 'quoted");
	s_free(s);
	s = s_restart(s_copy("plain \t\n\"single 'quoted\" 'double \"quoted' a'b '' last"));
	t = nil;
	for(i = 0; i < nelem(want); i++){
		t = s_parse(s, s_reset(t));
		REQUIRE(t != nil, "token %d is missing", i);
		is(t, want[i]);
	}
	CHECK(s_parse(s, t) == nil, "a token after the last");
	s_free(s);
	s_free(t);
}

static void
bio(void)
{
	Biobuf *b;
	String *s;
	char *p, *big;
	int i;

	big = malloc(5001);
	memset(big, 'z', 5000);
	big[5000] = 0;
	file("f", "first\n\nno newline");
	b = Bopen("f", OREAD);
	s = s_new();
	p = s_read_line(b, s);
	CHECK(p != nil && strcmp(p, "first\n") == 0, "s_read_line: %s", p);
	p = s_read_line(b, s);
	CHECK(p != nil && strcmp(p, "\n") == 0, "the empty line");
	is(s, "first\n\n");
	Bseek(b, 0, 0);
	s_reset(s);
	CHECK(s_read(b, s, 3) == 3, "s_read of 3");
	is(s, "fir");
	CHECK(s_read(b, s, 1000) == 14, "s_read to the end");
	is(s, "first\n\nno newline");
	CHECK(s_read(b, s, 10) == 0, "s_read at the end");
	Bterm(b);

	file("f", big);
	b = Bopen("f", OREAD);
	s_reset(s);
	i = s_read(b, s, 100000);
	CHECK(i == 5000, "s_read of 5000: %d", i);
	is(s, big);
	Bterm(b);

	file("f", "# a comment\n  \t lead\n\njoi\\\nned\nback\\slash\nend");
	b = Bopen("f", OREAD);
	s_reset(s);
	p = s_getline(b, s);
	CHECK(p != nil && strcmp(p, "lead") == 0, "s_getline: %s", p);
	p = s_getline(b, s_reset(s));
	CHECK(p != nil && strcmp(s_to_c(s), "joined") == 0, "a continued line: %s", s_to_c(s));
	p = s_getline(b, s_reset(s));
	CHECK(p != nil && strcmp(s_to_c(s), "back\\slash") == 0, "a backslash: %s", s_to_c(s));
	p = s_getline(b, s_reset(s));
	CHECK(p != nil && strcmp(s_to_c(s), "end") == 0, "without a newline: %s", s_to_c(s));
	CHECK(s_getline(b, s_reset(s)) == nil, "after the end");
	Bterm(b);
}

static void
instack(void)
{
	Sinstack *sp;
	String *s;
	char *p;
	int i;
	static char *want[] = {"one", "in a", "in b", "in a too", "two"};

	file("top", "# top\none\n#include a\n\n#include /no/such/file\ntwo\n");
	file("a", "in a\n#include b\nin a too\n");
	file("b", "   in b\n");
	sp = s_allocinstack("top");
	REQUIRE(sp != nil, "top: %r");
	s = s_new();
	for(i = 0; i < nelem(want); i++){
		p = s_rdinstack(sp, s_reset(s));
		CHECK(p != nil && strcmp(p, want[i]) == 0, "%d: '%s', not '%s'", i, p, want[i]);
	}
	CHECK(s_rdinstack(sp, s_reset(s)) == nil, "after the end");
	s_freeinstack(sp);
	CHECK(s_allocinstack("/no/such/file") == nil, "a file that is not there");
}

/* a file that includes itself: an end with a message, not a write past the table */
static void
loop(void)
{
	Sinstack *sp;
	Waitmsg *w;

	file("self", "#include self\n");
	switch(fork()){
	case -1:
		sysfatal("fork: %r");
	case 0:
		sp = s_allocinstack("self");
		s_rdinstack(sp, s_new());
		_exits("it returned");
	}
	w = wait();
	REQUIRE(w != nil, "wait: %r");
	CHECK(strstr(w->msg, "too deep") != nil, "ended with: %s", w->msg);
}

static Atfcase cases[] = {
	{"append", "putc, append, nappend, memappend", append},
	{"copies", "copy, clone, unique, tolower, array", copies},
	{"parse", "tokens and quotes", parse},
	{"bio", "read, read_line, getline", bio},
	{"instack", "#include", instack},
	{"loop", "a file that includes itself", loop},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
