/*
 * POSIX's SIGCHLD for APE, which Plan 9 does not send: a program with a
 * handler for it gets, at its first fork, a watcher thread that reads the
 * forking proc's wait messages (/proc/n/wait: it waits while there are
 * none, also when there are no children), keeps them and, while there
 * is a handler, posts the note "child" to that proc (plan9/signal.c:
 * SIGCHLD; its default, as POSIX's, is to ignore it, and an ignored one
 * interrupts no system call: no note then). wait4 (plan9/wait.c) takes them from here then, as
 * only one may read the wait messages (await would fail: "in use").
 * 9space: a program with threads has the watcher too, from the first wait
 * on: fork makes its children main's (rfork's RFLEADER), and any thread
 * may wait for any of them, as POSIX. On 9front's kernel, without
 * RFLEADER, a thread's children are its own and only it waits for them.
 * The watcher goes with the program (pthread's exit) and before
 * an exec (plan9/execve.c): the new program's children are its own.
 */
#define _PLAN9_SOURCE
#define _RESEARCH_SOURCE
#include <pthread.h>
#include <stdint.h>
#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <stdio.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <dirent.h>
#include "../plan9/lib.h"
#include "../plan9/sys9.h"

extern Waitmsg *_parsewait(char *);
extern int __pthread_mainpid(void), __pthread_threaded(void);

typedef struct Msg Msg;
struct Msg {
	Waitmsg	*w;
	Msg	*next;
};

static pthread_mutex_t lk = PTHREAD_MUTEX_INITIALIZER;
static int watched;	/* the proc whose children are watched; 0: none */
static int watcher;	/* the watcher's proc */
static pthread_cond_t more = PTHREAD_COND_INITIALIZER;	/* a message came */

/*
 * the children each proc forked, whose wait message has not come (the
 * watcher's, or wait's own read of it: __sigchld_reaped): with none of
 * the watched proc's (or not pid among them) and no message kept, wait
 * is ECHILD, as the kernel's await says "no living children"
 * (/proc/n/wait just blocks then). Kept from the first fork on, so the
 * children forked before the handler was set are known too; a forked
 * child's copy holds its parent's, which its own pid leaves out.
 */
typedef struct Kid Kid;
struct Kid {
	int	parent;
	int	pid;
};
static Kid *kids;
static int nkids, akids;

/* with lk: pid's entry among parent's children, or -1 */
static int
kidat(int parent, int pid)
{
	int i;

	for(i = 0; i < nkids; i++)
		if(kids[i].parent == parent && kids[i].pid == pid)
			return i;
	return -1;
}

/* with lk: parent has a child that has not ended */
static int
haskids(int parent)
{
	int i;

	for(i = 0; i < nkids; i++)
		if(kids[i].parent == parent)
			return 1;
	return 0;
}

/*
 * a child whose message came before fork's __sigchld_forked kept it (it
 * exited at once, and fork returns to the parent after rfork): kept
 * here so that addkid does not keep it then (it stayed for ever, and
 * wait never said ECHILD again)
 */
enum { Nearly = 64 };
static Kid early[Nearly];
static int nearly;

/* with lk */
static void
dropkid(int parent, int pid)
{
	int i;

	if((i = kidat(parent, pid)) >= 0){
		kids[i] = kids[--nkids];
		return;
	}
	if(nearly == Nearly)
		memmove(early, early+1, (Nearly-1) * sizeof early[0]), nearly--;
	early[nearly].parent = parent;
	early[nearly].pid = pid;
	nearly++;
}

/* the signal masks and what they hold back: sigmask.c */
extern long __sigmaskof(int);
extern void __sigpend(int);

extern int __sigwaited(int);
extern int _waitstatus(Waitmsg*);	/* plan9/wait.c */

static Msg *msgs, **lastmsg = &msgs;
static int lastpid, laststatus;	/* the child that ended last (signalfd.c) */

/* the note "child" to pid (SIGCHLD) */
static void
post(int pid)
{
	char path[64];
	int fd;

	snprintf(path, sizeof path, "/proc/%d/note", pid);
	if((fd = open(path, O_WRONLY)) >= 0){
		write(fd, "child", 5);
		close(fd);
	}
}

/* with lk: pid is parent's child (no room: not counted, its wait may say ECHILD early) */
static void
addkid(int parent, int pid)
{
	Kid *k;
	int i;

	for(i = 0; i < nearly; i++)
		if(early[i].parent == parent && early[i].pid == pid){
			early[i] = early[--nearly];
			return;	/* ended already, its message is kept or taken */
		}
	if(nkids == akids){
		k = realloc(kids, (akids+16) * sizeof *kids);
		if(k == NULL)
			return;
		kids = k;
		akids += 16;
	}
	kids[nkids].parent = parent;
	kids[nkids].pid = pid;
	nkids++;
}

