/* not a posix function, but implemented with posix kill, getpid */

#include <sys/types.h>
#include <signal.h>
#include <unistd.h>

extern int _procpid(void);	/* libap's getpid.c */

int
raise(int sig)
{
	return kill(_procpid(), sig);
}
