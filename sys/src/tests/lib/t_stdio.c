/* libstdio: fgetc(2), fopen(2), fprintf(2), fscanf(2), the native one */
#include <u.h>
#include <libc.h>
#include <stdio.h>
#include <atf.h>

static FILE*
xopen(char *name, char *mode)
{
	FILE *f;

	f = fopen(name, mode);
	REQUIRE(f != NULL, "%s %s: %r", name, mode);
	return f;
}

static void
files(void)
{
	FILE *f;
	char b[100];
	int i, bad;

	f = xopen("f", "w");
	CHECK(fputs("line one\n", f) >= 0, "fputs");
	CHECK(fputc('x', f) == 'x', "fputc");
	CHECK(fwrite("yz\n", 1, 3, f) == 3, "fwrite");
	CHECK(ftell(f) == 13, "ftell: %ld", ftell(f));
	CHECK(fclose(f) == 0, "fclose");
	f = xopen("f", "a");
	fprintf(f, "%s", "tail");
	fclose(f);
	f = xopen("f", "r");
	CHECK(fgets(b, sizeof b, f) == b && strcmp(b, "line one\n") == 0, "fgets: %s", b);
	CHECK(fgets(b, 3, f) == b && strcmp(b, "xy") == 0, "fgets of 3: %s", b);
	CHECK(getc(f) == 'z', "getc");
	CHECK(ungetc('Q', f) == 'Q' && getc(f) == 'Q' && getc(f) == '\n', "ungetc");
	CHECK(fread(b, 1, sizeof b, f) == 4 && memcmp(b, "tail", 4) == 0, "fread");
	CHECK(feof(f) && !ferror(f), "feof");
	CHECK(getc(f) == EOF, "getc at the end");
	clearerr(f);
	CHECK(!feof(f), "clearerr");
	CHECK(fseek(f, 5, 0) == 0 && getc(f) == 'o', "fseek");
	CHECK(fseek(f, -4, 2) == 0 && getc(f) == 't' && ftell(f) == 14, "fseek from the end: %ld", ftell(f));
	rewind(f);
	CHECK(getc(f) == 'l', "rewind");
	fclose(f);

	f = xopen("big", "w+");
	for(i = 0; i < 100000; i++)
		putc(i*7, f);
	rewind(f);
	bad = 0;
	for(i = 0; i < 100000; i++)
		if(getc(f) != (i*7 & 0xff))
			bad++;
	CHECK(bad == 0 && getc(f) == EOF, "%d of 100000 bytes", bad);
	CHECK(fseek(f, 50000, 0) == 0 && fputs("here", f) >= 0 && fseek(f, 49999, 0) == 0, "written in the middle");
	getc(f);
	CHECK(fread(b, 1, 4, f) == 4 && memcmp(b, "here", 4) == 0, "read there");
	fclose(f);
	CHECK(fopen("/no/such/file", "r") == NULL, "a file that is not there");
	CHECK(fopen("f", "z") == NULL, "mode z");
	f = tmpfile();
	CHECK(f != NULL && fputs("t", f) >= 0, "tmpfile");
	fclose(f);
}

static void
buffers(void)
{
	FILE *f;
	char b[20], own[100];
	int fd, n;

	f = xopen("f", "w");
	fd = open("f", OREAD);
	setvbuf(f, NULL, _IONBF, 0);
	fputs("ab", f);
	n = read(fd, b, sizeof b);
	CHECK(n == 2, "without a buffer: %d", n);
	fclose(f);
	f = xopen("g", "w");
	fd = open("g", OREAD);
	CHECK(setvbuf(f, own, _IOFBF, sizeof own) == 0, "setvbuf");
	fputs("ab", f);
	CHECK(read(fd, b, sizeof b) == 0, "it is not in the buffer");
	fflush(f);
	CHECK(read(fd, b, sizeof b) == 2, "after fflush");
	fclose(f);
	f = xopen("h", "w");
	fd = open("h", OREAD);
	setvbuf(f, NULL, _IOLBF, 100);
	fputs("ab", f);
	CHECK(read(fd, b, sizeof b) == 0, "no line yet");
	fputs("c\n", f);
	CHECK(read(fd, b, sizeof b) == 4, "a line");
	fclose(f);
}

#define IS(want, ...)	do{ n = snprintf(b, sizeof b, __VA_ARGS__); CHECK(strcmp(b, want) == 0 && n == strlen(want), "'%s' (%d), not '%s'", b, n, want); }while(0)

