/*
 * 9front-ng (../9front-ui PLAN §12): Linux's epoll, timerfd and eventfd
 * for APE (libwayland's event loop), over poll (buf.c); ppoll; signalfd
 * declared, not there.
 *
 * An epoll descriptor is the read end of a pipe (so that close and dup
 * work as for any descriptor) with a set kept here, by its number;
 * epoll_wait polls the descriptors of the set.  A timerfd is the read end
 * of a pipe too, with a deadline kept here: epoll_wait waits no longer than
 * the earliest deadline in its set and, when one has come, counts the
 * expiration.  The pipe holds one record (8 bytes) while expirations are
 * pending, so that the descriptor is readable as on Linux; read takes the
 * record and returns their count (FD_TIMERFD: plan9/read.c), and
 * timerfd_settime drops them, as Linux's does (libwayland never reads its
 * timerfd: it relies on that).  poll and read keep the timers too (__timerfdpoll,
 * __timerfdwait).  An eventfd
 * is a pipe too, written through eventfd_write.
 */
#define _POSIX_SOURCE
#define _BSD_EXTENSION
#define _PLAN9_SOURCE
#define _LOCK_EXTENSION
#define _RESEARCH_SOURCE
#include <sys/types.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <time.h>
#include <poll.h>

extern void __eventfdmark(int);	/* plan9/write.c */
extern void __timerfdmark(int);	/* plan9/read.c */
extern int __readblock(int, void*, int);
extern unsigned long __fdgen(int);	/* plan9/close.c */
#include <signal.h>
#include <lock.h>
#include <sys/epoll.h>
#include <sys/timerfd.h>
#include <sys/eventfd.h>
#include <sys/signalfd.h>
#include <sys/stat.h>
#include "../plan9/lib.h"

typedef struct Ep Ep;
typedef struct Item Item;
typedef struct Timer Timer;

struct Item {
	int	fd;
	unsigned long	gen;	/* 9space: its __fdgen: closed, it leaves the set */
	uint32_t	events;
	epoll_data_t	data;
};

struct Ep {
	int	fd;	/* this set's descriptor */
	int	w;	/* its pipe's other end */
	Item	*item;
	int	n;
	int	max;
	unsigned long	gen;	/* fd's __fdgen: another one, fd was closed */
	Ep	*next;
};

struct Timer {
	int	fd;	/* the timerfd */
	int	w;	/* its pipe's other end: the expirations go there */
	long long	deadline;	/* ns on CLOCK_MONOTONIC; 0: disarmed */
	long long	interval;
	int	clock;
	int	semaphore;	/* an eventfd with EFD_SEMAPHORE */
	uint64_t	pending;	/* a timerfd's expirations not read; > 0: a record in the pipe */
	unsigned long	gen;	/* fd's __fdgen: another one, fd was closed */
	Timer	*next;
};

static Lock lk;
static Ep *eps;
static Timer *timers;

static long long
now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec*1000000000LL + t.tv_nsec;
}

static long long
tsns(const struct timespec *t)
{
	return t->tv_sec*1000000000LL + t->tv_nsec;
}

static void
nsts(long long ns, struct timespec *t)
{
	t->tv_sec = ns / 1000000000LL;
	t->tv_nsec = ns % 1000000000LL;
}

/* a pipe: the read end for the caller, the write end kept */
static int
mkpipe(int *w, int flags)
{
	int p[2];

	if(pipe(p) < 0)
		return -1;
	if(flags & 02000000)	/* EPOLL_CLOEXEC, TFD_CLOEXEC, EFD_CLOEXEC */
		fcntl(p[0], F_SETFD, FD_CLOEXEC);
	/*
	 * TFD_NONBLOCK, EFD_NONBLOCK: Linux's O_NONBLOCK (04000), not APE's:
	 * without it a read of a timerfd whose expiration timerfd_settime
	 * dropped after epoll_wait saw it waited for ever (foot's delayed
	 * render: typing stopped after a few keys)
	 */
	if(flags & 04000)
		fcntl(p[0], F_SETFL, O_NONBLOCK);
	fcntl(p[1], F_SETFD, FD_CLOEXEC);
	*w = p[1];
	return p[0];
}

