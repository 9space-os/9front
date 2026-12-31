/*
 * segprottest: 9space's segprot(2), rights of single pages (port/segment.c,
 * port/fault.c): no access, read only, write, execute; never write and
 * execute at once (W^X); code written, made executable, run, written again
 * (the instruction cache); the rights back to the segment's; a system
 * call's access to a page without the right fails the call (no panic); a
 * fork copies the rights, the processes sharing memory see them; segfree
 * keeps them, segbrk's shrinking takes them away; refused for the text
 * and beyond a segment's rights (execute on the stack); rights of a whole
 * segment (a large reservation without access, its accessible part with
 * rights of its own: a wasm memory's guard region); the mappings a process
 * has already: gone from the changed pages at once, in it and in those that
 * share its memory, kept for the others (flushmmurange).  An access that
 * should fault is made in a child, whose note handler exits with the note.
 */
#include <u.h>
#include <libc.h>
#include <atf.h>

enum { Pg = 4096 };

/* what holds; what does not */
#define	ok(...)		atfcheck(nil, 1, __VA_ARGS__)
#define	fail(...)	atfcheck(nil, 0, __VA_ARGS__)

/* a child's note: it exits with it */
static void
trapped(void*, char *msg)
{
	exits(msg);
}

enum {
	Read,
	Write,
	Run,
};

typedef int Fn(void);

static volatile int sink;

/*
 * the access in a child (rfork flags: RFMEM shares the memory); its exit
 * status: "" (no fault) or the note, e.g. "sys: trap: fault write addr=..."
 */
static char*
access1(uchar *p, int how, int flags)
{
	static char msg[ERRMAX];
	Waitmsg *w;
	int pid;

	switch(pid = rfork(RFPROC|flags)){
	case -1:
		snprint(msg, sizeof msg, "rfork: %r");
		return msg;
	case 0:
		notify(trapped);
		switch(how){
		case Read:
			sink = *(volatile uchar*)p;
			break;
		case Write:
			*(volatile uchar*)p = 0x5a;
			break;
		case Run:
			sink = ((Fn*)p)();
			break;
		}
		exits(nil);
	}
	while((w = wait()) != nil){
		if(w->pid == pid){
			snprint(msg, sizeof msg, "%s", w->msg);
			free(w);
			return msg;
		}
		free(w);
	}
	snprint(msg, sizeof msg, "wait: %r");
	return msg;
}

/* the access faults as it should (or works) */
static void
faults(char *name, uchar *p, int how, int flags, int should)
{
	char *m, *want;

	m = access1(p, how, flags);
	want = how == Write ? "fault write" : "fault read";
	if(should)
		atfcheck(nil, strstr(m, want) != nil, "%s: %s faults (%s)", name,
			how == Write ? "write" : how == Read ? "read" : "run", m);
	else
		atfcheck(nil, *m == 0, "%s: %s works (%s)", name,
			how == Write ? "write" : how == Read ? "read" : "run", *m ? m : "no fault");
}

/* the machine this runs on */
static int
is(char *type)
{
	char *s;
	int r;

	s = getenv("cputype");
	r = s != nil && strcmp(s, type) == 0;
	free(s);
	return r;
}

/* code returning v (its bytes) */
static int
code(uchar *p, int v)
{
	u32int a, b;

	if(is("amd64") || is("386")){
		/* movl $v, %eax; ret */
		p[0] = 0xb8;
		p[1] = v;
		p[2] = p[3] = p[4] = 0;
		p[5] = 0xc3;
		return 6;
	}
	if(is("arm64")){
		/* mov w0, #v; ret */
		a = 0x52800000 | (u32int)v<<5;
		b = 0xd65f03c0;
	}else if(is("riscv64")){
		/* addi a0, zero, v; jalr zero, 0(ra) */
		a = 0x00000513 | (u32int)v<<20;
		b = 0x00008067;
	}else
		return 0;
	memmove(p, &a, 4);
	memmove(p+4, &b, 4);
	return 8;
}

