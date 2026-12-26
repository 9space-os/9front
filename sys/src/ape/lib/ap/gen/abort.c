#include <sys/types.h>
#include <unistd.h>
#include <signal.h>

extern int _procpid(void);	/* libap's getpid.c */

#ifdef __GNUC_MINOR__
/* GCC port: in a native program with APE in it (Rust's std): its other procs
 * go, this one ends with a trap and stays Broken (its stack for acid) */
extern _Noreturn void __plan9_abort(void) __attribute__((weak));
/* 9space: a C program's other pthreads go too (gnu/pthread.c, if linked;
 * gcc's only: kencc's programs have none) */
extern void __pthread_killthreads(void) __attribute__((weak));
#endif

_Noreturn void
abort(void)
{
#ifdef __GNUC_MINOR__
	if(__plan9_abort)
		__plan9_abort();
	if(__pthread_killthreads)
		__pthread_killthreads();
#endif
	{
		sigset_t s;	/* 9space: blocked or not */

		sigemptyset(&s);
		sigaddset(&s, SIGABRT);
		sigprocmask(SIG_UNBLOCK, &s, 0);
	}
	kill(_procpid(), SIGABRT);
	/*
	 * GCC port: abort is _Noreturn, gcc puts no return after this.  The
	 * signal was caught and its handler returned, or it is ignored:
	 * again with its default action, which ends the process; _exit if
	 * even that comes back.
	 */
	signal(SIGABRT, SIG_DFL);
	kill(_procpid(), SIGABRT);
	_exit(1);
}