static void
freeep(Ep *e)
{
	if(e == NULL)
		return;
	close(e->w);
	free(e->item);
	free(e);
}

static void
freetimer(Timer *t)
{
	close(t->w);
	free(t);
}

/*
 * the set of descriptor fd; with lk. One of an fd that was closed (its
 * generation changed) goes: its pipe's other end with it, else a timer
 * still armed made the socket that got the number readable
 */
static Ep *
findep(int fd, int unlink)
{
	Ep *e, **l;

	for(l = &eps; (e = *l) != NULL; l = &e->next)
		if(e->fd == fd){
			if(e->gen != __fdgen(fd)){
				*l = e->next;
				freeep(e);
				return NULL;
			}
			if(unlink)
				*l = e->next;
			return e;
		}
	return NULL;
}

static Timer *
findtimer(int fd, int unlink)
{
	Timer *t, **l;

	for(l = &timers; (t = *l) != NULL; l = &t->next)
		if(t->fd == fd){
			if(t->gen != __fdgen(fd)){
				*l = t->next;
				freetimer(t);
				return NULL;
			}
			if(unlink)
				*l = t->next;
			return t;
		}
	return NULL;
}

int
epoll_create1(int flags)
{
	Ep *e;
	int fd, w;

	if((e = calloc(1, sizeof *e)) == NULL){
		errno = ENOMEM;
		return -1;
	}
	if((fd = mkpipe(&w, flags)) < 0){
		free(e);
		return -1;
	}
	e->fd = fd;
	e->w = w;
	e->gen = __fdgen(fd);
	lock(&lk);
	freeep(findep(fd, 1));	/* an earlier set whose descriptor was closed */
	e->next = eps;
	eps = e;
	unlock(&lk);
	return fd;
}

int
epoll_create(int size)
{
	if(size <= 0){
		errno = EINVAL;
		return -1;
	}
	return epoll_create1(0);
}

static void
dropclosed(Ep *e)
{
	int i;

	for(i = 0; i < e->n; )
		if(e->item[i].gen != __fdgen(e->item[i].fd))
			e->item[i] = e->item[--e->n];
		else
			i++;
}

int
epoll_ctl(int epfd, int op, int fd, struct epoll_event *ev)
{
	Ep *e;
	Item *it;
	int i;

	if(fcntl(fd, F_GETFD) < 0)	/* 9space */
		return -1;
	lock(&lk);
	if((e = findep(epfd, 0)) == NULL){
		unlock(&lk);
		errno = EBADF;
		return -1;
	}
	dropclosed(e);
	for(i = 0; i < e->n; i++)
		if(e->item[i].fd == fd)
			break;
	switch(op){
	case EPOLL_CTL_ADD:
		if(i < e->n){
			unlock(&lk);
			errno = EEXIST;
			return -1;
		}
		if(e->n == e->max){
			it = realloc(e->item, (e->max*2 + 8) * sizeof *it);
			if(it == NULL){
				unlock(&lk);
				errno = ENOMEM;
				return -1;
			}
			e->item = it;
			e->max = e->max*2 + 8;
		}
		e->item[e->n].fd = fd;
		e->item[e->n].gen = __fdgen(fd);
		e->item[e->n].events = ev->events;
		e->item[e->n].data = ev->data;
		e->n++;
		break;
	case EPOLL_CTL_MOD:
		if(i == e->n){
			unlock(&lk);
			errno = ENOENT;
			return -1;
		}
		e->item[i].events = ev->events;
		e->item[i].data = ev->data;
		break;
	case EPOLL_CTL_DEL:
		if(i == e->n){
			unlock(&lk);
			errno = ENOENT;
			return -1;
		}
		e->item[i] = e->item[--e->n];
		break;
	default:
		unlock(&lk);
		errno = EINVAL;
		return -1;
	}
	unlock(&lk);
	return 0;
}

