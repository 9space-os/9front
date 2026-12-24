/*
 * 9space: advisory file locks, for APE's flock and fcntl; asked for by
 * writes to a descriptor's ctl file (dup(3)).
 *
 * Two kinds, which do not see each other:
 *
 *	flock	the whole file, shared or exclusive.  Held by the open
 *		file (the Chan): dups and forked processes' descriptors
 *		are the same holder; free at the last one's close.
 *	lock	a range of bytes, POSIX's.  Held by the descriptor
 *		table (the Fgrp: a process with its threads, not the
 *		child forked from it; kept over exec); free when any of
 *		its descriptors of that file is closed.
 *
 * Both go with the process, however it ends.  A file is what its server
 * says is one (qid.path) in one attached tree: however often the same
 * /srv file is mounted with the same specifier, it is the same file
 * (Chan.fsid).  The locks are this kernel's: a file server's other
 * machines do not see them.
 */
#include	"u.h"
#include	"../port/lib.h"
#include	"mem.h"
#include	"dat.h"
#include	"fns.h"
#include	"../port/error.h"

typedef struct Flock	Flock;
typedef struct Flwait	Flwait;

struct Flock
{
	Flock	*next;
	void	*owner;			/* Chan (flock) or Fgrp (lock) */
	int	excl;
	ulong	pid;			/* who asked */
	uvlong	start;
	uvlong	end;			/* the last byte */
};

struct Flfile
{
	Flfile	*next;			/* in flhash */
	int	type;
	ulong	dev;			/* 0 if fsid says it */
	ulong	fsid;
	uvlong	path;
	int	nwait;
	Flock	*flocks;
	Flock	*plocks;
};

struct Flwait
{
	Flwait	*next;
	Rendez	r;
	int	woken;
	Flfile	*file;
	void	*owner;			/* an Fgrp that waits */
	void	*holder;		/* for this one */
};

enum
{
	NFLHASH	= 64,
	MAXPLOCK	= 4096,		/* ranges one Fgrp holds */
};

#define	FLEND	(~0ULL>>1)		/* the last byte a file can have */

static struct
{
	QLock;
	Flfile	*hash[NFLHASH];
	Flwait	*wait;
} fl;

static Flfile**
flslot(Chan *c)
{
	Flfile **l, *f;
	ulong dev;

	dev = c->fsid != 0 ? 0 : c->dev;
	for(l = &fl.hash[(ulong)(c->qid.path ^ c->fsid) % NFLHASH]; (f = *l) != nil; l = &f->next)
		if(f->path == c->qid.path && f->fsid == c->fsid && f->dev == dev && f->type == c->type)
			break;
	return l;
}

static Flfile*
flget(Chan *c)
{
	Flfile **l, *f;

	l = flslot(c);
	if((f = *l) == nil){
		f = smalloc(sizeof(Flfile));
		f->type = c->type;
		f->dev = c->fsid != 0 ? 0 : c->dev;
		f->fsid = c->fsid;
		f->path = c->qid.path;
		*l = f;
	}
	return f;
}

/* free f if nothing is left of it */
static void
flput(Flfile *f)
{
	Flfile **l;

	if(f->flocks != nil || f->plocks != nil || f->nwait != 0)
		return;
	for(l = &fl.hash[(ulong)(f->path ^ f->fsid) % NFLHASH]; *l != f; l = &(*l)->next)
		;
	*l = f->next;
	free(f);
}

static void
flwake(Flfile *f)
{
	Flwait *w;

	if(f->nwait == 0)
		return;
	for(w = fl.wait; w != nil; w = w->next)
		if(w->file == f){
			w->woken = 1;
			wakeup(&w->r);
		}
}

static int
flwoken(void *a)
{
	return ((Flwait*)a)->woken;
}

static void
flunwait(Flwait *w)
{
	Flwait **l;

	qlock(&fl.QLock);
	for(l = &fl.wait; *l != w; l = &(*l)->next)
		;
	*l = w->next;
	w->file->nwait--;
}

/*
 * Wait until a lock of f's goes.  Called and returns with fl locked;
 * a note's error leaves it unlocked.
 */
static void
flwait(Flfile *f, void *owner, void *holder)
{
	Flwait w;

	memset(&w, 0, sizeof w);
	w.file = f;
	w.owner = owner;
	w.holder = holder;
	w.next = fl.wait;
	fl.wait = &w;
	f->nwait++;
	qunlock(&fl);

	if(waserror()){
		flunwait(&w);
		flput(f);
		qunlock(&fl);
		nexterror();
	}
	sleep(&w.r, flwoken, &w);
	poperror();
	flunwait(&w);
}