static void
wx(uchar *p)
{
	atfcheck(nil, segprot(p, Pg, SEGPREAD|SEGPWRITE|SEGPEXEC) < 0, "W^X: read, write and execute refused (%r)");
	atfcheck(nil, segprot(p, Pg, SEGPWRITE|SEGPEXEC) < 0, "W^X: write and execute refused (%r)");
	atfcheck(nil, segprot(p+1, Pg, SEGPREAD) < 0, "an address not at a page refused (%r)");
	atfcheck(nil, segprot(p, Pg, 16) < 0, "an unknown right refused (%r)");
}

/* p: 4 pages of a segment of class "memory" or of the bss */
static void
rights(char *seg, uchar *p)
{
	char name[64], *m;
	int fd[2], n;

	memset(p, 0x11, 4*Pg);

	snprint(name, sizeof name, "%s none", seg);
	if(segprot(p, Pg, SEGPNONE) < 0)
		fail("%s: segprot: %r", name);
	faults(name, p, Read, 0, 1);
	faults(name, p, Write, 0, 1);
	faults(name, p+Pg, Write, 0, 0);	/* the next page has the segment's */
	faults(name, p+Pg-1, Read, 0, 1);	/* the page's last byte */

	snprint(name, sizeof name, "%s read", seg);
	if(segprot(p, Pg, SEGPREAD) < 0)
		fail("%s: segprot: %r", name);
	atfcheck(nil, p[100] == 0x11, "%s: the bytes kept (%#ux)", name, p[100]);
	faults(name, p, Write, 0, 1);

	/* a system call writing into it fails, the kernel does not panic */
	if(pipe(fd) < 0)
		fail("pipe: %r");
	else{
		write(fd[1], "abc", 3);
		n = read(fd[0], p, 3);
		atfcheck(nil, n < 0, "%s: read(2) into it fails (%d, %r)", name, n);
		close(fd[0]);
		close(fd[1]);
	}
	/* and one reading from it works */
	if(pipe(fd) < 0)
		fail("pipe: %r");
	else{
		n = write(fd[1], p, 3);
		atfcheck(nil, n == 3, "%s: write(2) from it works (%d)", name, n);
		close(fd[0]);
		close(fd[1]);
	}

	snprint(name, sizeof name, "%s fork", seg);
	if(segprot(p, Pg, SEGPNONE) < 0)
		fail("%s: segprot: %r", name);
	faults(name, p, Read, RFFDG, 1);	/* a fork's copy */
	snprint(name, sizeof name, "%s rfmem", seg);
	faults(name, p, Read, RFMEM, 1);	/* the same memory */

	snprint(name, sizeof name, "%s default", seg);
	if(segprot(p, Pg, SEGPDEFAULT) < 0)
		fail("%s: segprot: %r", name);
	faults(name, p, Write, 0, 0);
	p[0] = 0x22;
	atfcheck(nil, p[0] == 0x22, "%s: written", name);

	/* segfree keeps the rights */
	snprint(name, sizeof name, "%s segfree", seg);
	if(segprot(p+2*Pg, Pg, SEGPREAD) < 0)
		fail("%s: segprot: %r", name);
	if(segfree(p+2*Pg, Pg) < 0)
		fail("%s: segfree: %r", name);
	atfcheck(nil, p[2*Pg] == 0, "%s: page zeroed (%#ux)", name, p[2*Pg]);
	faults(name, p+2*Pg, Write, 0, 1);
	segprot(p+2*Pg, Pg, SEGPDEFAULT);

	/* code: written, made executable, run, written again */
	snprint(name, sizeof name, "%s exec", seg);
	if(code(p+3*Pg, 42) == 0){
		ok("%s: no code for this architecture", name);
		return;
	}
	m = access1(p+3*Pg, Run, 0);
	if(!is("386"))	/* 386: no no-execute bit */
		atfcheck(nil, strstr(m, "fault") != nil, "%s: not executable before (%s)", name, m);
	if(segprot(p+3*Pg, Pg, SEGPREAD|SEGPEXEC) < 0)
		fail("%s: segprot: %r", name);
	n = ((Fn*)(p+3*Pg))();
	atfcheck(nil, n == 42, "%s: run, %d", name, n);
	faults(name, p+3*Pg, Write, 0, 1);
	if(segprot(p+3*Pg, Pg, SEGPREAD|SEGPWRITE) < 0)
		fail("%s: segprot: %r", name);
	code(p+3*Pg, 43);
	if(segprot(p+3*Pg, Pg, SEGPREAD|SEGPEXEC) < 0)
		fail("%s: segprot: %r", name);
	n = ((Fn*)(p+3*Pg))();
	atfcheck(nil, n == 43, "%s: written again, run, %d", name, n);
	n = segprot(p+3*Pg, Pg, SEGPEXEC);
	atfcheck(nil, n == 0, "%s: execute only (%r)", name);
	n = ((Fn*)(p+3*Pg))();
	atfcheck(nil, n == 43, "%s: run, %d", name, n);
	segprot(p+3*Pg, Pg, SEGPDEFAULT);
	m = access1(p+3*Pg, Run, 0);
	if(!is("386"))
		atfcheck(nil, strstr(m, "fault") != nil, "%s: not executable after SEGPDEFAULT (%s)", name, m);
}

