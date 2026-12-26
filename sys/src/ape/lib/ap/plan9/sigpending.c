#ifndef __GNUC_MINOR__	/* 9space: gcc's: ../gnu/sigmask.c */
#include <signal.h>

/*
 * BUG: don't keep track of these
 */
int
sigpending(sigset_t *set)
{
	*set = 0;
	return 0;
}
#endif