static Flock*
flnew(void *owner, int excl, uvlong start, uvlong end)
{
	Flock *l;

	l = smalloc(sizeof(Flock));
	l->owner = owner;
	l->excl = excl;
	l->pid = up->pid;
	l->start = start;
	l->end = end;
	return l;
}

static Flock*
flconflict(Flock *l, void *owner, int excl, uvlong start, uvlong end)
{
	for(; l != nil; l = l->next)
		if(l->owner != owner && (excl || l->excl) && l->start <= end && start <= l->end)
			return l;
	return nil;
}

/* c's flock goes */
static void
unflock(Chan *c)
{
	Flfile *f;
	Flock **l, *k;

	if((f = c->flock) == nil)
		return;
	for(l = &f->flocks; (k = *l)->owner != c; l = &k->next)
		;
	*l = k->next;
	free(k);
	c->flock = nil;
	flwake(f);
}

static void
flock(Chan *c, int excl, int nb)
{
	Flfile *f;
	Flock *k;

	qlock(&fl.QLock);
	f = flget(c);
	while(flconflict(f->flocks, c, excl, 0, FLEND) != nil){
		if(nb){
			flput(f);
			qunlock(&fl);
			error(Elocked);
		}
		unflock(c);	/* two that hold it shared and want it alone: the one gives way */
		flwait(f, nil, nil);
	}
	if(c->flock == nil){
		k = flnew(c, excl, 0, FLEND);
		k->next = f->flocks;
		f->flocks = k;
		c->flock = f;
	}else{
		for(k = f->flocks; k->owner != c; k = k->next)
			;
		k->pid = up->pid;
		if(k->excl && !excl)
			flwake(f);
		k->excl = excl;
	}
	qunlock(&fl);
}

/* would me wait for itself, if it waited for holder? */
static int
deadlock(Fgrp *me, void *holder)
{
	Flwait *w;
	int i;

	for(i = 0; i < 100; i++){
		if(holder == me)
			return 1;
		for(w = fl.wait; w != nil; w = w->next)
			if(w->owner == holder && holder != nil)
				break;
		if(w == nil)
			return 0;
		holder = w->holder;
	}
	return 0;
}

/* g's locks from start to end go; what sticks out on either side stays */
static void
unplock(Flfile *f, Fgrp *g, uvlong start, uvlong end)
{
	Flock **l, *k, *n;
	int gone;

	gone = 0;
	for(l = &f->plocks; (k = *l) != nil;){
		if(k->owner != g || k->end < start || end < k->start){
			l = &k->next;
			continue;
		}
		gone = 1;
		if(k->start < start && end < k->end){
			n = flnew(g, k->excl, end+1, k->end);
			n->pid = k->pid;
			n->next = k->next;
			k->next = n;
			k->end = start-1;
			g->nplock++;
			break;
		}
		if(k->start < start){
			k->end = start-1;
			l = &k->next;
		}else if(end < k->end){
			k->start = end+1;
			l = &k->next;
		}else{
			*l = k->next;
			free(k);
			g->nplock--;
		}
	}
	if(gone)
		flwake(f);
}

static void
plock(Fgrp *g, Chan *c, int fd, int excl, uvlong start, uvlong end, int nb)
{
	Flfile *f;
	Flock **l, *k;
	int gone;

	qlock(&fl.QLock);
	f = flget(c);
	while((k = flconflict(f->plocks, g, excl, start, end)) != nil){
		if(nb || deadlock(g, k->owner)){
			flput(f);
			qunlock(&fl);
			error(nb ? Elocked : Edeadlock);
		}
		flwait(f, g, k->owner);
	}
	if(g->nplock >= MAXPLOCK){
		flput(f);
		qunlock(&fl);
		error(Emanylocks);
	}
	unplock(f, g, start, end);

	/* one with its neighbours of the same kind */
	for(l = &f->plocks; (k = *l) != nil;){
		if(k->owner == g && k->excl == excl && (k->end+1 == start || end+1 == k->start)){
			if(k->start < start)
				start = k->start;
			else
				end = k->end;
			*l = k->next;
			free(k);
			g->nplock--;
		}else
			l = &k->next;
	}
	k = flnew(g, excl, start, end);
	k->next = f->plocks;
	f->plocks = k;
	g->nplock++;

	/*
	 * Closed by another thread meanwhile: its fdclose took the
	 * locks there were before this one.
	 */
	lock(&g->Lock);
	gone = fd > g->maxfd || g->fd[fd] != c;
	unlock(&g->Lock);
	if(gone){
		unplock(f, g, 0, FLEND);
		flput(f);
		qunlock(&fl);
		error(Ebadfd);
	}
	qunlock(&fl);
}