/*
 * a whole segment without access, its first pages with read and write of
 * their own (a wasm memory and its guard region): 6 GiB on 64-bit machines
 */
static void
whole(void)
{
	uchar *p;
	uintptr len;
	char *m, want[64];
	char *name = "whole";

	len = sizeof(uintptr) == 8 ? 6ULL<<30 : 64<<20;
	p = segattach(0, "memory", nil, len);
	if(p == (uchar*)-1){
		fail("%s: segattach %lld: %r", name, (vlong)len);
		return;
	}
	atfcheck(nil, segprot(p, len, SEGPNONE) == 0, "%s: no access to %lld bytes (%r)", name, (vlong)len);
	atfcheck(nil, segprot(p, 2*Pg, SEGPREAD|SEGPWRITE) == 0, "%s: two pages read and write (%r)", name);
	p[0] = 1;
	p[2*Pg-1] = 2;
	atfcheck(nil, p[0] == 1 && p[2*Pg-1] == 2, "%s: written", name);
	m = access1(p+2*Pg, Read, RFMEM);
	snprint(want, sizeof want, "addr=%#p", p+2*Pg);
	atfcheck(nil, strstr(m, "fault read") != nil && strstr(m, want) != nil, "%s: read past them faults (%s)", name, m);
	faults(name, p+len-Pg, Write, RFMEM, 1);
	faults(name, p+(len>>1), Read, 0, 1);
	atfcheck(nil, segprot(p+2*Pg, 2*Pg, SEGPREAD|SEGPWRITE) == 0, "%s: grown by two pages (%r)", name);
	faults(name, p+3*Pg, Write, RFMEM, 0);
	faults(name, p+4*Pg, Write, RFMEM, 1);
	atfcheck(nil, segprot(p+8*Pg, Pg, SEGPDEFAULT) == 0, "%s: SEGPDEFAULT on a page (%r)", name);
	faults(name, p+8*Pg, Write, RFMEM, 0);
	faults(name, p+9*Pg, Read, RFMEM, 1);
	atfcheck(nil, segprot(p, 2*Pg, SEGPREAD) == 0, "%s: read only (%r)", name);
	faults(name, p, Write, RFMEM, 1);
	atfcheck(nil, p[2*Pg-1] == 2, "%s: still read", name);
	atfcheck(nil, segprot(p, len, SEGPDEFAULT) == 0, "%s: SEGPDEFAULT on all (%r)", name);
	atfcheck(nil, p[0] == 1, "%s: the pages kept", name);
	faults(name, p+Pg, Write, RFMEM, 0);
	faults(name, p+len-Pg, Write, RFMEM, 0);
	segdetach(p);
}

static void
segment(void)
{
	uchar *p;

	/* a segment of its own */
	p = segattach(0, "memory", nil, 4*Pg);
	if(p == (uchar*)-1)
		sysfatal("segattach: %r");
	wx(p);
	rights("memory", p);
	segdetach(p);
}

static void
shrink(void)
{
	uchar *p;
	char *name = "memory segbrk";

	p = segattach(0, "memory", nil, 4*Pg);
	if(p == (uchar*)-1)
		sysfatal("segattach: %r");

	/* segbrk's shrinking takes the rights away */
	segprot(p+3*Pg, Pg, SEGPNONE);
	if(segbrk(p, p+3*Pg) == (void*)-1)
		fail("%s: shrink: %r", name);
	else if(segbrk(p, p+4*Pg) == (void*)-1)
		fail("%s: grow: %r", name);
	else
		faults(name, p+3*Pg, Write, 0, 0);
	segdetach(p);
}

