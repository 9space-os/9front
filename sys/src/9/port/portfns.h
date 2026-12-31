#include	<trace.h>
void		_assert(char*);
void		accounttime(void);
Timer*		addclock0link(void (*)(void), int);
Physseg*	addphysseg(Physseg*);
void		addbootfile(char*, uchar*, ulong);
void		addwatchdog(Watchdog*);
Block*		adjustblock(Block*, int);
void		alarmkproc(void*);
Block*		allocb(int);
int		anyhigher(void);
int		anyready(void);
Image*		attachimage(Chan*, ulong size);
void		attachseg(Proc*, int, Segment*);
ulong		beswal(ulong);
uvlong		beswav(uvlong);
int		blocklen(Block*);
void		bootlinks(void);
void		cachedel(Image*, uintptr);
void		cachepage(Page*, Image*);
void		callwithureg(void(*)(Ureg*));
char*		chanpath(Chan*);
int		canlock(Lock*);
int		canmount(Pgrp*);
int		canpage(Proc*);
int		canqlock(QLock*);
int		canrlock(RWLock*);
void		chandevinit(void);
void		chandevreset(void);
void		chandevshutdown(void);
void		chanfree(Chan*);
void		checkalarms(void);
void		checkpages(void);
void		checkb(Block*, char*);
void		cinit(void);
Chan*		cclone(Chan*);
void		cclose(Chan*);
void		cclosegoing(Chan*);
void		ccloseq(Chan*);
void		ccloseqgoing(Chan*);
void		closequeued(Chan*);
void		closeegrp(Egrp*);
void		closefgrp(Fgrp*);
void		closefgrpgoing(Fgrp*);
void		closepgrp(Pgrp*);
void		closergrp(Rgrp*);
long		clrfpintr(void);
_Noreturn void	cmderror(Cmdbuf*, char*);
int		cmount(Chan*, Chan*, int, char*);
void		confinit(void);
int		consactive(void);
void		(*consdebug)(void);
void		cpushutdown(void);
int		copen(Chan*);
void		cclunk(Chan*);
Chan*		cunique(Chan*);
Block*		concatblock(Block*);
Block*		copyblock(Block*, int);
void		copypage(Page*, Page*);
void		countpagerefs(ulong*, int);
int		cread(Chan*, uchar*, int, vlong);
Chan*		createdir(Mhead*);
void		ctrunc(Chan*);
void		cinvalidate(Chan*);
void		cunmount(Chan*, Chan*);
void		cupdate(Chan*, uchar*, int, vlong, ulong);
ulong		cgen(Chan*);
#define	Nogen	((ulong)~0)	/* 9space: cupdate without a generation check (ulong: 32 bits) */
void		cwrite(Chan*, uchar*, int, vlong);
uintptr		dbgpc(Proc*);
Page*		deadpage(Page*);
long		decref(Ref*);
int		decrypt(void*, void*, int);
void		delay(int);
Proc*		dequeueproc(Schedq*, Proc*);
Segment*	detachseg(Proc*, int);
Chan*		devattach(int, char*);
Block*		devbread(Chan*, long, ulong);
long		devbwrite(Chan*, Block*, ulong);
Chan*		devclone(Chan*);
int		devconfig(int, char *, DevConf *);
Chan*		devcreate(Chan*, char*, int, ulong);
void		devdir(Chan*, Qid, char*, vlong, char*, long, Dir*);
long		devdirread(Chan*, char*, long, Dirtab*, int, Devgen*);
Devgen		devgen;
void		devinit(void);
void		devmask(Pgrp*, int, char*);
int		devmasked(Pgrp*, int);
int		devno(int);
Chan*		devopen(Chan*, int, Dirtab*, int, Devgen*);
void		devpermcheck(char*, ulong, int);
void		devpower(int);
void		devremove(Chan*);
void		devreset(void);
void		devshutdown(void);
int		devstat(Chan*, uchar*, int, Dirtab*, int, Devgen*);
Walkqid*	devwalk(Chan*, Chan*, char**, int, Dirtab*, int, Devgen*);
int		devwstat(Chan*, uchar*, int);
Dir*		dirchanstat(Chan *);
int		donotify(Ureg*);
uintptr		notesp(uintptr);
int		dosyscall(ulong, Sargs*, uintptr*);
void		drawactive(int);
void		drawcmap(void);
void		dtracytick(Ureg*);
void		dumpaproc(Proc*);
void		dumpregs(Ureg*);
void		dumpstack(void);
Fgrp*		dupfgrp(Fgrp*);
void		dupswap(Page*);
void		edfinit(Proc*);
char*		edfadmit(Proc*);
int		edfready(Proc*);
void		edfrecord(Proc*);
void		edfrun(Proc*, int);
void		edfstop(Proc*);
void		edfyield(void);
int		emptystr(char*);
int		encrypt(void*, void*, int);
void		envcpy(Egrp*, Egrp*);
int		eqchan(Chan*, Chan*, int);
int		eqchantdqid(Chan*, int, int, Qid, int);
int		eqqid(Qid, Qid);
_Noreturn void	error(char*);
void		eqlock(QLock*);
uintptr		execregs(uintptr, int, char**, Tos*);
int		elf64magic(uchar*);
long		elf64load(Chan*, uchar*, int, uintptr*, ElfSeg*, long);
void		exhausted(char*);
void		exit(int);
uvlong		fastticks(uvlong*);
uvlong		fastticks2ns(uvlong);
uvlong		fastticks2us(uvlong);
int		fault(uintptr, uintptr, int);
void		faultnote(char*, char*, uintptr);
void		fdclose(int, int);
Chan*		fdtochan(int, int, int, int);
int		findmount(Chan *volatile*, Mhead *volatile*, int, int, Qid);	/* GCC port: namec's c and m (chan.c) */
void		flushmmu(void);
void		flushmmurange(uintptr, uintptr);
void		mmuflushrange(uintptr, uintptr);	/* with MMUFLUSHRANGE: pc64, arm64, riscv64 (fns.h) */
void		flockclose(Chan*);
void		flockctl(int, char*, long);
void		forceclosefgrp(void);
void		forkchild(Proc*, Ureg*);
void		forkret(void);
void		fpunotify(Proc*);
void		fpunoted(Proc*);
void		free(void*);
void		freeb(Block*);
void		freeblist(Block*);
int		freebroken(void);
void		freenote(Note*);
void		freenotes(Proc*);
void		freepages(Page*, Page*, ulong);
void		getcolor(ulong, ulong*, ulong*, ulong*);
uintptr		getmalloctag(void*);
uintptr		getrealloctag(void*);
_Noreturn void	gotolabel(Label*);
char*		getconfenv(void);
void		growbp(Bpool*, int);
long		hostdomainwrite(char*, int);
long		hostownerwrite(char*, int);
void 		(*hwrandbuf)(void*, ulong);
void		hzsched(void);
Block*		iallocb(int);
Block*		iallocbp(Bpool*);
uintptr		ibrk(int, uintptr);
void		ilock(Lock*);
_Noreturn void	interrupted(void);
void		iunlock(Lock*);
ulong		imagecached(void);
ulong		imagereclaim(ulong);
long		incref(Ref*);
void		init0(void);
int		ioalloc(ulong, ulong, ulong, char*);
void		iofree(ulong);
void		iofreetag(ulong, char*);
void		iomapinit(ulong);
int		ioreserve(ulong, ulong, ulong, char*);
int		ioreservewin(ulong, ulong, ulong, ulong, char*);
int		iounused(ulong, ulong);
int		iprint(char*, ...);
void		isdir(Chan*);
int		iseve(void);
int		islo(void);
Segment*	isoverlap(uintptr, uintptr);
Segment*	findseg(Proc*, uintptr);
Physseg*	findphysseg(char*);
Physseg*	getphysseg(char*);	/* 9space: with a reference to its users */
void		putphysseg(Physseg*);
int		delphyssegunused(char*, Ref*);
void	delphysseg(char*);
int		kenter(Ureg*);
void		kexit(Ureg*);
void		kickpager(void);
void		killproc(Proc*,int);
void		kproc(char*, void(*)(void*), void*);
void		kprocchild(Proc*, void (*)(void));
void		(*kproftimer)(uintptr);
void		ksetenv(char*, char*, int);
void		kstrcpy(char*, char*, int);
void		kstrdup(char**, char*);
void		lock(Lock*);
void		logopen(Log*);
void		logclose(Log*);
char*		logctl(Log*, int, char**, Logflag*);
void		logn(Log*, int, void*, int);
long		logread(Log*, void*, ulong, long);
void		log(Log*, int, char*, ...);
Cmdtab*		lookupcmd(Cmdbuf*, Cmdtab*, int);
Page*		lookpage(Image*, uintptr);
#define		MS2NS(n) (((vlong)(n))*1000000LL)
void		machinit(void);
void*		mallocz(ulong, int);
void*		malloc(ulong);
void*		mallocalign(ulong, ulong, long, ulong);
void		mallocsummary(void);
void		memmapdump(void);
uvlong		memmapnext(uvlong, ulong);
uvlong		memmapsize(uvlong, uvlong);
void		memmapadd(uvlong, uvlong, ulong);
uvlong		memmapalloc(uvlong, uvlong, uvlong, ulong);
void		memmapfree(uvlong, uvlong, ulong);
void		microdelay(int);
uvlong		mk64fract(uvlong, uvlong);
void		mkqid(Qid*, vlong, ulong, int);
void		mmurelease(Proc*);
void		mmuswitch(Proc*, int);
Chan*		mntattach(Chan*, Chan*, char*, int);
Chan*		mntauth(Chan*, char*);
int		mntversion(Chan*, char*, int, int);
void		mouseresize(void);
extern void	(*inputactive)(void);
void		mountfree(Mount*);
ulong		ms2tk(ulong);
ulong		msize(void*);
ulong		ms2tk(ulong);
uvlong		ms2fastticks(ulong);
void		mul64fract(uvlong*, uvlong, uvlong);
void		muxclose(Mnt*);
Chan*		namec(char*, int, int, ulong);
_Noreturn void	namelenerror(char*, int, char*);
int		needpages(void*);
Chan*		newchan(void);
Egrp*		newegrp(void);
int		newfd(Chan*, int);
Mhead*		newmhead(Chan*);
Mount*		newmount(Chan*, int, char*, uvlong);
Image*		newimage(ulong);
Page*		newpage(uintptr, QLock*);
Path*		newpath(char*);
Pgrp*		newpgrp(void);
Rgrp*		newrgrp(void);
Proc*		newproc(void);
_Noreturn void	nexterror(void);
Ureg*		notify(Ureg*, char*);
int		noted(Ureg*, Ureg*, int);
FPsave*		notefpsave(Proc*);
ulong		nkpages(Confmem*);
uvlong		ns2fastticks(uvlong);
int		okaddr(uintptr, ulong, int);
int		openmode(ulong);
Block*		packblock(Block*);
Block*		padblock(Block*, int);
void		pageinit(void);
ulong		pagereclaim(Image*);
_Noreturn void	panic(char*, ...);
Cmdbuf*		parsecmd(char *a, int n);
void		pathclose(Path*);
ulong		perfticks(void);
_Noreturn void	pexit(char*, int);
void		pgrpcpy(Pgrp*, Pgrp*, int);
void		plockclose(Fgrp*, Chan*);
void		plockfree(Fgrp*);
void		pgrpupdate(Pgrp*);
ulong		pidalloc(Proc*);
#define		waserror()		setlabel(&up->errlab[up->nerrlab++])
#define		poperror()		up->nerrlab--
void		portcountpagerefs(ulong*, int);
char*		popnote(Ureg*);
int		postnote(Proc*, int, char*, int);
void		postnotepg(ulong, char*, int);
int		pprint(char*, ...);
void		preempted(int);
void		prflush(void);
void		printinit(void);
ulong		procalarm(ulong);
void		procctl(void);
int		procfdprint(Chan*, int, char*, int);
void		procflushseg(Segment*);
void		procflushsegothers(Segment*);
void		procflushpseg(Physseg*);
void		procflushothers(void);
int		procindex(ulong);
void		procinit0(void);
void		procinterrupt(Proc*);
ulong		procpagecount(Proc*);
void		procpriority(Proc*, int, int);
void		procsetuser(char*);
Proc*		proctab(int);
extern void	(*proctrace)(Proc*, Tevent, vlong); 
void		procwired(Proc*, int);
int		pullblock(Block**, int);
Block*		pullupblock(Block*, int);
Block*		pullupqueue(Queue*, int);
int		pushnote(Proc*, Note*);
void		putimage(Image*);
void		putmhead(Mhead*);
void		putmmu(uintptr, uintptr, Page*);
void		putpage(Page*);
void		putseg(Segment*);
void		putstrn(char*, int);
void		putswap(Page*);
ulong		pwait(Waitmsg*);
int		qaddlist(Queue*, Block*);
Block*		qbread(Queue*, int);
long		qbwrite(Queue*, Block*);
Queue*		qbypass(void (*)(void*, Block*), void*);
void		qsetbypass(Queue*, void (*)(void*, Block*));
int		qcanread(Queue*);
void		qclose(Queue*);
int		qconsume(Queue*, void*, int);
Block*		qcopy(Queue*, int, ulong);
int		qdiscard(Queue*, int);
void		qflush(Queue*);
void		qfree(Queue*);
int		qfull(Queue*);
int		qroom(Queue*);
int		qdata(Queue*);
void		qwaitdata(Queue*);
int		qpeek(Queue*, void*, int);
int		qreadnb(Queue*, void*, int);
Queue*		pipequeue(Chan*);
int		qwritenb(Queue*, void*, int);
int		piperoom(Chan*);
int		pipeshutdown(Chan*);
extern int	(*netroom)(Chan*);
Block*		qget(Queue*);
void		qhangup(Queue*, char*);
int		qisclosed(Queue*);
int		qiwrite(Queue*, void*, int);
int		qlen(Queue*);
void		qlock(QLock*);
Queue*		qopen(int, int, void (*)(void*), void*);
int		qpass(Queue*, Block*);
int		qpassnolim(Queue*, Block*);
int		qproduce(Queue*, void*, int);
void		qputback(Queue*, Block*);
long		qread(Queue*, void*, int);
Block*		qremove(Queue*);
void		qreopen(Queue*);
void		qsetlimit(Queue*, int);
void		qunlock(QLock*);
int		qwrite(Queue*, void*, int);
void		qnoblock(Queue*, int);
void		randominit(void);
ulong		randomread(void*, ulong);
void		ramdiskinit(void);
void		rdb(void);
long		readblist(Block*, uchar*, long, ulong);
int		readnum(ulong, char*, ulong, ulong, int);
int		readstr(ulong, char*, ulong, char*);
void		ready(Proc*);
void*		realloc(void *v, ulong size);
void		rebootcmd(int, char**);
void		reboot(void*, void*, ulong);
void		relocateseg(Segment*, uintptr);
void		renameuser(char*, char*);
void		resched(char*);
void		resrcwait(char*);
int		return0(void*);
void		rlock(RWLock*);
long		rtctime(void);
void		runlock(RWLock*);
Proc*		runproc(void);
void		sched(void);
_Noreturn void	schedinit(void);
void		(*screenputs)(char*, int);
void*		secalloc(ulong);
void		secfree(void*);
long		seconds(void);
uintptr		segattach(int, char *, uintptr, uintptr);
int		segflush(void*, uintptr);
int		segfree(void*, uintptr);
int		segpageprot(Segment*, uintptr);
int		segprot(void*, uintptr, int);
void		segclock(uintptr);
long		segio(Segio*, Segment*, void*, long, vlong, int);
Page**		segmap(Segment*, uintptr);
void		segrevoke(Segment*, int);
int		segno(Proc*, Segment*);
void		segpage(Segment*, Page*);
Page*		segpeek(Segment*, uintptr);
int		setcolor(ulong, ulong, ulong, ulong);
void		setkernur(Ureg*, Proc*);
/*
 * GCC port: setlabel() is Plan 9's setjmp-equivalent (gotolabel() is its
 * longjmp) -- it can "return" a second time, with a different register/
 * stack context, via a later call to gotolabel() far away in the code
 * (used for both the scheduler's context switches and, via waserror(),
 * the kernel's structured error handling -- see the #define above).
 * Without returns_twice, GCC's optimizer is free to assume a call
 * returns (at most) once and keep values live across it in registers
 * that gotolabel()'s jump never restores, corrupting arbitrary state
 * the next time execution resumes here via the "second return".
 */
