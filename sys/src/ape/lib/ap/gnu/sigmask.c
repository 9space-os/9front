/*
 * 9space: POSIX's signal masks, and the signals they hold back: sigprocmask,
 * sigpending, sigsuspend, sigwait, sigwaitinfo, sigtimedwait, pthread_kill
 * (kencc's programs: ../plan9/sigprocmask.c, as 9front's).
 *
 * A mask belongs to a thread, a proc: masks[] has those that block
 * something. A note for a signal its proc blocks (../plan9/signal.c asks
 * __sigheld) is kept in pending, one set for the program, and taken by
 * whoever unblocks the signal or waits for it with sigwait. One for the program
 * comes to main's proc; if main blocks it, it goes on to a thread that does
 * not. A trap is never held back. Signals do not queue: two of a kind are
 * one, as POSIX allows.
 * No locks: a note handler may have interrupted any of this.
 */
#define _PLAN9_SOURCE
#define _RESEARCH_SOURCE
#include "../plan9/lib.h"
#include "../plan9/sys9.h"
#include <errno.h>
#include <signal.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

enum {
	Nmask = 512,
	Nwaiter = 32,
};

#define BIT(sig)	(2L<<(sig))
#define LOAD(p)		__atomic_load_n(p, __ATOMIC_SEQ_CST)
#define STORE(p, v)	__atomic_store_n(p, v, __ATOMIC_SEQ_CST)
#define ANDN(p, v)	__atomic_fetch_and(p, ~(v), __ATOMIC_SEQ_CST)
#define OR(p, v)	__atomic_fetch_or(p, v, __ATOMIC_SEQ_CST)

static struct {
	int	pid;	/* 0: free */
	long	mask;
} masks[Nmask];

static struct {
	int	pid;	/* 0: free */
	long	set;
	int	sem;
} waiters[Nwaiter];

static long pending;

extern int _SEMACQUIRE(int *, int);
extern int _TSEMACQUIRE(int *, unsigned long);
extern int _SEMRELEASE(int *, int);

extern int _sigdelivered;	/* ../plan9/signal.c: handlers run */
extern int __pthread_sigforward(int) __attribute__((weak));	/* pthread.c, if linked */
extern int __apecompat_pthreadpid(struct __pthread *) __attribute__((weak));

long
__sigmaskof(int pid)
{
	int i;

	for(i = 0; i < Nmask; i++)
		if(LOAD(&masks[i].pid) == pid)
			return LOAD(&masks[i].mask);
	return 0;
}

long
__sigmask_get(void)
{
	return __sigmaskof(_procpid());
}

static void
setmask(int pid, long mask)
{
	int i, zero;

	for(i = 0; i < Nmask; i++)
		if(LOAD(&masks[i].pid) == pid){
			STORE(&masks[i].mask, mask);
			if(mask == 0)
				STORE(&masks[i].pid, 0);
			return;
		}
	if(mask == 0)
		return;
	for(i = 0; i < Nmask; i++){
		zero = 0;
		if(__atomic_compare_exchange_n(&masks[i].pid, &zero, -1, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST)){
			STORE(&masks[i].mask, mask);
			STORE(&masks[i].pid, pid);
			return;
		}
	}
}

/* the calling thread's mask; what was held back and is no longer blocked arrives before this returns */
void
__sigmask_set(long mask)
{
	long p, b;
	int sig;

	mask &= ~BIT(SIGKILL);
	setmask(_procpid(), mask);
	p = LOAD(&pending) & ~mask;
	for(sig = 1; p != 0 && sig <= MAXSIG; sig++){
		b = BIT(sig);
		if((p & b) && (ANDN(&pending, b) & b))
			kill(_procpid(), sig);
		p &= ~b;
	}
}

/* a thread began with its maker's mask, or is through (pthread.c) */
void
__sigmask_start(long mask)
{
	setmask(_procpid(), mask);
}

/* fork's child: the forking thread's mask, nothing pending */
void
__sigmask_forkchild(long mask)
{
	memset(masks, 0, sizeof masks);
	memset(waiters, 0, sizeof waiters);
	pending = 0;
	setmask(_procpid(), mask);
}

/* keep a signal for whoever takes it */
void
__sigpend(int sig)
{
	int i;

	OR(&pending, BIT(sig));
	for(i = 0; i < Nwaiter; i++)
		if(LOAD(&waiters[i].pid) > 0 && (LOAD(&waiters[i].set) & BIT(sig)))
			_SEMRELEASE(&waiters[i].sem, 1);
}

/* somebody waits for sig (sigwait, signalfd) */
int
__sigwaited(int sig)
{
	int i;

	for(i = 0; i < Nwaiter; i++)
		if(LOAD(&waiters[i].pid) > 0 && (LOAD(&waiters[i].set) & BIT(sig)))
			return 1;
	return 0;
}

/* a note for sig: 1 if this proc blocks it (then it is kept) */
int
__sigheld(int sig)
{
	if(sig == SIGKILL || !(__sigmask_get() & BIT(sig)))
		return 0;
	if(!__sigwaited(sig) && __pthread_sigforward && __pthread_sigforward(sig))
		return 1;
	__sigpend(sig);
	return 1;
}