/* wait read pid's message itself (no watcher then): no longer a child */
void
__sigchld_reaped(int pid)
{
	pthread_mutex_lock(&lk);
	dropkid(_procpid(), pid);
	pthread_mutex_unlock(&lk);
}

/* the parent of pid, by /proc; 0 if there is none */
static int
ppidof(int pid)
{
	char buf[64];
	int fd, n;

	snprintf(buf, sizeof buf, "/proc/%d/ppid", pid);
	if((fd = open(buf, O_RDONLY|O_CLOEXEC)) < 0)
		return 0;
	n = read(fd, buf, sizeof buf - 1);
	close(fd);
	if(n <= 0)
		return 0;
	buf[n] = 0;
	return atoi(buf);
}

/*
 * without the watcher, for wait4's WNOHANG with no message there: this proc has
 * no child pid (<= 0: none at all). One it forked is known; one from before
 * its exec, or of a bare rfork, only the kernel knows.
 */
int
__sigchld_none(int pid)
{
	DIR *d;
	struct dirent *e;
	int me, r;

	me = _procpid();
	pthread_mutex_lock(&lk);
	r = pid > 0 ? kidat(me, pid) >= 0 : haskids(me);
	pthread_mutex_unlock(&lk);
	if(r)
		return 0;
	if(pid > 0)
		return ppidof(pid) != me;
	if((d = opendir("/proc")) == NULL)
		return 0;
	while(!r && (e = readdir(d)) != NULL)
		r = atoi(e->d_name) > 0 && ppidof(atoi(e->d_name)) == me;
	closedir(d);
	return !r;
}

/* a signal is not for the watcher (pthread.c) */
int
__sigchld_iswatcher(int pid)
{
	return watcher == pid;
}

static void *
watch(void *a)
{
	char path[64], buf[512];
	Msg *m;
	Waitmsg *w;
	void (*h)(int, char*, Ureg*);
	int pid, fd, n;

	pid = (int)(intptr_t)a;
	watcher = _procpid();
	snprintf(path, sizeof path, "/proc/%d/wait", pid);
	if((fd = open(path, O_RDONLY|O_CLOEXEC)) < 0)
		return NULL;
	for(;;){
		n = read(fd, buf, sizeof buf - 1);
		if(n <= 0){
			if(n < 0 && errno == EINTR)
				continue;
			_ERRSTR(buf, sizeof buf);
			if(n < 0 && strstr(buf, "in use") != NULL){	/* main is in an await of before the threads */
				_SLEEP(10);
				continue;
			}
			break;	/* the proc is gone */
		}
		buf[n] = 0;
		if((w = _parsewait(buf)) == NULL || (m = malloc(sizeof *m)) == NULL){
			free(w);
			continue;
		}
		m->w = w;
		m->next = NULL;
		pthread_mutex_lock(&lk);
		dropkid(pid, w->pid);
		lastpid = w->pid;
		laststatus = _waitstatus(w);
		*lastmsg = m;
		lastmsg = &m->next;
		pthread_cond_broadcast(&more);
		pthread_mutex_unlock(&lk);
		/* blocked: kept for sigprocmask's unblocking or sigwait (a note would interrupt a system call now) */
		if((__sigmaskof(pid) & (2<<SIGCHLD)) || __sigwaited(SIGCHLD)){
			__sigpend(SIGCHLD);
			continue;
		}
		/* the note only for a handler: an ignored signal must not interrupt a system call */
		h = _sighdlr[SIGCHLD];
		if(h == SIG_DFL || h == SIG_IGN || h == SIG_ERR)
			continue;
		post(pid);
	}
	close(fd);
	return NULL;
}

/* with lk: a watcher for pid's children */
static void
startwatch(int pid)
{
	pthread_t t;
	pthread_attr_t a;

	watched = pid;
	pthread_attr_init(&a);
	pthread_attr_setdetachstate(&a, PTHREAD_CREATE_DETACHED);
	pthread_attr_setstacksize(&a, 64*1024);
	if(pthread_create(&t, &a, watch, (void*)(intptr_t)watched) != 0)
		watched = 0;
	pthread_attr_destroy(&a);
}

/*
 * whose child pid is, which this proc forked: with RFLEADER main's, if
 * the kernel knows it: asked once, of the first child a thread forks
 */