static void
printing(void)
{
	char b[200];
	int n;

	IS("42 -42 052 2a 2A", "%d %d %#o %x %X", 42, -42, 42, 42, 42);
	IS("   42|42   |00042|+42", "%5d|%-5d|%05d|%+d", 42, 42, 42, 42);
	IS("0x2a", "%#x", 42);
	IS("4294967295", "%u", ~0U);
	IS("9223372036854775807", "%lld", 0x7fffffffffffffffLL);
	IS("abc|  abc|abc  |ab", "%s|%5s|%-5s|%.2s", "abc", "abc", "abc", "abc");
	IS("c%", "%c%%", 'c');
	IS("3.141593", "%f", 3.14159265358979);
	IS("3.14", "%.2f", 3.14159265358979);
	IS("1.500000e+10", "%e", 1.5e10);
	IS("0.0001 1e-05 100000 1e+06", "%g %g %g %g", 1e-4, 1e-5, 1e5, 1e6);
	IS("-0.5", "%g", -0.5);
	IS("   1.50", "%7.2f", 1.5);
	IS("  7|7  ", "%*d|%-*d", 3, 7, 3, 7);
	IS("0", "%.0f", 0.5);
	IS("2", "%.0f", 1.5);
	IS("7 65535", "%hd %hu", 7, 65535);
	n = snprintf(b, 4, "%s", "abcdef");
	CHECK(strcmp(b, "abc") == 0, "cut at 4: %s", b);
}

static void
scanning(void)
{
	char s[20], t[20], c;
	int i, j, n;
	long l;
	float f;
	double d;
	FILE *fp;

	n = sscanf("12 -7 0x1f word", "%d %d %x %s", &i, &j, (uint*)&n, s);
	CHECK(n == 4 && i == 12 && j == -7 && strcmp(s, "word") == 0, "%d: %d %d %s", n, i, j, s);
	n = sscanf("3.25 1e3", "%f %lf", &f, &d);
	CHECK(n == 2 && f == 3.25 && d == 1000, "%d: %g %g", n, f, d);
	n = sscanf("abc123", "%[a-z]%d", s, &i);
	CHECK(n == 2 && strcmp(s, "abc") == 0 && i == 123, "%d: %s %d", n, s, i);
	n = sscanf("a,b;c", "%[^,],%[^;];%c", s, t, &c);
	CHECK(n == 3 && s[0] == 'a' && t[0] == 'b' && c == 'c', "%d: %s %s %c", n, s, t, c);
	n = sscanf("12345", "%2d%3d", &i, &j);
	CHECK(n == 2 && i == 12 && j == 345, "%d: %d %d", n, i, j);
	n = sscanf("x 9", "%*s %ld", &l);
	CHECK(n == 1 && l == 9, "%d: %ld", n, l);
	CHECK(sscanf("word", "%d", &i) == 0, "a word is no number");
	CHECK(sscanf("5 word", "%d %d", &i, &j) == 1, "a number and a word");
	CHECK(sscanf("word", "%f", &f) == 0 && sscanf("word", "%[0-9]", s) == 0, "a word for %%f and %%[");
	CHECK(sscanf("  ", "%s", s) == EOF && sscanf("", "%c", &c) == EOF, "%%s and %%c of nothing");
	CHECK(sscanf("", "%d", &i) == EOF, "nothing: %d", sscanf("", "%d", &i));
	fp = xopen("n", "w+");
	fprintf(fp, "1 2\n3\n");
	rewind(fp);
	j = 0;
	while(fscanf(fp, "%d", &i) == 1)
		j = j*10 + i;
	CHECK(j == 123, "fscanf: %d", j);
	fclose(fp);
}

static void
strings(void)
{
	FILE *f;
	char *s, b[20];
	int i;

	f = sopenr("some text");
	REQUIRE(f != NULL, "sopenr");
	CHECK(fgets(b, 5, f) != NULL && strcmp(b, "some") == 0, "sopenr: %s", b);
	fclose(f);
	f = sopenw();
	REQUIRE(f != NULL, "sopenw");
	for(i = 0; i < 1000; i++)
		fprintf(f, "%03d ", i);
	s = sclose(f);
	CHECK(s != NULL && strlen(s) == 4000 && strncmp(s+3996, "999 ", 4) == 0, "sopenw");
}

static Atfcase cases[] = {
	{"files", "reading, writing, seeking", files},
	{"buffers", "setvbuf", buffers},
	{"printing", "printf", printing},
	{"scanning", "scanf", scanning},
	{"strings", "sopenr, sopenw", strings},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