static void
bss(void)
{
	uchar *p, *q;

	/* the bss (malloc's memory) */
	q = sbrk(6*Pg);
	if(q == (uchar*)-1)
		sysfatal("sbrk: %r");
	p = (uchar*)(((uintptr)q + Pg-1) & ~(uintptr)(Pg-1));
	rights("bss", p);
}

static void
refused(void)
{
	uchar *p;
	uchar stk[2*Pg];

	/* refused: the text, execute on the stack */
	atfcheck(nil, segprot((void*)((uintptr)refused & ~(uintptr)(Pg-1)), Pg, SEGPREAD) < 0, "text refused (%r)");
	p = (uchar*)(((uintptr)stk + Pg-1) & ~(uintptr)(Pg-1));
	atfcheck(nil, segprot(p, Pg, SEGPREAD|SEGPEXEC) < 0, "execute on the stack refused (%r)");
	atfcheck(nil, segprot(p, Pg, SEGPREAD|SEGPWRITE) == 0, "stack page: read and write (%r)");
	segprot(p, Pg, SEGPDEFAULT);
}

static jmp_buf stalejmp;

static void
staletrap(void *u, char *msg)
{
	if(strstr(msg, "fault") != nil)
		notejmp(u, stalejmp, 1);
	noted(NDFLT);
}

/* whether this process itself, which has p mapped, faults */
static int
selffaults(uchar *p, int how)
{
	int r;

	notify(staletrap);
	r = setjmp(stalejmp);
	if(r == 0){
		if(how == Write)
			*(volatile uchar*)p = 0x77;
		else
			sink = *(volatile uchar*)p;
	}
	notify(nil);
	return r;
}

/* each of p's n pages mapped to write, then with the rights: how faults on each? */
static void
staleat(char *name, uchar *p, long n, int prot, int how)
{
	long i, bad;

	for(i = 0; i < n; i++)
		p[i*Pg] = i;
	if(segprot(p, n*Pg, prot) < 0)
		fail("%s: segprot: %r", name);
	bad = 0;
	for(i = 0; i < n; i++)
		if(!selffaults(p+i*Pg, how))
			bad++;
	atfcheck(nil, bad == 0, "%s: %ld pages, %ld without the fault", name, n, bad);
	p[-Pg]++;
	p[n*Pg]++;
	if(segprot(p, n*Pg, SEGPDEFAULT) < 0)
		fail("%s: SEGPDEFAULT: %r", name);
	bad = 0;
	for(i = 0; i < n; i++)
		if(selffaults(p+i*Pg, Write) || p[i*Pg] != 0x77)
			bad++;
	atfcheck(nil, bad == 0, "%s: given back, %ld pages fault", name, bad);
}

static void
stale(void)
{
	enum { N = 2048 };	/* two Ptes of the segment and more */
	uchar *p;
	long i, bad;

	p = segattach(0, "memory", nil, N*Pg);
	if(p == (uchar*)-1)
		sysfatal("segattach: %r");
	staleat("one page", p+Pg, 1, SEGPREAD, Write);
	staleat("one page, none", p+7*Pg, 1, SEGPNONE, Read);
	staleat("few pages", p+250*Pg, 20, SEGPREAD, Write);	/* across a Pte's end */
	staleat("256 pages", p+300*Pg, 256, SEGPNONE, Read);
	staleat("257 pages", p+300*Pg, 257, SEGPREAD, Write);
	staleat("many pages", p+Pg, N-2, SEGPREAD, Write);

	/* segfree: zeroes, not the page the mapping had */
	for(i = 0; i < 64; i++)
		p[i*Pg] = 0x31;
	if(segfree(p+8*Pg, 16*Pg) < 0)
		fail("segfree: %r");
	bad = 0;
	for(i = 0; i < 64; i++)
		if(p[i*Pg] != (i >= 8 && i < 24 ? 0 : 0x31))
			bad++;
	atfcheck(nil, bad == 0, "segfree: %ld pages with other bytes", bad);
	segdetach(p);
}