/* a timer whose time came: its expirations into its pipe; with lk */
static void
fire(Timer *t, long long ns)
{
	uint64_t n;

	n = 1;
	if(t->interval > 0){
		n += (ns - t->deadline) / t->interval;
		t->deadline += n * t->interval;
	}else
		t->deadline = 0;
	if(t->pending == 0)
		write(t->w, &n, sizeof n);	/* the record that makes fd readable */
	t->pending += n;
}

/* timerfd fd: fired if its time has come; ns until it comes, 0: readable, -1: not set */
long long
__timerfdnext(int fd)
{
	Timer *t;
	long long ns, r;

	r = -1;
	lock(&lk);
	if((t = findtimer(fd, 0)) != NULL){
		if(t->deadline != 0 && t->deadline <= (ns = now()))
			fire(t, ns);
		if(t->pending > 0)
			r = 0;
		else if(t->deadline != 0)
			r = t->deadline - now();
		if(t->pending == 0 && t->deadline != 0 && r <= 0)
			r = 1;
	}
	unlock(&lk);
	return r;
}

/* read of timerfd fd, which waits: until its time has come */
int
__timerfdwait(int fd)
{
	struct timespec ts;
	long long ns;

	while((ns = __timerfdnext(fd)) > 0){
		if(ns > 1000000000)
			ns = 1000000000;	/* it may be set anew meanwhile */
		nsts(ns, &ts);
		if(nanosleep(&ts, NULL) < 0)
			return -1;
	}
	return 0;
}

/*
 * read(2) of timerfd fd took the record from its pipe into *v (8 bytes):
 * the count of expirations instead, now none pending (plan9/read.c)
 */
void
__timerfdtake(int fd, uint64_t *v)
{
	Timer *t;

	lock(&lk);
	if((t = findtimer(fd, 0)) != NULL && t->pending > 0){
		*v = t->pending;
		t->pending = 0;
	}
	unlock(&lk);
}

int
epoll_wait(int epfd, struct epoll_event *evs, int max, int ms)
{
	struct pollfd *pf;
	Ep *e;
	Item *items;
	int i, n, r, got;

	if(max <= 0){
		errno = EINVAL;
		return -1;
	}
	lock(&lk);
	if((e = findep(epfd, 0)) == NULL){
		unlock(&lk);
		errno = EBADF;
		return -1;
	}
	dropclosed(e);
	n = e->n;
	items = malloc((n ? n : 1) * sizeof *items);
	pf = malloc((n ? n : 1) * sizeof *pf);
	if(items == NULL || pf == NULL){
		unlock(&lk);
		free(items);
		free(pf);
		errno = ENOMEM;
		return -1;
	}
	memcpy(items, e->item, n * sizeof *items);
	unlock(&lk);
	for(i = 0; i < n; i++){
		pf[i].fd = items[i].fd;
		pf[i].events = items[i].events & (POLLIN|POLLPRI|POLLOUT|POLLRDNORM|POLLRDBAND|POLLWRNORM|POLLWRBAND);
		pf[i].revents = 0;
	}
	r = poll(pf, n, ms);
	if(r < 0){
		free(items);
		free(pf);
		return -1;
	}
	for(i = got = 0; i < n && got < max; i++){
		if(pf[i].revents == 0)
			continue;
		evs[got].events = pf[i].revents & (items[i].events | EPOLLERR | EPOLLHUP);
		if(evs[got].events == 0)
			continue;
		evs[got].data = items[i].data;
		got++;
		if(items[i].events & EPOLLONESHOT){
			struct epoll_event none;

			memset(&none, 0, sizeof none);
			none.data = items[i].data;
			epoll_ctl(epfd, EPOLL_CTL_MOD, items[i].fd, &none);
		}
	}
	free(items);
	free(pf);
	return got;
}

/*
 * epoll_wait with *mask the signal mask meanwhile (foot unblocks its
 * signals so). A handler that runs as the mask opens (a pending SIGCHLD,
 * gnu/sigchld.c) makes it return EINTR at once, as Linux's would.
 */
