/* libregexp (regexp(2)); more in 9front/t_lib:regexp */
#include <u.h>
#include <libc.h>
#include <regexp.h>
#include <atf.h>

static int nerr;

void
regerror(char *s)
{
	USED(s);
	nerr++;
}

static void
match(void)
{
	/* the match is between [ and ]; none: no match */
	static struct { char *re, *s; } t[] = {
		"abc", "xx[abc]yy",
		"^a", "[a]a",
		"a$", "a[a]",
		"^$", "[]",
		"a*", "[aaa]b",
		"(a|ab)(c|bcd)", "[abcd]",
		"a+b?c", "x[aac]",
		"[a-c]+", "z[abcabc]d",
		"[^a-c]+", "a[xyz]a",
		"[\\]x]+", "a[]x]]b",
		"\\.", "a[.]b",
		".+", "[äöü€]",
		"[ä-ü]+", "a[äöü]b",
		"(ab)*c", "x[ababc]",
		"a.c", "a\nc",
		"abc", "ab",
		"^b", "ab",
	};
	Reprog *p;
	Resub m[4];
	Rune r[64], *q;
	char s[64], *w, *e;
	int i, b, f;

	for(i = 0; i < nelem(t); i++){
		p = regcomp(t[i].re);
		REQUIRE(p != nil, "regcomp %s", t[i].re);
		b = f = -1;
		w = strchr(t[i].s, '[');
		if(w != nil){
			b = w - t[i].s;
			e = strrchr(t[i].s, ']');
			f = e - t[i].s - 1;
			snprint(s, sizeof s, "%.*s%.*s%s", utfnlen(t[i].s, b), t[i].s, utfnlen(w+1, f-b), w+1, e+1);	/* %.*s counts runes */
		}else
			strcpy(s, t[i].s);
		memset(m, 0, sizeof m);
		if(w == nil){
			CHECK(regexec(p, s, m, nelem(m)) == 0, "%s matches %s", t[i].re, s);
		}else{
			CHECK(regexec(p, s, m, nelem(m)) == 1 && m[0].sp == s+b && m[0].ep == s+f,
				"%s in %s: %ld to %ld, not %d to %d", t[i].re, s, m[0].sp != nil ? (long)(m[0].sp-s) : -1, m[0].sp != nil ? (long)(m[0].ep-s) : -1, b, f);
			runesnprint(r, nelem(r), "%s", s);
			memset(m, 0, sizeof m);
			q = r + utfnlen(s, b);
			CHECK(rregexec(p, r, m, nelem(m)) == 1 && m[0].rsp == q && m[0].rep == r+utfnlen(s, f), "%s in %s: rregexec", t[i].re, s);
		}
		free(p);
	}
}

static void
subs(void)
{
	Reprog *p;
	Resub m[4];
	char *s, d[64];

	p = regcomp("([a-z]+)=([0-9]*)(x)?");
	s = "  key=42;";
	memset(m, 0, sizeof m);
	REQUIRE(p != nil && regexec(p, s, m, 4) == 1, "no match");
	regsub("<\\1:\\2:\\3:&:\\\\>", d, sizeof d, m, 4);
	CHECK(strcmp(d, "<key:42::key=42:\\>") == 0, "regsub: %s", d);
	regsub("\\1\\1\\1", d, 6, m, 4);
	CHECK(strcmp(d, "keyke") == 0, "regsub into 6 bytes: %s", d);
	/* between two points */
	memset(m, 0, sizeof m);
	m[0].sp = s+3;
	m[0].ep = s+7;
	CHECK(regexec(p, s, m, 4) == 1 && m[0].sp == s+3 && m[0].ep == s+7, "from 3 to 7");
	free(p);
}

static void
kinds(void)
{
	Reprog *p;
	static char *bad[] = {"(", ")", "[", "a(b", "[-a]", "[a-]", "*", "a|"};
	int i;

	p = regcomplit("a.*[");
	CHECK(p != nil && regexec(p, "xa.*[", nil, 0) == 1 && regexec(p, "axx[", nil, 0) == 0, "regcomplit");
	p = regcompnl("a.c");
	CHECK(p != nil && regexec(p, "a\nc", nil, 0) == 1, "regcompnl");
	p = regcomp("[c-a]");
	CHECK(p != nil && regexec(p, "b", nil, 0) == 1 && regexec(p, "d", nil, 0) == 0, "[c-a] is [a-c]");
	for(i = 0; i < nelem(bad); i++){
		nerr = 0;
		p = regcomp(bad[i]);
		CHECK(p == nil && nerr > 0, "%s was taken", bad[i]);
	}
}

/* no time that doubles with each letter */
static void
hard(void)
{
	Reprog *p;
	char s[5001];

	memset(s, 'a', sizeof s-1);
	s[sizeof s-1] = 0;
	p = regcomp("(a*)*(a|aa)+(a*a*)*b");
	CHECK(p != nil && regexec(p, s, nil, 0) == 0, "no b in it");
	free(p);
}

static Atfcase cases[] = {
	{"match", "matches of text and runes", match},
	{"subs", "regsub, parts, limits", subs},
	{"kinds", "regcomplit, regcompnl, errors", kinds},
	{"hard", "nested stars over 5000 letters", hard, 60},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
