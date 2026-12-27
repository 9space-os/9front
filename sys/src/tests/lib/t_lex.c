/* liblex, lex(1)'s library, with the scanner's side of it written here */
#include <u.h>
#include <libc.h>
#include <stdio.h>
#include <atf.h>

#pragma lib "libl.a"

char yytext[100];
int yyleng, yyprevious;
FILE *yyout;
static char back[100];
static int nback;

void	yyless(int);
int	yywrap(void);
void	allprint(int);

void
yyunput(int c)
{
	back[nback++] = c;
}

static void
less(void)
{
	strcpy(yytext, "abcdef");
	yyleng = 6;
	yyless(2);
	back[nback] = 0;
	CHECK(strcmp(yytext, "ab") == 0 && yyleng == 2, "%s, %d", yytext, yyleng);
	CHECK(strcmp(back, "fedc") == 0, "given back: %s", back);
	CHECK(yyprevious == 'b', "yyprevious %c", yyprevious);
	nback = 0;
	yyless(2);
	CHECK(nback == 0 && yyleng == 2, "yyless of all of it: %d", nback);
	yyless(0);
	CHECK(nback == 2 && yyleng == 0 && yytext[0] == 0, "yyless(0): %d", nback);
	CHECK(yywrap() == 1, "yywrap");
}

static void
print1(void)
{
	char b[100];
	int n;

	yyout = fopen("out", "w+");
	REQUIRE(yyout != NULL, "out: %r");
	allprint('a');
	allprint('\n');
	allprint('\t');
	allprint(1);
	rewind(yyout);
	n = fread(b, 1, sizeof b-1, yyout);
	b[n] = 0;
	CHECK(strcmp(b, "a\\n\\t\\1  ") == 0, "allprint: %s", b);
}

static Atfcase cases[] = {
	{"less", "yyless, yywrap", less},
	{"allprint", "allprint", print1},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
