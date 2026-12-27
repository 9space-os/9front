#define _PLAN9_SOURCE
#include "apetest.h"

#ifdef __x86_64__
#include <ureg.h>

static volatile int trapsig;
static void *volatile trapaddr;

/* past the trapping instruction: ud2 (2 bytes), movq (%rax), %rax (3 bytes, rax set to 42) */
static void
trapskip(int sig, siginfo_t *si, void *ctx)
{
	struct Ureg *u = ctx;

	trapsig = sig;
	trapaddr = si->si_addr;
	if(sig == SIGILL)
		u->pc += 2;
	else if(sig == SIGSEGV){
		u->ax = 42;
		u->pc += 3;
	}
}

/*
 * 9space: a trap's handler (SA_SIGINFO) gets the Ureg as its context and
 * may change it: execution goes on at the pc and with the registers it
 * set, as SpiderMonkey's wasm trap handler does on Unix.  ud2 is 9front's
 * "sys: trap: invalid opcode" (SIGILL), a fault "sys: trap: fault read
 * addr=..." (SIGSEGV, si_addr)
 */
static void
traps(void)
{
	struct sigaction sa, oill, osegv;
	unsigned long long v;

	memset(&sa, 0, sizeof sa);
	sa.sa_sigaction = trapskip;
	sa.sa_flags = SA_SIGINFO|SA_NODEFER;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGILL, &sa, &oill);
	sigaction(SIGSEGV, &sa, &osegv);
	trapsig = 0;
	__asm__ volatile("ud2");
	check("ud2 is SIGILL; the handler moved the pc past it", trapsig == SIGILL, "%d", trapsig);
	trapsig = 0;
	__asm__ volatile("movq (%%rax), %%rax" : "=a"(v) : "a"(0x10ULL) : "memory");
	check("a fault is SIGSEGV with si_addr; the handler set a register and the pc",
		trapsig == SIGSEGV && trapaddr == (void*)0x10 && v == 42, "%d %p %llu", trapsig, trapaddr, v);
	sigaction(SIGILL, &oill, NULL);
	sigaction(SIGSEGV, &osegv, NULL);
}

static void*
trapthread(void *a)
{
	(void)a;
	traps();
	return NULL;
}

CASE(context, "a trap's handler changes the pc and a register")
{
	traps();
}

/* the same in a thread (another proc of the program, pthread.c): wasm traps come there */
CASE(thread, "the same in a thread")
{
	pthread_t t;

	if(pthread_create(&t, NULL, trapthread, NULL) == 0)
		pthread_join(t, NULL);
	else
		check("pthread_create for the trap test", 0, "%s", strerror(errno));
}
#else
CASE(context, "a trap's handler changes the pc and a register")
{
	atf_tc_skip("written for amd64's instructions");
}

CASE(thread, "the same in a thread")
{
	atf_tc_skip("written for amd64's instructions");
}
#endif

ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, context);
	ATF_TP_ADD_TC(tp, thread);
	return atf_no_error();
}
