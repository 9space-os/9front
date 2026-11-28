#include <sys/types.h>
#include <unistd.h>
#include <signal.h>

#ifdef __GNUC_MINOR__
/* GCC port: in a native program with APE in it (Rust's std): its other procs
 * go, this one ends with a trap and stays Broken (its stack for acid) */
extern _Noreturn void __plan9_abort(void) __attribute__((weak));
#endif

_Noreturn void
abort(void)
{
#ifdef __GNUC_MINOR__
	if(__plan9_abort)
		__plan9_abort();
#endif
	kill(getpid(), SIGABRT);
	/*
	 * GCC port: abort is _Noreturn, gcc puts no return after this.  The
	 * signal was caught and its handler returned, or it is ignored:
	 * again with its default action, which ends the process; _exit if
	 * even that comes back.
	 */
	signal(SIGABRT, SIG_DFL);
	kill(getpid(), SIGABRT);
	_exit(1);
}
