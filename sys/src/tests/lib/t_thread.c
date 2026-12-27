/*
 * libthread unit tests, run inside 9front (atfrun(1)). Thread and
 * proc switches go through setjmp/longjmp (callee-saved registers) and
 * _threadinitstack's System V launcher; channels through rendezvous.
 */
#include <u.h>
#include <libc.h>
#include <thread.h>
#include <atf.h>

static void
adder(void *v)
{
	Channel *c = v;
	ulong a, sum;

	sum = 0;
	while((a = recvul(c)) != 0)
		sum += a;
	sendul(c, sum);
}

static void
pinger(void *v)
{
	Channel *c = v;
	int i;

	for(i = 0; i < 1000; i++)
		sendul(c, i);
	sendul(c, ~(ulong)0);
}

static long locals;

static void
deepthread(void *v)
{
	Channel *c = v;
	long a = 1, b = 2, d = 3, e = 4;

	yield();
	locals = a + b + d + e;
	sendul(c, 1);
}

static void
unbuffered(void)
{
	Channel *c;
	ulong i;

	c = chancreate(sizeof(ulong), 0);
	threadcreate(adder, c, 8192);
	for(i = 1; i <= 100; i++)
		sendul(c, i);
	sendul(c, 0);
	atfcheck("threadcreate + unbuffered channel", recvul(c) == 5050, nil);
}

static void
buffered(void)
{
	Channel *c;
	ulong i, sum, n;

	c = chancreate(sizeof(ulong), 16);
	proccreate(pinger, c, 8192);
	sum = 0;
	for(n = 0; (i = recvul(c)) != ~(ulong)0; n++)
		sum += i;
	atfcheck("proccreate + buffered channel across procs", n == 1000 && sum == 499500, nil);
}

static void
locals_(void)
{
	Channel *c;

	c = chancreate(sizeof(ulong), 0);
	threadcreate(deepthread, c, 8192);
	yield();
	recvul(c);
	atfcheck("yield keeps locals (callee-saved registers)", locals == 10, nil);
}

int mainstacksize = 64*1024;

static Atfcase cases[] = {
	{"unbuffered", "threadcreate, an unbuffered channel", unbuffered},
	{"buffered", "proccreate, a buffered channel across procs", buffered},
	{"locals", "yield keeps the callee-saved registers", locals_},
	{nil},
};

static void
endall(char *s)
{
	threadexitsall(s);
}

void
threadmain(int argc, char **argv)
{
	atfexits = endall;
	atfmain(argc, argv, cases);
}
