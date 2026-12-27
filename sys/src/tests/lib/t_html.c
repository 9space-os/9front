/* libhtml (html(2)) */
#include <u.h>
#include <libc.h>
#include <ctype.h>
#include <draw.h>
#include <html.h>
#include <atf.h>

/* what the library asks of its program */
void*
emalloc(ulong n)
{
	void *p;

	p = mallocz(n, 1);
	if(p == nil)
		sysfatal("no memory");
	return p;
}

void*
erealloc(void *p, ulong n)
{
	p = realloc(p, n);
	if(p == nil)
		sysfatal("no memory");
	return p;
}

static Item*
page(char *s, Docinfo **d)
{
	Item *i;

	*d = nil;
	i = parsehtml((uchar*)s, strlen(s), L"http://test.example/dir/page", TextHtml, UTF_8, d);
	REQUIRE(*d != nil, "no document");
	CHECK(validitems(i), "the items are not valid");
	return i;
}

/* the text, | for a forced break */
static char*
text(Item *i)
{
	static char buf[4096];
	char *p;

	p = buf;
	*p = 0;
	for(; i != nil; i = i->next){
		if(i->state & IFbrk && p != buf)
			p = seprint(p, buf+sizeof buf, "|");
		if(i->tag == Itexttag)
			p = seprint(p, buf+sizeof buf, "%S", ((Itext*)i)->s);
	}
	return buf;
}

static void
is(char *html, char *want)
{
	Docinfo *d;
	Item *i;

	i = page(html, &d);
	CHECK(strcmp(text(i), want) == 0, "%s: '%s', not '%s'", html, text(i), want);
	freeitems(i);
	freedocinfo(d);
}

static void
texts(void)
{
	is("plain", "plain");
	is("<p>one</p><p>two</p>", "one|two");
	is("a  lot \n of\tspace", "a lot of space");
	is("one<br>two", "one|two");
	is("&lt;&amp;&gt;&#65;&#x42;&auml;&copy;", "<&>ABä©");
	is("&unknown; & x", "&unknown; & x");
	is("a<!-- hidden <b> -->b", "ab");
	is("<script>var x = '<p>no';</script>text", "text");
	is("<style>p { }</style>text", "text");
	is("<b>bold</b> <i>it</i>", "bold it");
	is("<nosuchtag>in it</nosuchtag>", "in it");
	is("ä€", "ä€");
	is("", "");
}

static void
doc(void)
{
	Docinfo *d;
	Item *i;
	Anchor *a;
	Iimage *im;

	i = page("<html><head><title>The Title</title><base href=\"http://base.example/\"></head>"
		"<body text=\"#112233\"><a href=\"other\">link</a><a name=here>x</a>"
		"<img src=pic.gif width=30 height=20 alt=\"a picture\"><h1>head</h1></body></html>", &d);
	CHECK(d->doctitle != nil && runestrcmp(d->doctitle, L"The Title") == 0, "title %S", d->doctitle);
	CHECK(d->base != nil && runestrcmp(d->base, L"http://base.example/") == 0, "base %S", d->base);
	CHECK(d->text == 0x112233, "text color %x", d->text);
	a = d->anchors;
	CHECK(a != nil && a->href != nil && runestrcmp(a->href, L"other") == 0, "the anchor");
	CHECK(d->dests != nil && runestrcmp(d->dests->name, L"here") == 0, "the destination");
	im = d->images;
	CHECK(im != nil && im->imwidth == 30 && im->imheight == 20, "the image");
	CHECK(im != nil && im->altrep != nil && runestrcmp(im->altrep, L"a picture") == 0, "its text");
	CHECK(i != nil && i->tag == Itexttag && i->anchorid == a->index, "the link's anchor");
	freeitems(i);
	freedocinfo(d);
}