#ifdef __GNUC__
int		setlabel(Label*) __attribute__((returns_twice));
#else
int		setlabel(Label*);
#endif
void		setmalloctag(void*, uintptr);
ulong		setnoteid(Proc*, ulong);
void		setparentpid(Proc*, ulong);
void		setrealloctag(void*, uintptr);
void		setregisters(Ureg*, char*, char*, int);
void		setupwatchpts(Proc*, Watchpt*, int);
char*		skipslash(char*);
void		sleep(Rendez*, int(*)(void*), void*);
void*		smalloc(ulong);
int		splhi(void);
int		spllo(void);
void		splx(int);
void		splxpc(int);
void		srvrenameuser(char*, char*);
void		shrrenameuser(char*, char*);
int		swapcount(uintptr);
int		swapfull(void);
void		syscallfmt(ulong syscallno, uintptr pc, uchar *list);
void		sysretfmt(ulong syscallno, uchar *list, uintptr ret, uvlong start, uvlong stop);
void		timeradd(Timer*);
void		timerdel(Timer*);
void		timersinit(void);
void		timerintr(Ureg*, Tval);
void		timerset(Tval);
ulong		tk2ms(ulong);
#define		TK2MS(x) ((x)*(1000/HZ))
void		todget(vlong*, vlong*, vlong*, vlong*);
void		todsetfreq(vlong);
void		todinit(void);
void		todset(vlong, vlong, int);
Block*		trimblock(Block*, int, int);
void		tsleep(Rendez*, int (*)(void*), void*, ulong);
void		twakeup(Ureg*, Timer *);
int		uartctl(Uart*, char*);
int		uartgetc(void);
void		uartkick(void*);
void		uartmouse(char*, int (*)(Queue*, int), int);
void		uartsetmouseputc(char*, int (*)(Queue*, int));
void		uartputc(int);
void		uartputs(char*, int);
void		uartrecv(Uart*, char);
int		uartstageoutput(Uart*);
void		unbreak(Proc*);
void		uncachepage(Page*);
Chan*		uniondir(Mhead*, int);
long		unionread(Chan*, void*, long);
void		unfreepage(Page*);
void		unlock(Lock*);
uvlong		us2fastticks(uvlong);
void		userinit(void);
uintptr		userpc(void);
long		userwrite(char*, int);
void		validaddr(uintptr, ulong, int);
void		validname(char*, int);
char*		validnamedup(char*, int);
void		validstat(uchar*, int);
void*		vmemchr(void*, int, ulong);
Proc*		wakeup(Rendez*);
int		walk(Chan *volatile*, char**, int, int, volatile int*);	/* GCC port: namec's c and e.nerror (chan.c) */
void		wlock(RWLock*);
void		wunlock(RWLock*);
void*		xalloc(ulong);
void*		xallocz(ulong, int);
void		xfree(void*);
void		xhole(uintptr, uintptr);
void		xinit(void);
int		xmerge(void*, void*);
void*		xspanalloc(ulong, int, ulong);
void		xsummary(void);
void		yield(void);
Page*		fillpage(Page*, int);
void		zeroprivatepages(void);
Segment*	data2txt(Segment*);
Segment*	dupseg(int, int);
Segment*	newseg(int, uintptr, ulong);
Segment*	seg(Proc*, uintptr, int);
Segment*	segbyaddr(Proc*, uintptr);
Segment*	segref(uintptr, int);
void		segunref(Segment*);
Segment*	segslot(Proc*, int);
void		segtabreset(Proc*);
Mgrp*		mgrplock(void);
void		mgrpunlock(Mgrp*);
void		mgrpleave(void);
void		mgrpflush(Mgrp*);
extern int	(*_pagerpa)(Pager*, uintptr, uintptr*);
extern int	(*_pagerwait)(Pager*, uintptr);
extern void	(*_pagerfree)(Pager*);
void		segreserve(Proc*, int);
Segment*	txt2data(Segment*);
void		hnputv(void*, uvlong);
void		hnputl(void*, uint);
void		hnputs(void*, ushort);
uvlong		nhgetv(void*);
uint		nhgetl(void*);
ushort		nhgets(void*);
vlong		nsec(void);
vlong		uptime(void);
ulong		µs(void);
long		lcycles(void);

