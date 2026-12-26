#include "lib.h"
#include <errno.h>
#include <unistd.h>
#include "sys9.h"

static pid_t	fork1(int);

pid_t
fork(void)
{
	return fork1(0);
}

/* 9space: a library's helper (libbsd's listen): wait does not see it */
pid_t
_forknowait(void)
{
	return fork1(RFNOWAIT);
}

static pid_t
fork1(int flags)
{
	int n;

#ifdef __GNUC_MINOR__
	extern long __sigmask_get(void);
	extern void __sigmask_forkchild(long);	/* gnu/sigmask.c */
	long mask;

	mask = __sigmask_get();
#endif
	/* 9space: RFLEADER: the program's child, not the thread's (fork(2)): its wait message goes to main, for every thread's wait (gnu/sigchld.c) */
	n = _RFORK(RFENVG|RFFDG|RFPROC|RFLEADER|flags);
	if(n < 0)
		_syserrno();
	if(n == 0) {
		/* 9space: the child's threads and stdio's locks anew (gnu/pthread.c, stdio/flockfile.c; pthreads are gcc's only) */
#ifdef __GNUC_MINOR__
		extern void __pthread_forkchild(void) __attribute__((weak));
#endif
		extern void _IO_forkchild(void);
		extern void _winchfork(void);
		extern void _dotforkchild(void);	/* chdir.c */
		extern void _appendforkchild(void);	/* write.c */
		extern void __sigchld_forkchild(void);

#ifdef __GNUC_MINOR__
		__sigmask_forkchild(mask);
#endif
		_leaderpid = 0;	/* first: getpid */
		_dotforkchild();
		_appendforkchild();
		_detachbuf();
		__sigchld_forkchild();
		_sessleader = 0;
#ifdef __GNUC_MINOR__
		if(__pthread_forkchild)
			__pthread_forkchild();
#endif
		_IO_forkchild();
		_winchfork();	/* 9space: its own SIGWINCH registration (signal.c) */
	}
	if(n > 0 && flags == 0){	/* GCC port: SIGCHLD (gnu/sigchld.c) */
		extern void __sigchld_forked(int);

		__sigchld_forked(n);
	}
	return n;
}