static void
forms(void)
{
	Docinfo *d;
	Item *i;
	Form *f;
	Formfield *l;
	int n;

	i = page("<form action=\"/go\" method=post name=f><input name=t value=v size=7>"
		"<input type=checkbox name=c checked><select name=s><option value=1>one<option value=2 selected>two</select>"
		"<textarea name=a rows=3 cols=20>text</textarea><input type=submit></form>", &d);
	f = d->forms;
	REQUIRE(f != nil, "no form");
	CHECK(f->method == HPost && runestrcmp(f->action, L"/go") == 0, "method %d action %S", f->method, f->action);
	CHECK(f->nfields == 5, "%d fields", f->nfields);
	n = 0;
	for(l = f->fields; l != nil; l = l->next){
		n++;
		switch(l->ftype){
		case Ftext:
			CHECK(l->size == 7 && runestrcmp(l->value, L"v") == 0, "the text field");
			break;
		case Fcheckbox:
			CHECK(l->flags & FFchecked, "the checkbox");
			break;
		case Fselect:
			CHECK(l->options != nil && l->options->next != nil && !l->options->selected && l->options->next->selected, "the options");
			break;
		case Ftextarea:
			CHECK(l->rows == 3 && l->cols == 20, "the textarea");
			break;
		}
	}
	CHECK(n == 5, "%d fields in the list", n);
	freeitems(i);
	freedocinfo(d);
}

static void
tables(void)
{
	Docinfo *d;
	Item *i;
	Table *t;

	i = page("<table border=2 width=50%><caption>cap</caption><tr><th>a<td>b</tr>"
		"<tr><td colspan=2>c<table><tr><td>in</table></tr></table>after", &d);
	REQUIRE(i != nil && d->tables != nil, "no table");
	for(t = d->tables; t != nil && t->nrow != 2; t = t->next)
		;
	REQUIRE(t != nil, "no table with two rows");
	CHECK(t->ncol == 2 && t->ncell == 3 && t->border == 2, "%d columns, %d cells, border %d", t->ncol, t->ncell, t->border);
	CHECK(dimenkind(t->width) == Dpercent && dimenspec(t->width) == 50, "width %d", dimenspec(t->width));
	CHECK(strcmp(text(t->caption), "cap") == 0, "caption %s", text(t->caption));
	CHECK(t->grid[0][0]->flags & TFisth && strcmp(text(t->grid[0][1]->content), "b") == 0, "the first row");
	CHECK(t->grid[1][0] == t->grid[1][1] && t->grid[1][0]->colspan == 2, "the second row's span");
	CHECK(d->tables->next != nil, "the table in the table");
	freeitems(i);
	freedocinfo(d);
}

/* anything: an end, no crash */
static void
rubbish(void)
{
	static char *w[] = {"<", ">", "<table>", "</table>", "<tr>", "<td colspan=99999>", "<td rowspan=-1>", "</td>", "<form>", "</form>",
		"<select>", "<option>", "<input type=image>", "&", ";", "&#", "&#99999999;", "<!--", "-->", "\"", "'", "=", " ", "text",
		"<a href=", "</a>", "<ul>", "</ul>", "<li>", "<pre>", "</pre>", "<frameset rows=\"1,*\">", "<frame>", "</frameset>", "<map name=x>",
		"<area coords=\"1,2\">", "</map>", "<font size=+9>", "</font>", "<title>", "</title>", "\xff", "\xc3", "<img width=9999999999>"};
	char *s, *p, *e;
	Docinfo *d;
	Item *i;
	int n, j;

	s = malloc(10000);
	e = s+10000;
	srand(5);
	for(n = 0; n < 2000; n++){
		p = s;
		*p = 0;
		for(j = 0; j < 40; j++)
			p = seprint(p, e, "%s", w[nrand(nelem(w))]);
		d = nil;
		i = parsehtml((uchar*)s, strlen(s), L"http://x/", TextHtml, UTF_8, &d);
		freeitems(i);
		if(d != nil)
			freedocinfo(d);
	}
	atfcheck("2000 pages", 1, nil);
}

static Atfcase cases[] = {
	{"texts", "text, entities, breaks", texts},
	{"doc", "title, anchors, images", doc},
	{"forms", "forms and their fields", forms},
	{"tables", "tables", tables},
	{"rubbish", "tags in any order", rubbish, 60},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