#pragma varargck argpos iprint	1
#pragma	varargck argpos	panic	1
#pragma varargck argpos pprint	1

/*
 * GCC port: block copies to and from a device's memory (a card's RAM,
 * firmware), mapped volatile by vmap: through memmove and memset as 9front
 * copies them (calls: -fno-builtin keeps register accesses on either side
 * in their place), the device pointer's volatile dropped here, by name.
 */
static inline void
memmovetoio(volatile void *d, void *s, long n)
{
	memmove((void*)(uintptr)d, s, n);
}

static inline void
memmovefromio(void *d, volatile void *s, long n)
{
	memmove(d, (void*)(uintptr)s, n);
}

static inline void
memsetio(volatile void *d, int c, long n)
{
	memset((void*)(uintptr)d, c, n);
}

/*
 * GCC port: a 32-bit device register read gcc cannot narrow. It turns
 * some volatile loads under a mask (mmio[R] & 0xFF stored into a field)
 * into byte loads; an atomic load is one access of the object's width.
 * sys/src/build/host/check/find-narrow-mmio.py finds the loads that need it.
 * kencc never narrows a load: a plain one there.
 */
static inline u32int
mmio32r(volatile u32int *p)
{
#ifdef __GNUC__
	return __atomic_load_n(p, __ATOMIC_RELAXED);
#else
	return *p;
#endif
}