/*
 * processes sharing the memory that write a page as fast as they can: once
 * segprot has returned, in this one or in another, no write arrives
 */
static void
staleshared(void)
{
	enum { Procs = 3, Rounds = 10 };
	uchar *p;
	volatile long *v;
	long a[Procs], b[Procs], late, ran;
	int i, r, pid[Procs];

	p = segattach(0, "memory", nil, 8*Pg);
	if(p == (uchar*)-1)
		sysfatal("segattach: %r");
	v = (long*)(p+4*Pg);
	late = ran = 0;
	for(r = 0; r < Rounds; r++){
		for(i = 0; i < Procs; i++){
			v[i*64] = 0;
			switch(pid[i] = rfork(RFPROC|RFMEM|RFNOWAIT)){
			case -1:
				fail("rfork: %r");
				break;
			case 0:
				notify(trapped);
				for(;;)
					v[i*64]++;
			}
		}
		sleep(20);
		if(segprot(p+4*Pg, Pg, SEGPREAD) < 0)
			fail("segprot: %r");
		for(i = 0; i < Procs; i++)
			a[i] = v[i*64];
		sleep(20);
		for(i = 0; i < Procs; i++){
			b[i] = v[i*64];
			if(a[i] != b[i])
				late++;
			if(a[i] != 0)
				ran++;
		}
		for(i = 0; i < Procs; i++)
			if(pid[i] > 0)
				postnote(PNPROC, pid[i], "kill");
		sleep(5);
		segprot(p+4*Pg, Pg, SEGPDEFAULT);
	}
	atfcheck(nil, ran > 0, "processes writing: %ld of %d", ran, Procs*Rounds);
	atfcheck(nil, late == 0, "%ld wrote after segprot had returned", late);
	segdetach(p);
}

/* the machine's page faults so far (cons(3): sysstat), -1 without them */
static vlong
faultcount(void)
{
	char buf[8192], *l, *e, *f[8];
	int fd, n;
	vlong c;

	if((fd = open("/dev/sysstat", OREAD)) < 0)
		return -1;
	n = readn(fd, buf, sizeof buf-1);
	close(fd);
	if(n <= 0)
		return -1;
	buf[n] = 0;
	c = 0;
	for(l = buf; *l != 0; l = e){
		if((e = strchr(l, '\n')) == nil)
			break;
		*e++ = 0;
		if(tokenize(l, f, nelem(f)) >= 5)
			c += strtoll(f[4], nil, 10);
	}
	return c;
}

/* a page's rights changed: the other pages do not fault in again */
static void
kept(void)
{
	enum { N = 1000, Rounds = 100 };
	uchar *p, *q;
	vlong c;
	int i, r;

	if(is("386")){
		ok("386 has no flush of single pages");
		return;
	}
	p = segattach(0, "memory", nil, N*Pg);
	q = segattach(0, "memory", nil, Rounds*Pg);
	if(p == (uchar*)-1 || q == (uchar*)-1)
		sysfatal("segattach: %r");
	for(i = 0; i < N; i++)
		p[i*Pg] = 1;
	c = faultcount();
	for(r = 0; r < Rounds; r++){
		q[r*Pg] = 1;
		if(segprot(q+r*Pg, Pg, SEGPREAD|SEGPEXEC) < 0)
			fail("segprot: %r");
		for(i = 0; i < N; i++)
			p[i*Pg]++;
	}
	c = faultcount() - c;
	atfcheck(nil, c < N*Rounds/4, "%d pages, %d times segprot: %lld faults", N, Rounds, c);
	segdetach(p);
	segdetach(q);
}

static Atfcase cases[] = {
	{"segment", "a segment of its own", segment},
	{"shrink", "segbrk takes the rights away", shrink},
	{"whole", "a whole segment, its first pages apart", whole},
	{"bss", "malloc's memory", bss},
	{"stale", "the process's own mappings after a change", stale},
	{"staleshared", "those of processes sharing the memory", staleshared},
	{"kept", "the mappings of the other pages", kept},
	{"refused", "the text, execute on the stack", refused},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
