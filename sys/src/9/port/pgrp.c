#include	"u.h"
#include	"../port/lib.h"
#include	"mem.h"
#include	"dat.h"
#include	"fns.h"
#include	"../port/error.h"

enum {
	Whinesecs = 10,		/* frequency of out-of-resources printing */
};

Pgrp*
newpgrp(void)
{
	Pgrp *p;

	p = malloc(sizeof(Pgrp));
	if(p == nil)
		error(Enomem);
	p->Ref.ref = 1;
	return p;
}

Rgrp*
newrgrp(void)
{
	Rgrp *r;

	r = malloc(sizeof(Rgrp));
	if(r == nil)
		error(Enomem);
	r->Ref.ref = 1;
	return r;
}

void
closergrp(Rgrp *r)
{
	if(decref(&r->Ref) == 0)
		free(r);
}

void
closepgrp(Pgrp *p)
{
	Mhead **h, **e, *f;

	if(decref(&p->Ref))
		return;

	e = &p->mnthash[MNTHASH];
	for(h = p->mnthash; h < e; h++) {
		while((f = *h) != nil){
			*h = f->hash;
			putmhead(f);
		}
	}
	free(p->index);
	free(p);
}

void
pgrpcpy(Pgrp *to, Pgrp *from, int flag)
{
	Mhead *f, **l, *mh;
	Mount *n, *m;
	int i;

	assert(to != from);
	rlock(&from->ns);
	wlock(&to->ns);
	if(waserror()){
		wunlock(&to->ns);
		runlock(&from->ns);
		nexterror();
	}

	/* always inherit devmask unconditionally */
	memmove(to->devmask, from->devmask, sizeof from->devmask);

	if((flag & RFNAMEG) == 0)
		goto Done;

	to->mountid = from->mountid;
	for(i = 0; i < MNTHASH; i++) {
		l = &to->mnthash[i];
		for(f = from->mnthash[i]; f != nil; f = f->hash) {
			rlock(&f->lock);
			if(waserror()){
				runlock(&f->lock);
				nexterror();
			}
			mh = newmhead(f->from);
			if(waserror()){
				putmhead(mh);
				nexterror();
			}
			if(f->nmount > 1){
				mh->mount = malloc(f->nmount*sizeof(Mount*));
				if(mh->mount == nil)
					error(Enomem);
			}
			for(mh->nmount = 0; mh->nmount < f->nmount; mh->nmount++){
				m = f->mount[mh->nmount];
				n = newmount(m->to, m->mflag, m->spec, m->id);
				mh->mount[mh->nmount] = n;
			}
			runlock(&f->lock);
			poperror();
			poperror();

			*l = mh;
			l = &mh->hash;
		}
	}
Done:
	pgrpupdate(to);
	wunlock(&to->ns);
	runlock(&from->ns);
	poperror();
}

void
pgrpupdate(Pgrp *pg)
{
	free(pg->index);
	pg->index = nil;
	pg->nindex = 0;
}

int
canmount(Pgrp *pgrp)
{
	/*
	 * Devmnt is not usable directly from user procs, so
	 * having it masked is interpreted to block any mounts.
	 */
	return !devmasked(pgrp, devno('M'));
}

int
devmasked(Pgrp *pgrp, int i)
{
	return (pgrp->devmask[i>>3] & 1<<(i&7)) != 0;
}

void
devmask(Pgrp *pg, int invert, char *devs)
{
	uchar mask[sizeof pg->devmask];
	Rune r;
	int i;

	if(invert)
		invert = 0xFF;

	memset(mask, 0, sizeof mask);		
	while(*devs != '\0') {
		devs += chartorune(&r, devs);
		i = devno(r);
		if(i < 0)
			continue;
		mask[i>>3] |= 1<<(i&7);
	}

	wlock(&pg->ns);
	for(i=0; i < sizeof mask; i++)
		pg->devmask[i] |= mask[i] ^ invert;
	wunlock(&pg->ns);
}

