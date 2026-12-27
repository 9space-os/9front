/* libjson (json(2)), RFC 8259 */
#include <u.h>
#include <libc.h>
#include <json.h>
#include <atf.h>

static JSON*
ok(char *s)
{
	JSON *j;

	j = jsonparse(s);
	REQUIRE(j != nil, "%s: %r", s);
	return j;
}

static void
values(void)
{
	JSON *j;
	JSONEl *e;

	j = ok(" null ");
	CHECK(j->t == JSONNull, "null: type %d", j->t);
	jsonfree(j);
	j = ok("true");
	CHECK(j->t == JSONBool && j->n == 1, "true");
	jsonfree(j);
	j = ok("false");
	CHECK(j->t == JSONBool && j->n == 0, "false");
	jsonfree(j);
	j = ok("-12.5e2");
	CHECK(j->t == JSONNumber && j->n == -1250, "-12.5e2 is %g", j->n);
	jsonfree(j);
	j = ok("0");
	CHECK(j->t == JSONNumber && j->n == 0, "0");
	CHECK(jsonstr(j) == nil, "jsonstr of a number");
	jsonfree(j);
	j = ok("[]");
	CHECK(j->t == JSONArray && j->first == nil, "[]");
	jsonfree(j);
	j = ok("{ }");
	CHECK(j->t == JSONObject && j->first == nil, "{}");
	jsonfree(j);
	j = ok("[1, [2], {\"a\":3}]");
	REQUIRE(j->t == JSONArray, "an array");
	e = j->first;
	CHECK(e != nil && e->val->n == 1, "the first");
	e = e->next;
	CHECK(e != nil && e->val->t == JSONArray && e->val->first->val->n == 2, "the second");
	e = e->next;
	CHECK(e != nil && e->val->t == JSONObject && e->next == nil, "the third");
	jsonfree(j);
	jsonfree(nil);
}

static void
object(void)
{
	JSON *j, *k;

	j = ok("{\"name\":\"9space\",\"n\":{\"deep\":[true]},\"\":7}");
	k = jsonbyname(j, "name");
	CHECK(k != nil && jsonstr(k) != nil && strcmp(jsonstr(k), "9space") == 0, "name");
	k = jsonbyname(j, "n");
	CHECK(k != nil && jsonbyname(k, "deep") != nil, "n.deep");
	k = jsonbyname(j, "");
	CHECK(k != nil && k->n == 7, "the empty name");
	CHECK(jsonbyname(j, "none") == nil, "a name that is not there");
	CHECK(jsonbyname(jsonbyname(j, "name"), "x") == nil, "a name in a string");
	jsonfree(j);
}

static void
strings(void)
{
	static struct { char *in, *out; } t[] = {
		"\"\"",				"",
		"\"a\\\"b\\\\c\\/d\"",		"a\"b\\c/d",
		"\"\\b\\f\\n\\r\\t\"",		"\b\f\n\r\t",
		"\"\\u00e4\\u20AC\"",		"ä€",
		"\"äöü€\"",			"äöü€",
		"\"\\ud83d\\ude00\"",		"\xf0\x9f\x98\x80",
		"\"x\\ud83d\\ude00y\"",		"x\xf0\x9f\x98\x80y",
	};
	JSON *j;
	int i;

	for(i = 0; i < nelem(t); i++){
		j = jsonparse(t[i].in);
		CHECK(j != nil && j->t == JSONString && strcmp(j->s, t[i].out) == 0, "%s: %s",
			t[i].in, j != nil ? j->s : "refused");
		jsonfree(j);
	}
}

static void
bad(void)
{
	static char *t[] = {
		"", " ", "nul", "truex", "[1", "[1,", "[1,]", "[,1]", "[1 2]", "{", "{\"a\"}", "{\"a\":}",
		"{\"a\":1,}", "{a:1}", "{1:2}", "\"open", "\"new\nline\"", "\"\\x\"", "1 2", "[]]", "}", ":",
		"'a'", "[1}", "{\"a\":1]", "-", "+1", ".5", "\"\\u12g4\"", "\"\\u12\"",
		"\xc4\xb0", "-x", "[-Inf]", "\"\\u004\xc4\xb0\"",
	};
	JSON *j;
	char err[ERRMAX];
	int i;

	for(i = 0; i < nelem(t); i++){
		werrstr("no reason");
		j = jsonparse(t[i]);
		CHECK(j == nil, "taken: %s", t[i]);
		jsonfree(j);
	}
	/* the reason is the parser's own, not what follows it */
	j = jsonparse("[1 2] 3");
	rerrstr(err, sizeof err);
	CHECK(j == nil && strstr(err, "neither comma") != nil, "the error is %s", err);
}

/* what %J writes is read back as the same value */
static int
same(JSON *a, JSON *b)
{
	JSONEl *e, *f;

	if(a == nil || b == nil || a->t != b->t)
		return 0;
	switch(a->t){
	case JSONNull:
		return 1;
	case JSONBool:
	case JSONNumber:
		return a->n == b->n;
	case JSONString:
		return strcmp(a->s, b->s) == 0;
	}
	for(e = a->first, f = b->first; e != nil && f != nil; e = e->next, f = f->next){
		if(a->t == JSONObject && strcmp(e->name, f->name) != 0)
			return 0;
		if(!same(e->val, f->val))
			return 0;
	}
	return e == nil && f == nil;
}

static void
format(void)
{
	static char *t[] = {
		"null", "true", "[]", "{}", "17", "-0.25", "123456789012", "0.1", "1e-9", "1.7976931348623157e308",
		"3.141592653589793", "\"a\\\"b\\\\c\"", "\"\\n\\t\\u0001\"", "\"ä€\"",
		"[1,[2,3],{\"a\":[]}]", "{\"a\":{\"b\":{\"c\":null}},\"d\":\"e\"}", "{\"q\\\"n\\n\":1}",
	};
	JSON *j, *k;
	char *s;
	int i;

	JSONfmtinstall();
	for(i = 0; i < nelem(t); i++){
		j = ok(t[i]);
		s = smprint("%J", j);
		REQUIRE(s != nil, "%s: smprint: %r", t[i]);
		k = jsonparse(s);
		CHECK(same(j, k), "%s came out as %s", t[i], s);
		jsonfree(j);
		jsonfree(k);
		free(s);
	}
}

static void
deep(void)
{
	JSON *j, *k;
	char *s;
	int i, n;

	n = 1000;
	s = malloc(2*n+1);
	memset(s, '[', n);
	memset(s+n, ']', n);
	s[2*n] = 0;
	j = ok(s);
	for(i = 0, k = j; k != nil; i++)
		k = k->first != nil ? k->first->val : nil;
	CHECK(i == n, "%d deep, not %d", i, n);
	jsonfree(j);
	s[2*n-1] = 0;
	CHECK(jsonparse(s) == nil, "one bracket is missing");
}

static Atfcase cases[] = {
	{"values", "each type", values},
	{"object", "jsonbyname", object},
	{"strings", "escapes, surrogates", strings},
	{"bad", "what is no JSON", bad},
	{"format", "%J and back", format},
	{"deep", "1000 arrays", deep},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
