#include "lib.h"
#include "sys9.h"
#include <signal.h>
#include <errno.h>
#include <string.h>
#include <setjmp.h>
#include <stdlib.h>
#include <stdio.h>
#include <unistd.h>

extern int _ptyctl(int, int);	/* tcgetattr.c: the pty's /dev/ptyctlN */

#ifdef __GNUC_MINOR__
extern int	__sigheld(int);		/* gnu/sigmask.c */
#endif

static struct {
	char	*msg;	/* just check prefix */
	int	num;
} sigtab[] = {
	{"hangup",				SIGHUP},
	{"child",				SIGCHLD},	/* GCC port: gnu/sigchld.c's watcher */
	{"interrupt",				SIGINT},
	{"quit",				SIGQUIT},
	{"alarm",				SIGALRM},
	{"sys: trap: illegal instruction",	SIGILL},
	{"sys: trap: reserved instruction",	SIGILL},
	{"sys: trap: reserved",			SIGILL},
	{"sys: trap: arithmetic overflow",	SIGFPE},
	/* 9space: the names amd64's and 386's kernels give (pc64/trap.c excname): ud2, a division by zero, a general protection fault */
	{"sys: trap: invalid opcode",		SIGILL},
	{"sys: trap: unknown",			SIGILL},	/* 9space: arm64's undefined instruction (arm64/trap.c, EC 0: udf, SpiderMonkey's wasm trap) */
	{"sys: trap: divide error",		SIGFPE},
	{"sys: trap: general protection violation",	SIGSEGV},
	{"abort",				SIGABRT},
	{"sys: fp:",				SIGFPE},
	{"kill",				SIGKILL},	/* 9space: first: what kill(2) sends (_sigstring), kill(1)'s word; exec(2) keeps it */
	{"exit",				SIGKILL},
	{"die",					SIGKILL},
	{"sys: trap: fault",			SIGSEGV},	/* 9front next generation: 9front's page faults (port/fault.c: "sys: trap: fault read addr=...") */
	{"sys: trap: bus error",		SIGSEGV},
	{"sys: trap: address error",		SIGSEGV},
	{"sys: trap: TLB",			SIGSEGV},
	{"sys: write on closed pipe",		SIGPIPE},
	{"term",				SIGTERM},
	{"usr1",				SIGUSR1},
	{"usr2",				SIGUSR2},
	{"virtual alarm",			SIGVTALRM},
	{"profiling alarm",			SIGPROF},
	{"sys: bad sys call",			SIGSYS},
	{"sys: breakpoint",			SIGTRAP},
	{"winch",				SIGWINCH},	/* 9space: ptyfs, to the processes that asked */
};
#define NSIGTAB ((sizeof sigtab)/(sizeof (sigtab[0])))

void	(*_sighdlr[MAXSIG+1])(int, char*, Ureg*); /* 0 initialized: SIG_DFL */

/*
 * 9front-ng: sigaction's SA_SIGINFO handlers: the signal's APE handler is
 * siginfotramp, which gives them si_signo and, from a fault's note
 * ("sys: trap: fault read addr=0x..."), si_addr
 */
static void	(*sigaction3[MAXSIG+1])(int, siginfo_t*, void*);

/*
 * 9space: the note's text for the handler.  notetramp resumes the handler
 * by noted(NSAVE), which passes no message: the one notecont gets is what
 * lay on the stack.  _notehandler keeps each proc's last note here (by
 * its pid; procs of a program may take notes at once), siginfotramp reads
 * it before anything in the handler can trap again.
 */
enum { Nnotemsg = 64 };
static struct {
	int	pid;
	char	msg[ERRMAX];
} notemsg[Nnotemsg];

static void
savenotemsg(char *msg)
{
	int pid, i;

	pid = _procpid();
	i = (unsigned)pid % Nnotemsg;
	notemsg[i].pid = 0;
	strncpy(notemsg[i].msg, msg, ERRMAX-1);
	notemsg[i].msg[ERRMAX-1] = 0;
	notemsg[i].pid = pid;
}

static char*
lastnotemsg(void)
{
	int pid, i;

	pid = _procpid();
	i = (unsigned)pid % Nnotemsg;
	return notemsg[i].pid == pid ? notemsg[i].msg : 0;
}

