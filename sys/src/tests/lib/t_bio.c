/* libbio (bio(2)) */
#include <u.h>
#include <libc.h>
#include <bio.h>
#include <atf.h>

static char*
line(int i)
{
	static char s[400];
	int n;

	n = i*37 % 300;
	memset(s, 'a'+i%26, n);
	snprint(s+n, sizeof s-n, "%d", i);
	return s;
}

static void
lines(void)
{
	Biobuf *b;
	char *p;
	int i, bad;

	b = Bopen("f", OWRITE);
	REQUIRE(b != nil, "Bopen: %r");
	for(i = 0; i < 2000; i++)
		if(Bprint(b, "%s\n", line(i)) != strlen(line(i))+1)
			atffail("Bprint: %r");
	Bprint(b, "no newline");
	CHECK(Bterm(b) == 0, "Bterm: %r");

	b = Bopen("f", OREAD);
	REQUIRE(b != nil, "Bopen: %r");
	bad = 0;
	for(i = 0; i < 2000; i++){
		p = Brdline(b, '\n');
		if(p == nil || Blinelen(b) != strlen(line(i))+1 || memcmp(p, line(i), Blinelen(b)-1) != 0)
			bad++;
	}
	CHECK(bad == 0, "Brdline: %d of 2000", bad);
	CHECK(Brdline(b, '\n') == nil && Blinelen(b) == 10, "the last line: %d", Blinelen(b));
	Bterm(b);

	b = Bopen("f", OREAD);
	bad = 0;
	for(i = 0; i < 2000; i++){
		p = Brdstr(b, '\n', 1);
		if(p == nil || strcmp(p, line(i)) != 0)
			bad++;
		free(p);
	}
	CHECK(bad == 0, "Brdstr: %d of 2000", bad);
	p = Brdstr(b, '\n', 1);
	CHECK(p != nil && strcmp(p, "no newline") == 0, "the last line: %s", p);
	CHECK(Brdstr(b, '\n', 1) == nil && Bgetc(b) == Beof, "the end");
	Bterm(b);

	/* a line longer than the buffer */
	b = Bopen("g", OWRITE);
	for(i = 0; i < 100000; i++)
		Bputc(b, 'x');
	Bprint(b, "\nnext\n");
	Bterm(b);
	b = Bopen("g", OREAD);
	CHECK(Brdline(b, '\n') == nil && Blinelen(b) > 0, "Brdline of 100000 bytes");
	Bseek(b, 0, 0);
	p = Brdstr(b, '\n', 0);
	CHECK(p != nil && strlen(p) == 100001, "Brdstr of 100000 bytes: %ld", p != nil ? strlen(p) : -1);
	p = Brdstr(b, '\n', 1);
	CHECK(p != nil && strcmp(p, "next") == 0, "the line after it");
	Bterm(b);
}

static void
chars(void)
{
	Biobuf *b;
	static Rune r[] = {'a', 0xe4, 0x20ac, 0x1f600, 0, 0xfffd, 'z'};
	double d;
	int i;
	long c;

	b = Bopen("f", OWRITE);
	for(i = 0; i < nelem(r); i++)
		CHECK(Bputrune(b, r[i]) == runelen(r[i]), "Bputrune %ux", r[i]);
	Bwrite(b, "\xff!", 2);
	Bprint(b, " 12.5e2x -3 .");
	CHECK(Boffset(b) == 1+2+3+4+1+3+1+2+13, "Boffset %lld", Boffset(b));
	Bterm(b);
	b = Bopen("f", OREAD);
	for(i = 0; i < nelem(r); i++){
		c = Bgetrune(b);
		CHECK(c == r[i], "Bgetrune: %lux, not %ux", c, r[i]);
		if(i == 2){
			CHECK(Bungetrune(b) >= 0 && Bgetrune(b) == r[i], "Bungetrune");
		}
	}
	CHECK(Bgetrune(b) == Runeerror && Bgetc(b) == '!', "a byte that is no rune");
	CHECK(Bungetc(b) >= 0 && Bgetc(b) == '!', "Bungetc");
	d = 0;
	Bgetd(b, &d);
	CHECK(d == 1250, "Bgetd: %g", d);
	c = Bgetc(b);
	CHECK(c == 'x', "after it: %ld", c);
	Bgetd(b, &d);
	CHECK(d == -3, "Bgetd: %g", d);
	Bterm(b);
}