int
epoll_pwait(int epfd, struct epoll_event *evs, int max, int ms, const sigset_t *mask)
{
	extern int _sigdelivered;	/* plan9/signal.c: handlers run */
	sigset_t old;
	int r, e, n0;

	if(mask == NULL)
		return epoll_wait(epfd, evs, max, ms);
	n0 = _sigdelivered;
	if(sigprocmask(SIG_SETMASK, mask, &old) < 0)
		return -1;
	/* a handler ran as the mask opened (a pending SIGCHLD): as if the wait were interrupted */
	if(_sigdelivered != n0){
		sigprocmask(SIG_SETMASK, &old, NULL);
		errno = EINTR;
		return -1;
	}
	r = epoll_wait(epfd, evs, max, ms);
	e = errno;
	sigprocmask(SIG_SETMASK, &old, NULL);
	errno = e;
	return r;
}

int
timerfd_create(int clock, int flags)
{
	Timer *t, *old;
	int fd, w;

	if(clock != CLOCK_MONOTONIC && clock != CLOCK_REALTIME){
		errno = EINVAL;
		return -1;
	}
	if((t = calloc(1, sizeof *t)) == NULL){
		errno = ENOMEM;
		return -1;
	}
	if((fd = mkpipe(&w, flags)) < 0){
		free(t);
		return -1;
	}
	t->fd = fd;
	t->w = w;
	t->gen = __fdgen(fd);
	t->clock = clock;
	lock(&lk);
	if((old = findtimer(fd, 1)) != NULL)	/* a closed one's */
		freetimer(old);
	t->next = timers;
	timers = t;
	unlock(&lk);
	__timerfdmark(fd);	/* read(fd) gives the count (plan9/read.c) */
	return fd;
}

int
timerfd_settime(int fd, int flags, const struct itimerspec *new, struct itimerspec *old)
{
	Timer *t;
	long long ns, v;
	uint64_t rec;
	int drop;

	lock(&lk);
	if((t = findtimer(fd, 0)) == NULL){
		unlock(&lk);
		errno = EBADF;
		return -1;
	}
	if(new->it_value.tv_nsec < 0 || new->it_value.tv_nsec >= 1000000000 || new->it_value.tv_sec < 0
	|| new->it_interval.tv_nsec < 0 || new->it_interval.tv_nsec >= 1000000000 || new->it_interval.tv_sec < 0){
		unlock(&lk);
		errno = EINVAL;
		return -1;
	}
	ns = now();
	if(old != NULL){
		nsts(t->deadline ? t->deadline - ns : 0, &old->it_value);
		nsts(t->interval, &old->it_interval);
	}
	v = tsns(&new->it_value);
	t->interval = tsns(&new->it_interval);
	if(v == 0)
		t->deadline = 0;
	else if(flags & TFD_TIMER_ABSTIME)
	{	/* the clock's time as now()'s */
		if(t->clock == CLOCK_REALTIME){
			struct timespec ts;

			clock_gettime(CLOCK_REALTIME, &ts);
			v += ns - tsns(&ts);
		}
		t->deadline = v > 0 ? v : 1;
	}
	else
		t->deadline = ns + v;
	/* as Linux: setting a timer drops the expirations not read */
	drop = t->pending > 0;
	t->pending = 0;
	unlock(&lk);
	if(drop)
		__readblock(fd, &rec, sizeof rec);	/* the record is there: no wait */
	return 0;
}

int
timerfd_gettime(int fd, struct itimerspec *cur)
{
	Timer *t;
	long long ns;

	lock(&lk);
	if((t = findtimer(fd, 0)) == NULL){
		unlock(&lk);
		errno = EBADF;
		return -1;
	}
	ns = now();
	nsts(t->deadline ? (t->deadline > ns ? t->deadline - ns : 1) : 0, &cur->it_value);
	nsts(t->interval, &cur->it_interval);
	unlock(&lk);
	return 0;
}

