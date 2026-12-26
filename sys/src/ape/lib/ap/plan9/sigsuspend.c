#ifndef __GNUC_MINOR__	/* 9space: gcc's: ../gnu/sigmask.c */
#include <signal.h>
#include <errno.h>

/*
 * BUG: doesn't work
 */

int
sigsuspend(const sigset_t *)	/* GCC port: types as in the prototype, kencc ignored the difference */
{
	errno = EINVAL;
	return -1;
}

/*
 * 9space: POSIX's sigwait, which needs what sigsuspend lacks: APE keeps
 * no pending signals (sigpending.c), a blocked signal's note is not held
 * back.  It says so (ENOSYS) until APE's masks are real.
 */
int
sigwait(const sigset_t *, int *)
{
	return ENOSYS;
}
#endif