static void
siginfotramp(int sig, char *msg, Ureg *u)
{
	siginfo_t si;
	char *a;

	(void)msg;	/* not the note's: see savenotemsg */
	memset(&si, 0, sizeof si);
	si.si_signo = sig;
	if((msg = lastnotemsg()) != 0 && (a = strstr(msg, "addr=")) != 0)
		si.si_addr = (void*)strtoull(a+5, 0, 0);
	(*sigaction3[sig])(sig, &si, u);
}

/*
 * 9space: SIGWINCH.  ptyfs posts the note "winch" when the terminal's size
 * changes, but only to the processes that asked for it: a native program
 * in the same window (rc) would die of a note it does not know.  A process
 * that catches SIGWINCH says so in its terminal's ptyctl ("IOW winch pid
 * on"), and takes it back when it no longer does or execs (the new
 * program may be a native one); a forked child that catches it says so
 * for itself.
 */
static int winchon;

static void
winchtell(int on)
{
	char buf[48];
	int i, c, n;

	for(i = 0; i < 3; i++){
		if((c = _ptyctl(i, 1)) < 0)	/* OWRITE */
			continue;
		n = snprintf(buf, sizeof buf, "IOW winch %d %s", _procpid(), on ? "on" : "off");
		_WRITE(c, buf, n);
		_CLOSE(c);
		break;
	}
	winchon = on;
}

static void
winchset(void (*f)(int, char*, Ureg*))
{
	int on;

	on = f != SIG_DFL && f != SIG_IGN && f != SIG_ERR;
	if(on != winchon)
		winchtell(on);
}

/* fork's child: its own registration, if it catches SIGWINCH */
void
_winchfork(void)
{
	winchon = 0;
	winchset(_sighdlr[SIGWINCH]);
}

/* before exec: the program after may not catch it */
void
_winchexec(void)
{
	if(winchon)
		winchtell(0);
}

void
(*signal(int sig, void (*func)(int, char*, Ureg*)))(int, char*, Ureg*)
{
	void(*oldf)(int, char*, Ureg*);

	if(sig <= 0 || sig > MAXSIG){
		errno = EINVAL;
		return SIG_ERR;
	}
	oldf = _sighdlr[sig];
	if(sig == SIGKILL)
		return oldf;	/* can't catch or ignore SIGKILL */
	_sighdlr[sig] = func;
	if(sig == SIGWINCH)
		winchset(func);
	return oldf;
}

/* BAD CODE - see /sys/src/ape/lib/ap/$objtype/setjmp.s for real code
int
sigsetjmp(sigjmp_buf buf, int savemask)
{
	int r;

	buf[0] = savemask;
	buf[1] = the mask;
	return setjmp(&buf[2]);
}
*/

/*
 * BUG: improper handling of process signal mask
 */
int
sigaction(int sig, const struct sigaction *act, struct sigaction *oact)	/* GCC port: types as in the prototype, kencc ignored the difference */
{
	if(sig <= 0 || sig > MAXSIG || sig == SIGKILL){
		errno = EINVAL;
		return -1;
	}
	if(oact){
		oact->sa_handler = _sighdlr[sig];
		oact->sa_mask = 0;
		oact->sa_flags = 0;
		oact->sa_sigaction = 0;
		if(_sighdlr[sig] == siginfotramp){
			oact->sa_handler = 0;
			oact->sa_sigaction = sigaction3[sig];
			oact->sa_flags = SA_SIGINFO;
		}
	}
	if(act){
		if((act->sa_flags & SA_SIGINFO) && act->sa_sigaction != 0){
			sigaction3[sig] = act->sa_sigaction;
			_sighdlr[sig] = siginfotramp;
		}else
			_sighdlr[sig] = act->sa_handler;
		if(sig == SIGWINCH)
			winchset(_sighdlr[sig]);
	}
	return 0;
}

/* GCC port: handlers run, ever (gnu/epoll.c: epoll_pwait's window between mask and wait) */
int _sigdelivered;

/*
 * 9space: APE in a native program (gnu/native.c: Rust's std on the native
 * libc) takes no notes, the program's handler stays; a trap there never
 * reached APE's handlers, so SpiderMonkey's wasm traps (sigaction, SIGILL
 * and SIGSEGV with the Ureg as the context) killed the program.  native.c
 * registers this with the native libc's atnotify: a trap's note (sys: trap,
 * sys: fp) for which APE has a handler runs it here, in the note handler,
 * with the Ureg (what it changes, noted(NCONT) resumes with); any other note
 * is left to the program's handlers.
 */
