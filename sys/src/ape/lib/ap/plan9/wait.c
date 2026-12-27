#include "lib.h"
#include <stdlib.h>
#include <sys/wait.h>
#include <sys/time.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <stdio.h>
#include "sys9.h"
#include "dir.h"

/*
 * status not yet collected for processes that have exited
 */
typedef struct Waited Waited;
struct Waited {
	Waitmsg*	msg;
	Waited*	next;
};
static Waited *wd;

static Waitmsg *
lookpid(int pid)
{
	Waited **wl, *w;
	Waitmsg *msg;

	for(wl = &wd; (w = *wl) != nil; wl = &w->next)
		if(pid <= 0 || w->msg->pid == pid){
			msg = w->msg;
			*wl = w->next;
			free(w);
			return msg;
		}
	return 0;
}

static void
addpid(Waitmsg *msg)
{
	Waited *w;

	w = malloc(sizeof(*w));
	if(w == nil){
		/* lost it; what can we do? */
		free(msg);
		return;
	}
	w->msg = msg;
	w->next = wd;
	wd = w;
}

static int
waitstatus(Waitmsg *w)
{
	int r, t;
	char *bp, *ep;

	r = 0;
	t = 0;
	if(w->msg[0]){
		/* message is 'prog pid:string' */
		bp = w->msg;
		while(*bp){
			if(*bp++ == ':')
				break;
		}
		if(*bp == 0)
			bp = w->msg;
		while(*bp == ' ')	/* 9space: "prog pid: string", as the kernel writes it: a signal's name was not known */
			bp++;
		r = strtol(bp, &ep, 10);
		if(*ep == 0){
			if(r < 0 || r >= 256)
				r = 1;
		}else{
			t = _stringsig(bp);
			if(t == 0)
				r = 1;
		}
	}
	return (r<<8) | t;
}

static void
waitresource(struct rusage *ru, Waitmsg *w)
{
	memset(ru, 0, sizeof(*ru));
	ru->ru_utime.tv_sec = w->time[0]/1000;
	ru->ru_utime.tv_usec = (w->time[0]%1000)*1000;
	ru->ru_stime.tv_sec = w->time[1]/1000;
	ru->ru_stime.tv_usec = (w->time[1]%1000)*1000;
}

pid_t
wait(int *status)
{
	return wait4(-1, status, 0, nil);
}

pid_t
waitpid(pid_t wpid, int *status, int options)
{
	return wait4(wpid, status, options, nil);
}

pid_t
wait3(int *status, int options, struct rusage *res)
{
	return wait4(-1, status, options, res);
}

pid_t
wait4(pid_t wpid, int *status, int options, struct rusage *res)
{
	char pname[50];
	Dir *d;
	Waitmsg *w;

	w = lookpid(wpid);
	if(w != nil)
		goto Got;
	/* GCC port: the watcher reads the wait messages, for SIGCHLD or a program with threads (gnu/sigchld.c) */
	{
		extern int __sigchld_watching(int);
		extern Waitmsg *__sigchld_take(int, int, int*);
		int gone;

		if(__sigchld_watching(wpid)){
			w = __sigchld_take(wpid, options & WNOHANG, &gone);
			if(w == nil){
				if(gone){
					errno = ECHILD;	/* no such child left: the reap loop ends */
					return -1;
				}
				return 0;	/* WNOHANG: none has ended yet */
			}
			goto Got;
		}
	}
	if(w == nil){
		extern int __sigchld_none(int);
		int none;

		none = 0;
		for(;;){
			/*
			 * 9space: before each read, a message may be another child's:
			 * the next read blocked
			 */
			if(options & WNOHANG){
				snprintf(pname, sizeof(pname), "/proc/%d/wait", _procpid());
				d = _dirstat(pname);
				if(d != nil && d->length == 0){
					free(d);
					if(none){
						errno = ECHILD;	/* POSIX's error, was 0 */
						return -1;
					}
					if(!__sigchld_none(wpid))
						return 0;
					/* it may have ended just now: its message came before it left /proc */
					none = 1;
					continue;
				}
				free(d);
			}
			w = _WAIT();
			if(w == nil){
				_syserrno();
				return -1;
			}
			{
				extern void __sigchld_reaped(int);

				__sigchld_reaped(w->pid);	/* 9space: no longer a child (gnu/sigchld.c) */
			}
			if(wpid <= 0 || w->pid == wpid)
				break;
			addpid(w);
		}
	}
Got:
	if(res != nil)
		waitresource(res, w);
	if(status != nil)
		*status = waitstatus(w);
	wpid = w->pid;
	free(w);
	return wpid;
}