int
sigprocmask(int how, sigset_t *set, sigset_t *oset)
{
	long old;

	old = __sigmask_get();
	if(set != NULL)
		switch(how){
		case SIG_BLOCK:
			__sigmask_set(old | *set);
			break;
		case SIG_UNBLOCK:
			__sigmask_set(old & ~*set);
			break;
		case SIG_SETMASK:
			__sigmask_set(*set);
			break;
		default:
			errno = EINVAL;
			return -1;
		}
	if(oset != NULL)
		*oset = old;
	return 0;
}

int
sigpending(sigset_t *set)
{
	*set = LOAD(&pending) & __sigmask_get();
	return 0;
}

int
sigsuspend(const sigset_t *set)
{
	long old;
	int n;

	old = __sigmask_get();
	n = LOAD(&_sigdelivered);
	__sigmask_set(*set);
	/* a handler's note ends the sleep; one that ran before it, the count */
	while(LOAD(&_sigdelivered) == n)
		_SLEEP(20);
	__sigmask_set(old);
	errno = EINTR;
	return -1;
}

/*
 * wait for a signal of set, at most ms (< 0: for ever): the signal, or 0 with
 * errno EAGAIN (time), EINTR (another signal's handler ran). The set
 * counts as blocked meanwhile: POSIX leaves it open what happens if it is not.
 * signalfd's thread (signalfd.c) has quit: its set may change, __sigwake tells
 * it; *quit != 0: 0 with errno ECANCELED
 */
static int
waitsig(const sigset_t *set, long ms, int *quit)
{
	struct timespec ts;
	long long end, left;
	long old, p;
	int i, zero, sig, n, r;

	end = 0;
	if(ms >= 0){
		clock_gettime(CLOCK_MONOTONIC, &ts);
		end = ts.tv_sec*1000LL + ts.tv_nsec/1000000 + ms;
	}
	n = LOAD(&_sigdelivered);
	old = __sigmask_get();
	for(i = 0; i < Nwaiter; i++){
		zero = 0;
		if(__atomic_compare_exchange_n(&waiters[i].pid, &zero, -1, 0, __ATOMIC_SEQ_CST, __ATOMIC_SEQ_CST))
			break;
	}
	if(i == Nwaiter){
		errno = EAGAIN;
		return 0;
	}
	waiters[i].sem = 0;
	STORE(&waiters[i].set, *set);
	STORE(&waiters[i].pid, _procpid());
	setmask(_procpid(), old | (*set & ~BIT(SIGKILL)));
	for(;;){
		if(quit != NULL){
			if(LOAD(quit)){
				sig = 0;
				errno = ECANCELED;
				break;
			}
			STORE(&waiters[i].set, LOAD(set));
		}
		p = LOAD(&pending) & LOAD(set);
		for(sig = 1; sig <= MAXSIG; sig++)
			if((p & BIT(sig)) && (ANDN(&pending, BIT(sig)) & BIT(sig)))
				break;
		if(sig <= MAXSIG)
			break;
		sig = 0;
		if(LOAD(&_sigdelivered) != n){
			errno = EINTR;
			break;
		}
		if(ms < 0)
			r = _SEMACQUIRE(&waiters[i].sem, 1);
		else{
			clock_gettime(CLOCK_MONOTONIC, &ts);
			left = end - (ts.tv_sec*1000LL + ts.tv_nsec/1000000);
			if(left <= 0){
				errno = EAGAIN;
				break;
			}
			r = _TSEMACQUIRE(&waiters[i].sem, left);
		}
		(void)r;	/* a note, a signal, the time: seen above */
	}
	STORE(&waiters[i].pid, 0);
	n = errno;
	__sigmask_set(old);
	errno = n;
	return sig;
}

/* signalfd's thread: the next signal of *set; 0 when *quit */
int
__sigwaitfd(const sigset_t *set, int *quit)
{
	int s;

	while((s = waitsig(set, -1, quit)) == 0)
		if(errno == ECANCELED)
			return 0;
		else if(errno != EINTR)
			_SLEEP(100);	/* too many wait */
	return s;
}

/* the waiting thread pid looks at its set again */
void
__sigwake(int pid)
{
	int i;

	for(i = 0; i < Nwaiter; i++)
		if(LOAD(&waiters[i].pid) == pid)
			_SEMRELEASE(&waiters[i].sem, 1);
}

int
sigwait(const sigset_t *set, int *sig)
{
	int s;

	while((s = waitsig(set, -1, NULL)) == 0)
		if(errno != EINTR)
			return errno;
	*sig = s;
	return 0;
}

int
sigtimedwait(const sigset_t *set, siginfo_t *si, const struct timespec *ts)
{
	int s;

	if(ts != NULL && (ts->tv_sec < 0 || ts->tv_nsec < 0 || ts->tv_nsec >= 1000000000)){
		errno = EINVAL;
		return -1;
	}
	if((s = waitsig(set, ts == NULL ? -1 : ts->tv_sec*1000 + (ts->tv_nsec+999999)/1000000, NULL)) == 0)
		return -1;
	if(si != NULL){
		memset(si, 0, sizeof *si);
		si->si_signo = s;
	}
	return s;
}

int
sigwaitinfo(const sigset_t *set, siginfo_t *si)
{
	return sigtimedwait(set, si, NULL);
}