Fgrp*
dupfgrp(Fgrp *f)
{
	Fgrp *new;
	Chan *c;
	int i;

	new = malloc(sizeof(Fgrp));
	if(new == nil)
		error(Enomem);
	new->Ref.ref = 1;
	if(f == nil){
		new->nfd = DELTAFD;
		new->fd = malloc(DELTAFD*sizeof(new->fd[0]));
		new->flag = malloc(DELTAFD*sizeof(new->flag[0]));
		if(new->fd == nil || new->flag == nil){
			free(new->flag);
			free(new->fd);
			free(new);
			error(Enomem);
		}
		return new;
	}

	lock(&f->Lock);
	/* Make new fd list shorter if possible, preserving quantization */
	new->nfd = f->maxfd+1;
	i = new->nfd%DELTAFD;
	if(i != 0)
		new->nfd += DELTAFD - i;
	new->fd = malloc(new->nfd*sizeof(new->fd[0]));
	new->flag = malloc(new->nfd*sizeof(new->flag[0]));
	if(new->fd == nil || new->flag == nil){
		unlock(&f->Lock);
		free(new->flag);
		free(new->fd);
		free(new);
		error(Enomem);
	}
	new->maxfd = f->maxfd;
	for(i = 0; i <= f->maxfd; i++) {
		if((c = f->fd[i]) != nil){
			new->fd[i] = c;
			new->flag[i] = f->flag[i];
			incref(&c->Ref);
		}
	}
	unlock(&f->Lock);

	return new;
}

static void closefgrp0(Fgrp*, int);

void
closefgrp(Fgrp *f)
{
	closefgrp0(f, 0);
}

/*
 * 9space: pexit's: the chans whose last reference goes here say so
 * to their devices (CGOING, cclosegoing)
 */
void
closefgrpgoing(Fgrp *f)
{
	closefgrp0(f, 1);
}

static void
closefgrp0(Fgrp *f, int going)
{
	int i;
	Chan *c;

	if(f == nil || decref(&f->Ref))
		return;
	plockfree(f);

	/*
	 * If we get into trouble, forceclosefgrp
	 * will bail us out.
	 */
	up->closingfgrp = f;
	for(i = 0; i <= f->maxfd; i++)
		if((c = f->fd[i]) != nil){
			f->fd[i] = nil;
			if(going)
				cclosegoing(c);
			else
				cclose(c);
		}
	up->closingfgrp = nil;

	free(f->flag);
	free(f->fd);
	free(f);
}

/*
 * Called from interrupted() because up is in the middle
 * of closefgrp and just got a kill ctl message.
 * This usually means that up has wedged because
 * of some kind of deadly embrace with mntclose
 * trying to talk to itself.  To break free, hand the
 * unclosed channels to the close queue.  Once they
 * are finished, the blocked cclose that we've 
 * interrupted will finish by itself.
 */
void
forceclosefgrp(void)
{
	int i;
	Chan *c;
	Fgrp *f;

	if(up->procctl != Proc_exitme || up->closingfgrp == nil){
		print("bad forceclosefgrp call");
		return;
	}

	f = up->closingfgrp;
	for(i = 0; i <= f->maxfd; i++)
		if((c = f->fd[i]) != nil){
			f->fd[i] = nil;
			ccloseqgoing(c);	/* 9space: only an exiting process gets here */
		}
}


Mount*
newmount(Chan *to, int flag, char *spec, uvlong id)
{
	Mount *m;

	if(spec == nil)
		spec = "";
	m = malloc(sizeof(Mount)+strlen(spec));
	if(m == nil)
		error(Enomem);
	m->id = id;
	m->to = to;
	m->mflag = flag;
	incref(&to->Ref);
	strcpy(m->spec, spec);
	setmalloctag(m, getcallerpc(&to));
	return m;
}

void
mountfree(Mount *m)
{
	if(m == nil)
		return;
	ccloseq(m->to);
	free(m);
}

void
resrcwait(char *reason)
{
	static ulong lastwhine;
	ulong now;
	char *p;

	if(up == nil)
		panic("resrcwait: %s", reason);

	p = up->psstate;
	if(reason != nil) {
		if(waserror()){
			up->psstate = p;
			nexterror();
		}
		up->psstate = reason;
		now = seconds();
		/* don't tie up the console with complaints */
		if(now - lastwhine > Whinesecs) {
			lastwhine = now;
			print("%s\n", reason);
		}
	}
	tsleep(&up->sleep, return0, 0, 100+nrand(200));
	if(reason != nil) {
		up->psstate = p;
		poperror();
	}
}
