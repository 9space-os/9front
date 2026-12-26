#include	"u.h"
#include	"../port/lib.h"
#include	"mem.h"
#include	"dat.h"
#include	"fns.h"
#include	"../port/error.h"

/* Qid is (2*fd + (file is ctl))+1 */

static int
dupgen(Chan *c, char *, Dirtab*, int, int s, Dir *dp)
{
	Fgrp *fgrp = up->fgrp;
	Chan *f;
	static int perm[] = { 0400, 0200, 0600, 0 };
	int p;
	Qid q;

	if(s == DEVDOTDOT){
		devdir(c, c->qid, ".", 0, eve, 0555, dp);
		return 1;
	}
	if(s == 0)
		return 0;
	s--;
	if(s/2 > fgrp->maxfd)
		return -1;
	if((f=fgrp->fd[s/2]) == nil)
		return 0;
	if(s & 1){
		p = 0600;
		sprint(up->genbuf, "%dctl", s/2);
	}else{
		p = perm[f->mode&3];
		sprint(up->genbuf, "%d", s/2);
	}
	mkqid(&q, s+1, 0, QTFILE);
	devdir(c, q, up->genbuf, 0, eve, p, dp);
	return 1;
}

static void
fdcloexec(int fd, int on)
{
	Fgrp *f;

	f = up->fgrp;
	lock(&f->Lock);
	if(fd > f->maxfd || f->fd[fd] == nil){
		unlock(&f->Lock);
		error(Ebadfd);
	}
	if(on)
		f->flag[fd] |= CCEXEC;
	else
		f->flag[fd] &= ~CCEXEC;
	unlock(&f->Lock);
}

/*
 * 9space: writes to the file fd is open on do not wait (all its
 * descriptors: the flag is the open file's)
 */
static void
fdnonblock(int fd, int on)
{
	Chan *c;

	c = fdtochan(fd, -1, 0, 1);
	if(on)
		c->flag |= CNONBLOCK;
	else
		c->flag &= ~CNONBLOCK;
	cclose(c);
}

/* 9space: devip's iproom, if the kernel has it */
int (*netroom)(Chan*);

/* 9space: the end for the reader at a pipe's other side; what it wrote is still read there */
static void
fdshutdown(int fd)
{
	Chan *c;
	int ok;

	c = fdtochan(fd, OWRITE, 0, 1);
	ok = devtab[c->type]->dc == '|' && pipeshutdown(c);
	cclose(c);
	if(!ok)
		error(Ebadctl);
}

/*
 * 9space: what there is to read at fd, a pipe's end: Fddata asks, Fdwait
 * waits for it, both leave it there; Fdtake reads it and Fdpeek a copy, without waiting
 */
enum {
	Fddata = 1,
	Fdwait,
	Fdtake,
	Fdpeek,
};

static long
fddata(int fd, int op, void *va, long n)
{
	Chan *c;
	Queue *q;

	c = fdtochan(fd, OREAD, 0, 1);
	if(waserror()){
		cclose(c);
		nexterror();
	}
	if(devtab[c->type]->dc != '|' || (q = pipequeue(c)) == nil)
		error(Ebadctl);
	switch(op){
	case Fdwait:
		qwaitdata(q);
		n = 0;
		break;
	case Fdtake:
		n = qreadnb(q, va, n);
		break;
	case Fdpeek:
		n = qpeek(q, va, n);
		break;
	default:
		n = qdata(q);
		if(n < 0)
			error(Ehungup);
		if(n > 0)
			n = 0;
		else
			error(Ewouldblock);
		break;
	}
	if(op == Fdtake || op == Fdpeek){
		if(n == 0)
			error(Ewouldblock);
		if(n < 0)
			n = 0;	/* the end */
	}
	cclose(c);
	poperror();
	return n;
}

/* 9space: fail if a write to fd would wait for its reader; pipes and connections know */
static void
fdroom(int fd)
{
	Chan *c;
	int dc, ok, known;

	c = fdtochan(fd, OWRITE, 0, 1);
	dc = devtab[c->type]->dc;
	ok = known = 1;
	if(dc == '|')
		ok = piperoom(c);
	else if(dc == 'I' && netroom != nil)
		ok = netroom(c);
	else
		known = 0;
	cclose(c);
	if(!known)
		error(Ebadctl);
	if(!ok)
		error(Ewouldblock);
}

