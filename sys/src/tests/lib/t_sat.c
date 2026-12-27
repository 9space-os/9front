/* libsat (sat(2)): against trying each assignment */
#include <u.h>
#include <libc.h>
#include <sat.h>
#include <atf.h>

static void
example(void)
{
	SATSolve *s;
	int n, a, b, c, seen, lit[4];

	s = nil;
	s = sataddv(s, 1, 2, 3, 0);
	s = sataddv(s, -1, -2, 0);
	s = sataddv(s, -1, -3, 0);
	s = sataddv(s, -2, -3, 0);
	n = satget(s, 0, lit, nelem(lit));
	CHECK(n == 3 && lit[0]+lit[1]+lit[2] == 6, "satget: %d", n);
	CHECK(satget(s, 1, lit, 1) == 2, "satget of two, room for one");
	CHECK(satget(s, 99, lit, 1) == -1, "satget of 99");
	seen = 0;
	for(n = 0; n < 10 && satmore(s) > 0; n++){
		a = satval(s, 1);
		b = satval(s, 2);
		c = satval(s, 3);
		CHECK((a == 1) + (b == 1) + (c == 1) == 1, "%d %d %d", a, b, c);
		CHECK(satval(s, -1) == !a, "-1 is %d", satval(s, -1));
		seen |= a | b<<1 | c<<2;
	}
	CHECK(n == 3 && seen == 7, "%d solutions, %x", n, seen);
	CHECK(satsolve(s) == 0, "one more");
	satfree(s);

	/* satrange: the same */
	s = satrangev(nil, 1, 1, 1, 2, 3, 0);
	for(n = 0; n < 10 && satmore(s) > 0; n++)
		;
	CHECK(n == 3, "satrangev: %d solutions", n);
	satfree(s);
	s = satnew();
	CHECK(satsolve(s) == 1, "no clause");
	s = sataddv(s, 1, 0);
	CHECK(satsolve(s) == 1 && satval(s, 1) == 1, "x");
	s = sataddv(s, -1, 0);
	CHECK(satsolve(s) == 0, "x and not x");
	satfree(s);
}

/* 9 variables, 3 literals each, few to many clauses */
static void
random(void)
{
	enum { V = 9 };
	SATSolve *s;
	int cl[60][3], i, j, k, m, n, r, ok, yes, no, bad;

	srand(7);
	yes = no = bad = 0;
	for(i = 0; i < 400; i++){
		n = 10 + nrand(50);
		s = satnew();
		for(j = 0; j < n; j++){
			for(k = 0; k < 3; k++)
				cl[j][k] = (1+nrand(V)) * (nrand(2) ? 1 : -1);
			satadd1(s, cl[j], 3);
		}
		ok = 0;
		for(m = 0; m < 1<<V && !ok; m++){
			for(j = 0; j < n; j++){
				for(k = 0; k < 3; k++)
					if((m>>(abs(cl[j][k])-1)&1) == (cl[j][k] > 0))
						break;
				if(k == 3)
					break;
			}
			ok = j == n;
		}
		r = satsolve(s);
		if(r != ok)
			bad++;
		if(r > 0){
			yes++;
			for(j = 0; j < n; j++){
				for(k = 0; k < 3; k++)
					if(satval(s, cl[j][k]) != 0)
						break;
				if(k == 3)
					bad++;
			}
		}else
			no++;
		satfree(s);
	}
	CHECK(bad == 0, "%d wrong of 400", bad);
	CHECK(yes > 50 && no > 50, "%d with a solution, %d without", yes, no);
}

/* n+1 pigeons in n holes */
static void
pigeons(void)
{
	SATSolve *s;
	int i, j, k, v[8], n;

	n = 6;
	s = satnew();
	for(i = 0; i <= n; i++){
		for(j = 0; j < n; j++)
			v[j] = i*n + j + 1;
		satadd1(s, v, n);
	}
	for(j = 0; j < n; j++)
		for(i = 0; i <= n; i++)
			for(k = 0; k < i; k++)
				s = sataddv(s, -(i*n+j+1), -(k*n+j+1), 0);
	CHECK(satsolve(s) == 0, "7 pigeons in 6 holes");
	satreset(s);
	CHECK(satsolve(s) == 0, "after satreset");
	satfree(s);
}

static Atfcase cases[] = {
	{"example", "sat(2)'s example, satrange", example},
	{"random", "400 random formulas", random, 120},
	{"pigeons", "an unsatisfiable one", pigeons, 120},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