int
_apetrapnote(void *u, char *msg)
{
	void (*f)(int, char*, Ureg*);
	int i;

	if(strncmp(msg, "sys: trap:", 10) != 0 && strncmp(msg, "sys: fp:", 8) != 0)
		return 0;
	for(i = 0; i < NSIGTAB; i++)
		if(strncmp(msg, sigtab[i].msg, strlen(sigtab[i].msg)) == 0){
			f = _sighdlr[sigtab[i].num];
			if(f == SIG_DFL || f == SIG_ERR || f == SIG_IGN)
				return 0;
			savenotemsg(msg);
			(*f)(sigtab[i].num, msg, (Ureg*)u);
			return 1;
		}
	return 0;
}

#ifdef __GNUC_MINOR__
extern void _finishmain(char*);	/* _exit.c */
extern void __pthread_killthreads(void) __attribute__((weak));	/* gnu/pthread.c, if linked (as _exit.c) */
extern void __killcopies(void) __attribute__((weak));	/* gnu/buf.c */
#endif

/* this is registered in _envsetup */
int
_notehandler(void *u, char *msg)	/* GCC port: types as in the prototype, kencc ignored the difference */
{
	int i;
	void(*f)(int, char*, Ureg*);
	extern void _doatexits(void);	/* in stdio/exit.c */

	if(_finishing)
		_finish(0, 0);
	/* GCC port: a write with MSG_NOSIGNAL (gnu/nosigpipe.c): it only fails */
	if(strncmp(msg, "sys: write on closed pipe", 25) == 0){
		extern int __nosigpipe(void);

		if(__nosigpipe()){
			_NOTED(0);
			return 0;
		}
	}
	for(i = 0; i<NSIGTAB; i++){
		if(strncmp(msg, sigtab[i].msg, strlen(sigtab[i].msg)) == 0){
			f = _sighdlr[sigtab[i].num];
#ifdef __GNUC_MINOR__
			/* 9space: blocked: kept until it is not (a trap never is) */
			if((strncmp(msg, "sys: ", 5) != 0 || sigtab[i].num == SIGPIPE) && __sigheld(sigtab[i].num)){
				_NOTED(0);
				return 0;
			}
#endif
			if(f == SIG_DFL && (sigtab[i].num == SIGCHLD || sigtab[i].num == SIGWINCH)){	/* GCC port: POSIX's default: ignored */
				_NOTED(0);
				return 0;
			}
			if(f == SIG_DFL || f == SIG_ERR)
				break;
			if(f != SIG_IGN) {
				_sigdelivered++;	/* GCC port: gnu/epoll.c's epoll_pwait looks */
				savenotemsg(msg);
				_notetramp(sigtab[i].num, f, u);
				/* notetramp is machine-dependent; doesn't return to here */
			}
			_NOTED(0); /* NCONT */
			return 0;
		}
	}
	/*
	 * the note's default: the process ends at once, without its atexit
	 * functions, as POSIX (9space: 9front ran them, except for SIGKILL's
	 * notes; a program killed after its GPU driver died waited in Mesa's
	 * for ever, and so did a child of a program with threads killed
	 * between fork and exec), but with its other procs: the threads and
	 * the copy procs of read buffering
	 */
#ifdef __GNUC_MINOR__
	if(__killcopies)
		__killcopies();
	if(__pthread_killthreads)
		__pthread_killthreads();	/* 9space: the program's other threads end too, as _exit ends them (a killed vkcube's threads kept its memory) */
	_finishmain(msg);
#else
	if(i == NSIGTAB || sigtab[i].num != SIGKILL)
		_doatexits();
#endif
	_NOTED(1); /* NDFLT */
	return 0;
}

int
_stringsig(char *nam)
{
	int i;

	for(i = 0; i<NSIGTAB; i++)
		if(strncmp(nam, sigtab[i].msg, strlen(sigtab[i].msg)) == 0)
			return sigtab[i].num;
	return 0;
}

char *
_sigstring(int sig)
{
	int i;

	for(i=0; i<NSIGTAB; i++)
		if(sigtab[i].num == sig)
			return sigtab[i].msg;
	return "unknown signal";
}