static Chan*
dupattach(char *spec)
{
	return devattach('d', spec);
}

static Walkqid*
dupwalk(Chan *c, Chan *nc, char **name, int nname)
{
	return devwalk(c, nc, name, nname, (Dirtab *)0, 0, dupgen);
}

static int
dupstat(Chan *c, uchar *db, int n)
{
	return devstat(c, db, n, (Dirtab *)0, 0L, dupgen);
}

static Chan*
dupopen(Chan *c, int omode)
{
	Chan *f;
	int fd, twicefd;

	if(omode & ORCLOSE)
		error(Eperm);
	if(c->qid.type & QTDIR){
		if(omode != 0)
			error(Eisdir);
		c->mode = 0;
		c->flag |= COPEN;
		c->offset = 0;
		return c;
	}
	if(c->qid.type & QTAUTH)
		error(Eperm);
	twicefd = c->qid.path - 1;
	fd = twicefd/2;
	if((twicefd & 1)){
		/* ctl file */
		f = c;
		f->aux = nil;	/* 9space: Fdtake, Fdpeek: what its reads give */
		f->mode = openmode(omode);
		f->flag |= COPEN;
		f->offset = 0;
	}else{
		/* fd file */
		f = fdtochan(fd, openmode(omode), 0, 1);
		cclose(c);
	}
	return f;
}

static void
dupclose(Chan*)
{
}

static long
dupread(Chan *c, void *va, long n, vlong offset)
{
	char *a = va;
	char buf[256];
	int fd, twicefd;

	if(c->qid.type == QTDIR)
		return devdirread(c, a, n, (Dirtab *)0, 0L, dupgen);
	twicefd = c->qid.path - 1;
	fd = twicefd/2;
	if(twicefd & 1){
		if(c->aux != nil)
			return n > 0 ? fddata(fd, (int)(uintptr)c->aux, va, n) : 0;
		c = fdtochan(fd, -1, 0, 1);
		procfdprint(c, fd, buf, sizeof buf);
		cclose(c);
		return readstr((ulong)offset, va, n, buf);
	}
	panic("dupread");
}

static long
dupwrite(Chan *c, void *a, long n, vlong)
{
	int twicefd;

	twicefd = c->qid.path - 1;
	if(c->qid.type == QTDIR || (twicefd & 1) == 0)
		error(Eperm);
	if(n == 7 && memcmp(a, "cloexec", 7) == 0)	/* 9space: as open's OCEXEC, later */
		fdcloexec(twicefd/2, 1);
	else if(n == 9 && memcmp(a, "nocloexec", 9) == 0)
		fdcloexec(twicefd/2, 0);
	else if(n == 8 && memcmp(a, "nonblock", 8) == 0)
		fdnonblock(twicefd/2, 1);
	else if(n == 5 && memcmp(a, "block", 5) == 0)
		fdnonblock(twicefd/2, 0);
	else if(n == 4 && memcmp(a, "data", 4) == 0)
		fddata(twicefd/2, Fddata, nil, 0);
	else if(n == 8 && memcmp(a, "waitdata", 8) == 0)
		fddata(twicefd/2, Fdwait, nil, 0);
	else if(n == 4 && memcmp(a, "take", 4) == 0)
		c->aux = (void*)Fdtake;
	else if(n == 4 && memcmp(a, "peek", 4) == 0)
		c->aux = (void*)Fdpeek;
	else if(n == 4 && memcmp(a, "room", 4) == 0)
		fdroom(twicefd/2);
	else if(n == 8 && memcmp(a, "shutdown", 8) == 0)
		fdshutdown(twicefd/2);
	else
		flockctl(twicefd/2, a, n);	/* 9space: file locks (flock.c) */
	return n;
}

Dev dupdevtab = {
	'd',
	"dup",

	devreset,
	devinit,
	devshutdown,
	dupattach,
	dupwalk,
	dupstat,
	dupopen,
	devcreate,
	dupclose,
	dupread,
	devbread,
	dupwrite,
	devbwrite,
	devremove,
	devwstat,
};