/* the last reference to c went (chan.c) */
void
flockclose(Chan *c)
{
	Flfile *f;

	if(c->flock == nil)
		return;
	qlock(&fl.QLock);
	f = c->flock;
	unflock(c);
	flput(f);
	qunlock(&fl);
}

/* g has closed a descriptor that was c */
void
plockclose(Fgrp *g, Chan *c)
{
	Flfile *f;

	if(g->nplock == 0)
		return;
	qlock(&fl.QLock);
	if((f = *flslot(c)) != nil){
		unplock(f, g, 0, FLEND);
		flput(f);
	}
	qunlock(&fl);
}

/* g goes */
void
plockfree(Fgrp *g)
{
	Flfile *f, *next;
	int i;

	if(g->nplock == 0)
		return;
	qlock(&fl.QLock);
	for(i = 0; i < NFLHASH; i++)
		for(f = fl.hash[i]; f != nil; f = next){
			next = f->next;
			unplock(f, g, 0, FLEND);
			flput(f);
		}
	qunlock(&fl);
}

static uvlong
flnum(char *s)
{
	char *e;
	uvlong n;

	n = strtoull(s, &e, 0);
	if(*s < '0' || *s > '9' || *e != '\0' || n > FLEND)
		error(Ebadarg);
	return n;
}

/*
 * A write to descriptor fd's ctl file:
 *	flock sh|ex|un [nb]
 *	lock rd|wr|un start length [nb]		(length 0: to the end, however far)
 *	test rd|wr start length			(error: who is in the way)
 */
void
flockctl(int fd, char *a, long n)
{
	Chan *c;
	Cmdbuf *cb;
	Fgrp *g;
	Flfile *f;
	Flock *k;
	uvlong start, end;
	int nb, excl, un;
	char buf[ERRMAX];

	g = up->fgrp;
	c = fdtochan(fd, -1, 0, 1);
	if(waserror()){
		cclose(c);
		nexterror();
	}
	cb = parsecmd(a, n);
	if(waserror()){
		free(cb);
		nexterror();
	}
	nb = cb->nf > 1 && strcmp(cb->f[cb->nf-1], "nb") == 0;
	if(nb)
		cb->nf--;
	if(cb->nf < 2)
		error(Ebadctl);
	un = strcmp(cb->f[1], "un") == 0;
	if(strcmp(cb->f[0], "flock") == 0 && cb->nf == 2){
		excl = strcmp(cb->f[1], "ex") == 0;
		if(!un && !excl && strcmp(cb->f[1], "sh") != 0)
			error(Ebadctl);
		if(un)
			flockclose(c);
		else
			flock(c, excl, nb);
	}else if((strcmp(cb->f[0], "lock") == 0 || strcmp(cb->f[0], "test") == 0) && cb->nf == 4){
		excl = strcmp(cb->f[1], "wr") == 0;
		if(!un && !excl && strcmp(cb->f[1], "rd") != 0)
			error(Ebadctl);
		start = flnum(cb->f[2]);
		end = flnum(cb->f[3]);
		if(end == 0)
			end = FLEND;
		else if(end-1 > FLEND-start)
			error(Ebadarg);
		else
			end += start-1;
		if(cb->f[0][0] == 't'){
			if(un)
				error(Ebadctl);
			buf[0] = '\0';
			qlock(&fl.QLock);
			if((f = *flslot(c)) != nil && (k = flconflict(f->plocks, g, excl, start, end)) != nil)
				snprint(buf, sizeof buf, "%s: %s %llud %llud %lud", Elocked,
					k->excl ? "wr" : "rd", k->start,
					k->end == FLEND ? 0ULL : k->end-k->start+1, k->pid);
			qunlock(&fl);
			if(buf[0] != '\0')
				error(buf);
		}else if(un){
			if(g->nplock != 0){
				qlock(&fl.QLock);
				if((f = *flslot(c)) != nil){
					if(g->nplock >= 2*MAXPLOCK){	/* unlocking splits */
						qunlock(&fl);
						error(Emanylocks);
					}
					unplock(f, g, start, end);
					flput(f);
				}
				qunlock(&fl);
			}
		}else{
			fdtochan(fd, excl ? OWRITE : OREAD, 0, 0);	/* open for it? */
			plock(g, c, fd, excl, start, end, nb);
		}
	}else
		error(Ebadctl);
	poperror();
	free(cb);
	poperror();
	cclose(c);
}
