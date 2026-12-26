#include "lib.h"
#include "sys9.h"
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

int _finishing = 0;
int _sessleader = 0;

#ifdef __GNUC_MINOR__
/* GCC port: in a native program with APE in it (../gnu/native.c: Rust's
 * std), the program's own end: its other procs go too, its status goes to
 * the parent (an exit in its C would end only the calling proc) */
extern _Noreturn void __plan9_exit(char *) __attribute__((weak));
#endif

static char exitstatus[ERRMAX];

#ifdef __GNUC_MINOR__
/* 9space: _exit ends a C program's other pthreads too, as exit does by
 * its atexit function (gnu/pthread.c, if linked; gcc's only: kencc's
 * programs have none) */
extern void __pthread_killthreads(void) __attribute__((weak));
extern void __pthread_endmain(void) __attribute__((weak));
#endif

void (*_sockexit)(void);	/* 9space: libbsd's (socket.c), if the program has sockets */

_Noreturn void
_exit(int status)
{
#ifdef __GNUC_MINOR__
	if(__pthread_killthreads)
		__pthread_killthreads();
#endif
	if(_sockexit)
		_sockexit();
	_finish(status, 0);
}

void
_finish(int status, char *term)
{
	char *cp;

	if(_finishing)
		_EXITS(exitstatus);
	_finishing = 1;
	if(status){
		cp = _ultoa(exitstatus, status & 0xFF);
		*cp = 0;
	}else if(term){
		strncpy(exitstatus, term, ERRMAX);
		exitstatus[ERRMAX-1] = '\0';
	}
	if(_sessleader)
		kill(0, SIGTERM);
#ifdef __GNUC_MINOR__
	if(__plan9_exit)
		__plan9_exit(exitstatus);
	if(__pthread_endmain)
		__pthread_endmain();	/* 9space: called by another thread: main's proc has the status */
#endif
	_EXITS(exitstatus);
}

#ifdef __GNUC_MINOR__
/* 9space: a note ends the calling thread (signal.c): main's proc, which the parent waits for, ends of it too */
void
_finishmain(char *note)
{
	if(__pthread_endmain == 0 || _finishing)
		return;
	_finishing = 1;
	strncpy(exitstatus, note, ERRMAX);
	exitstatus[ERRMAX-1] = '\0';
	__pthread_endmain();
}
#endif

/* emulate: return p+sprintf(p, "%uld", v) */
#define IDIGIT 15
char *
_ultoa(char *p, unsigned long v)
{
	char s[IDIGIT];
	int n, i;

	s[IDIGIT-1] = 0;
	for(i = IDIGIT-2; i; i--){
		n = v % 10;
		s[i] = n + '0';
		v = v / 10;
		if(v == 0)
			break;
	}
	strcpy(p, s+i);
	return p + (IDIGIT-1-i);
}