static int
parentof(int pid)
{
	static int leader;	/* 0: not known, 1: main's, -1: the thread's */
	char buf[64];
	int me, fd, n;

	me = _procpid();
	if(__pthread_mainpid() == 0 || me == __pthread_mainpid())
		return me;
	if(leader == 0){
		snprintf(buf, sizeof buf, "/proc/%d/ppid", pid);
		n = -1;
		if((fd = open(buf, O_RDONLY|O_CLOEXEC)) >= 0){
			n = read(fd, buf, sizeof buf - 1);
			close(fd);
		}
		if(n <= 0)
			return __pthread_mainpid();	/* ended already */
		buf[n] = 0;
		leader = atoi(buf) == me ? -1 : 1;
	}
	return leader > 0 ? __pthread_mainpid() : me;
}

/* fork made child pid (in its parent): the watcher, if SIGCHLD is handled and there is none */
void
__sigchld_forked(int pid)
{
	int parent;
	void (*h)(int, char*, Ureg*);

	pthread_mutex_lock(&lk);
	parent = parentof(pid);
	addkid(parent, pid);
	h = _sighdlr[SIGCHLD];
	if(h != SIG_DFL && h != SIG_IGN && h != SIG_ERR && watched == 0)
		startwatch(parent);
	pthread_mutex_unlock(&lk);
}

/* fork's child: no children, and no watcher but its parent's */
void
__sigchld_forkchild(void)
{
	pthread_mutex_init(&lk, NULL);
	pthread_cond_init(&more, NULL);
	watched = watcher = 0;
	nkids = nearly = 0;
	msgs = NULL;	/* not freed: another thread may have been in malloc */
	lastmsg = &msgs;
}

/*
 * 1 if the wait message of pid (<= 0: any child) comes by the watcher:
 * main's children, with SIGCHLD or threads
 */
int
__sigchld_watching(int pid)
{
	int me, r;

	me = _procpid();
	pthread_mutex_lock(&lk);
	if(watched == 0 && __pthread_threaded() && __pthread_mainpid() != 0
	&& (me == __pthread_mainpid() || !(pid > 0 ? kidat(me, pid) >= 0 : haskids(me))))
		startwatch(__pthread_mainpid());
	if(watched == me)
		r = 1;
	else
		r = watched != 0 && watched == __pthread_mainpid()
			&& !(pid > 0 ? kidat(me, pid) >= 0 : haskids(me));
	pthread_mutex_unlock(&lk);
	return r;
}

/*
 * a child's wait message the watcher kept: pid's (<= 0: any); nil if none
 * and nohang, or (*gone set) if no such child is left: ECHILD; else
 * waits for the next. keep: a copy, the message stays (waitid's WNOWAIT; not
 * taken and put back: another thread's wait would see no child meanwhile)
 */
Waitmsg *
__sigchld_take(int pid, int nohang, int keep, int *gone)
{
	Msg **l, *m;
	Waitmsg *w;

	*gone = 0;
	pthread_mutex_lock(&lk);
	for(;;){
		for(l = &msgs; (m = *l) != NULL; l = &m->next)
			if(pid <= 0 || m->w->pid == pid)
				break;
		if(m != NULL)
			break;
		if(pid <= 0 ? !haskids(watched) : kidat(watched, pid) < 0){
			*gone = 1;
			pthread_mutex_unlock(&lk);
			return NULL;
		}
		if(nohang){
			pthread_mutex_unlock(&lk);
			return NULL;
		}
		pthread_cond_wait(&more, &lk);
	}
	if(keep){
		w = malloc(sizeof *w + strlen(m->w->msg) + 1);
		if(w != NULL){
			*w = *m->w;
			w->msg = strcpy((char*)(w+1), m->w->msg);
		}else
			errno = ENOMEM;
		pthread_mutex_unlock(&lk);
		return w;
	}
	*l = m->next;
	if(lastmsg == &m->next)
		lastmsg = l;
	pthread_mutex_unlock(&lk);
	w = m->w;
	free(m);
	return w;
}

/* signalfd wants SIGCHLD: the watcher, also for children forked before */
void
__sigchld_want(void)
{
	pthread_mutex_lock(&lk);
	if(watched == 0)
		startwatch(__pthread_mainpid() != 0 ? __pthread_mainpid() : _procpid());
	pthread_mutex_unlock(&lk);
}

void
__sigchld_last(int *pid, int *status)
{
	pthread_mutex_lock(&lk);
	*pid = lastpid;
	*status = laststatus;
	lastpid = 0;	/* told once */
	pthread_mutex_unlock(&lk);
}

/* an exec: the new program's children are not the old one's watcher's */
void
__sigchld_exec(void)
{
	char path[64];
	int fd;

	if(watched == 0 || watched != _procpid() || watcher == 0)
		return;
	snprintf(path, sizeof path, "/proc/%d/ctl", watcher);
	if((fd = open(path, O_WRONLY)) >= 0){
		write(fd, "kill", 4);
		close(fd);
	}
	watched = 0;
	watcher = 0;
}