/* another record of eventfd fd, if there is one */
static int
eventmore(int fd, uint64_t *n)
{
	extern int _readbuf(int, void*, int, int);
	struct stat st;

	if(_isdirect(fd))
		return _directread(fd, n, sizeof *n, 1, 0) == sizeof *n;
	if(_fdinfo[fd].flags&FD_BUFFERED)
		return _readbuf(fd, n, sizeof *n, 1) == sizeof *n;
	return fstat(fd, &st) == 0 && st.st_size >= sizeof *n && __readblock(fd, n, sizeof *n) == sizeof *n;
}

/*
 * an eventfd: the read end of a pipe, its other end kept as a timer's
 * (no deadline): eventfd_write writes there, and so does a plain write on
 * the descriptor (FD_EVENTFD: plan9/write.c), as Linux's (a Plan 9 pipe
 * gives what one end writes to the other).  A read takes all the records there are
 * and gives their sum (__eventfdtake), 1 with EFD_SEMAPHORE: the rest goes back.
 */
void
__eventfdtake(int fd, uint64_t *v)
{
	Timer *t;
	uint64_t n;
	int w, sem;

	lock(&lk);
	t = findtimer(fd, 0);
	w = t != NULL ? t->w : -1;
	sem = t != NULL && t->semaphore;
	unlock(&lk);
	if(sem){
		n = *v - 1;
		*v = 1;
		if(n > 0)
			write(w, &n, sizeof n);
		return;
	}
	while(eventmore(fd, &n))
		*v += n;
}

int
eventfd(unsigned int initval, int flags)
{
	Timer *t, *old;
	uint64_t v;
	int fd, w;

	if((t = calloc(1, sizeof *t)) == NULL){
		errno = ENOMEM;
		return -1;
	}
	if((fd = mkpipe(&w, flags)) < 0){
		free(t);
		return -1;
	}
	t->fd = fd;
	t->w = w;
	t->gen = __fdgen(fd);
	t->semaphore = (flags & EFD_SEMAPHORE) != 0;
	lock(&lk);
	if((old = findtimer(fd, 1)) != NULL)
		freetimer(old);
	t->next = timers;
	timers = t;
	unlock(&lk);
	if(initval != 0){
		v = initval;
		write(w, &v, sizeof v);
	}
	__eventfdmark(fd);	/* write(fd) goes to w (plan9/write.c) */
	return fd;
}

/* the other end of eventfd fd's pipe, where a write on fd goes; -1 if none */
int
__eventfdpeer(int fd)
{
	Timer *t;
	int w;

	lock(&lk);
	w = (t = findtimer(fd, 0)) != NULL ? t->w : -1;
	unlock(&lk);
	return w;
}

int
eventfd_read(int fd, eventfd_t *v)
{
	return read(fd, v, sizeof *v) == sizeof *v ? 0 : -1;
}

int
eventfd_write(int fd, eventfd_t v)
{
	Timer *t;
	int w;

	lock(&lk);
	t = findtimer(fd, 0);
	w = t != NULL ? t->w : -1;
	unlock(&lk);
	if(w < 0){
		errno = EBADF;
		return -1;
	}
	return write(w, &v, sizeof v) == sizeof v ? 0 : -1;
}

int
signalfd(int fd, const sigset_t *mask, int flags)
{
	(void)fd;
	(void)mask;
	(void)flags;
	errno = ENOSYS;
	return -1;
}

int
ppoll(struct pollfd *fds, nfds_t n, const struct timespec *ts, const void *sigmask)
{
	extern int _sigdelivered;
	sigset_t old;
	int r, e, ms, n0;

	ms = ts == NULL ? -1 : (int)((tsns(ts) + 999999) / 1000000);
	if(sigmask == NULL)
		return poll(fds, n, ms);
	n0 = _sigdelivered;
	sigprocmask(SIG_SETMASK, (sigset_t *)sigmask, &old);
	if(_sigdelivered != n0){	/* as epoll_pwait */
		r = -1;
		e = EINTR;
	}else{
		r = poll(fds, n, ms);
		e = errno;
	}
	sigprocmask(SIG_SETMASK, &old, NULL);
	errno = e;
	return r;
}