/* seeks in any direction against the file's bytes */
static void
seeks(void)
{
	Biobuf *b;
	uchar *want, buf[3000];
	int i, n, bad;
	vlong o, cur;

	want = malloc(200000);
	b = Bopen("f", OWRITE);
	for(i = 0; i < 200000; i++){
		want[i] = i*i>>3;
		Bputc(b, want[i]);
	}
	Bseek(b, 1000, 0);
	Bwrite(b, "here", 4);
	memmove(want+1000, "here", 4);
	Bterm(b);
	b = Bopen("f", OREAD);
	srand(4);
	bad = 0;
	cur = 0;
	for(i = 0; i < 3000; i++){
		switch(nrand(4)){
		case 0:
			o = nrand(200000);
			if(Bseek(b, o, 0) != o)
				bad++;
			cur = o;
			break;
		case 1:
			o = nrand(6000)-3000;
			if(cur+o < 0 || cur+o > 200000)
				break;
			cur += o;
			if(Bseek(b, o, 1) != cur)
				bad++;
			break;
		case 2:
			o = nrand(5000);
			cur = 200000-o;
			if(Bseek(b, -o, 2) != cur)
				bad++;
			break;
		case 3:
			if(cur < 200000){
				if(Bgetc(b) != want[cur])
					bad++;
				cur++;
			}
			break;
		}
		n = nrand(sizeof buf);
		if(n > 200000-cur)
			n = 200000-cur;
		if(Bread(b, buf, n) != n || memcmp(buf, want+cur, n) != 0)
			bad++;
		cur += n;
		if(Boffset(b) != cur)
			bad++;
	}
	CHECK(bad == 0, "%d of 3000 steps", bad);
	Bterm(b);
}

static int nio, died;

static int
shortio(Biobufhdr *b, void *a, long n)
{
	nio++;
	return read(b->fid, a, n > 7 ? 7 : n);
}

static void
lethal(char *s)
{
	USED(s);
	died++;
}

static void
others(void)
{
	Bstr *s;
	Biobuf *b;
	char *p, buf[100];
	int fd;

	s = Bstropen("one\ntwo\n", 8);
	REQUIRE(s != nil, "Bstropen: %r");
	p = Brdstr(s, '\n', 1);
	CHECK(p != nil && strcmp(p, "one") == 0, "Bstropen, Brdstr: %s", p);
	p = Brdline(s, '\n');
	CHECK(p != nil && strncmp(p, "two\n", 4) == 0, "Brdline");
	CHECK(Bgetc(s) == Beof, "its end");
	Bterm(s);

	fd = create("f", ORDWR, 0666);
	write(fd, "a text of more than seven bytes\nand more\n", 41);
	seek(fd, 0, 0);
	b = Bfdopen(fd, OREAD);
	REQUIRE(b != nil, "Bfdopen: %r");
	Biofn(b, shortio);
	p = Brdstr(b, '\n', 1);
	CHECK(p != nil && strcmp(p, "a text of more than seven bytes") == 0 && nio > 4, "Biofn: %s, %d reads", p, nio);
	CHECK(Bread(b, buf, 100) == 9 && memcmp(buf, "and more\n", 9) == 0, "Bread over short reads");
	Bterm(b);

	/* a write that fails is reported */
	fd = open("f", OREAD);
	b = Bfdopen(fd, OWRITE);
	Blethal(b, lethal);
	Bprint(b, "text");
	CHECK(Bflush(b) == Beof, "Bflush to a file open for reading");
	CHECK(died > 0, "Blethal's function was not called");
}

static Atfcase cases[] = {
	{"lines", "Brdline, Brdstr", lines},
	{"chars", "runes, numbers, unget", chars},
	{"seeks", "Bseek against the file", seeks},
	{"others", "Bstropen, Biofn, Blethal", others},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
