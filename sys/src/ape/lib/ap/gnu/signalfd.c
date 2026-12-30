/*
 * 9space: Linux's signalfd for APE: a pipe, and a thread that waits for the
 * set's signals as sigwait does (sigmask.c) and writes a record for each.
 * The program blocks the signals, as for Linux's. Of a record's fields:
 * ssi_signo and, for SIGCHLD, the child that ended last (signals do not
 * queue: waitid or waitpid tell of the others).
 * A closed one's thread is told at the next signalfd; a signal it takes
 * before goes back to the program. A fork's child has the descriptor, but no
 * thread: it reads nothing new there.
 */
#define _PLAN9_SOURCE
#define _RESEARCH_SOURCE
#include <pthread.h>
#include <errno.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include <sys/signalfd.h>
#include "../plan9/lib.h"

typedef struct Sfd Sfd;
struct Sfd {
	int	fd;
	int	w;	/* its pipe's other end */
	unsigned long	gen;	/* fd's __fdgen: another one, fd was closed */
	sigset_t	set;
	int	quit;
	int	pid;	/* the thread's proc; 0: not there yet */
	int	owner;	/* the program's: a fork's child has no thread */
	Sfd	*next;
};

extern unsigned long __fdgen(int);	/* plan9/close.c */
extern int __mkpipe(int*, int);	/* epoll.c */
extern int __sigwaitfd(const sigset_t*, int*);	/* sigmask.c */
extern void __sigwake(int);
extern void __sigchld_want(void);	/* sigchld.c */
extern void __sigchld_last(int*, int*);

#define BIT(sig)	(2L<<(sig))

static pthread_mutex_t lk = PTHREAD_MUTEX_INITIALIZER;
static Sfd *sfds;

static void *
serve(void *a)
{
	Sfd *s;
	struct signalfd_siginfo si;
	sigset_t all;
	int sig, st, closed;

	s = a;
	all = ~0L;
	sigprocmask(SIG_SETMASK, &all, NULL);	/* no handler runs here */
	__atomic_store_n(&s->pid, _procpid(), __ATOMIC_SEQ_CST);
	while((sig = __sigwaitfd(&s->set, &s->quit)) != 0){
		pthread_mutex_lock(&lk);
		closed = s->quit || s->gen != __fdgen(s->fd);
		pthread_mutex_unlock(&lk);
		if(closed){
			kill(getpid(), sig);
			break;
		}
		memset(&si, 0, sizeof si);
		si.ssi_signo = sig;
		if(sig == SIGCHLD){
			__sigchld_last((int*)&si.ssi_pid, &st);
			if(si.ssi_pid != 0){
				si.ssi_code = WIFEXITED(st) ? CLD_EXITED : CLD_KILLED;
				si.ssi_status = WIFEXITED(st) ? WEXITSTATUS(st) : WTERMSIG(st);
			}
		}
		write(s->w, &si, sizeof si);
	}
	pthread_mutex_lock(&lk);
	s->quit = 2;	/* through: the next signalfd frees it */
	close(s->w);
	pthread_mutex_unlock(&lk);
	return NULL;
}

/* with lk: tell the closed ones' threads, free those that are through */
static void
sweep(void)
{
	Sfd **l, *s;

	for(l = &sfds; (s = *l) != NULL; ){
		if(s->owner != getpid()){	/* the parent's */
			close(s->w);
			*l = s->next;
			free(s);
			continue;
		}
		if(s->quit == 2){
			*l = s->next;
			free(s);
			continue;
		}
		if(s->quit == 0 && s->gen != __fdgen(s->fd)){
			__atomic_store_n(&s->quit, 1, __ATOMIC_SEQ_CST);
			__sigwake(__atomic_load_n(&s->pid, __ATOMIC_SEQ_CST));
		}
		l = &s->next;
	}
}

int
signalfd(int fd, const sigset_t *mask, int flags)
{
	Sfd *s;
	pthread_t t;
	pthread_attr_t a;
	int e;

	if(mask == NULL || (flags & ~(SFD_CLOEXEC|SFD_NONBLOCK)) != 0){
		errno = EINVAL;
		return -1;
	}
	if(*mask & BIT(SIGCHLD))
		__sigchld_want();
	pthread_mutex_lock(&lk);
	sweep();
	if(fd >= 0){	/* another set for one there is */
		for(s = sfds; s != NULL; s = s->next)
			if(s->fd == fd && s->quit == 0)
				break;
		if(s == NULL){
			pthread_mutex_unlock(&lk);
			errno = EINVAL;
			return -1;
		}
		__atomic_store_n(&s->set, *mask, __ATOMIC_SEQ_CST);
		__sigwake(__atomic_load_n(&s->pid, __ATOMIC_SEQ_CST));
		pthread_mutex_unlock(&lk);
		return fd;
	}
	e = ENOMEM;
	if((s = calloc(1, sizeof *s)) == NULL)
		goto Err;
	if((s->fd = __mkpipe(&s->w, flags)) < 0){
		e = errno;
		free(s);
		goto Err;
	}
	s->gen = __fdgen(s->fd);
	s->set = *mask;
	s->owner = getpid();
	pthread_attr_init(&a);
	pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
	pthread_attr_setstacksize(&a, 64*1024);
	e = pthread_create(&t, &a, serve, s);
	pthread_attr_destroy(&a);
	if(e != 0){
		close(s->fd);
		close(s->w);
		free(s);
		goto Err;
	}
	s->next = sfds;
	sfds = s;
	fd = s->fd;
	pthread_mutex_unlock(&lk);
	return fd;
Err:
	pthread_mutex_unlock(&lk);
	errno = e;
	return -1;
}
