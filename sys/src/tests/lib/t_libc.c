/*
 * libc unit tests, built with the gcc port toolchain and run inside
 * 9front (atfrun(1)). They target what host tests cannot see:
 * kencc vs. gcc semantics (unsigned-preserving promotion, enumerator
 * types, 32-bit ulong vs. 64-bit long), the System V ports of the
 * amd64 assembly (memmove and memcpy at every alignment) and the kernel interface (system call stubs, notes,
 * exec, rendezvous).
 */
#include <u.h>
#include <libc.h>
#include <bio.h>
#include <regexp.h>
#include <pool.h>
#include <keyboard.h>
#include <atf.h>

static int intcmp(void*, void*);
static void testmemmove(void);

static void
testfmt(void)
{
	char buf[128];

	snprint(buf, sizeof buf, "%d %ud %ux %x %lld %llux", -5, 4000000000U, 0xdeadbeef, -1, -1234567890123LL, 0xfedcba9876543210ULL);
	/* print(2): without u the integer verbs, x included, are signed */
	atfcheck("fmt integers", strcmp(buf, "-5 4000000000 deadbeef -1 -1234567890123 fedcba9876543210") == 0, "%s", buf);
	snprint(buf, sizeof buf, "%ld %lud %lux", (long)-7, (ulong)0xffffffff, (ulong)0x80000000);
	atfcheck("fmt long/ulong", strcmp(buf, "-7 4294967295 80000000") == 0, "%s", buf);
	snprint(buf, sizeof buf, "%5.2f|%g|%e", 3.14159, 0.5, 12345.0);
	atfcheck("fmt floating point", strcmp(buf, " 3.14|0.5|1.234500e+04") == 0, "%s", buf);
	snprint(buf, sizeof buf, "%-4s|%4s|%c|%C|%q", "ab", "cd", 'x', 0x263A, "a b");
	atfcheck("fmt strings/runes", strcmp(buf, "ab  |  cd|x|☺|'a b'") == 0, "%s", buf);
	werrstr("custom %d", 42);
	snprint(buf, sizeof buf, "%r");
	atfcheck("fmt %r/werrstr", strcmp(buf, "custom 42") == 0, "%s", buf);
	snprint(buf, sizeof buf, "%p %#p", (void*)0x1234, (void*)0x1234);
	atfcheck("fmt %p/%#p", strcmp(buf, "1234 0x1234") == 0, "%s", buf);
}

static void
teststrto(void)
{
	char *e;

	atfcheck("strtol", strtol("-123x", &e, 10) == -123 && *e == 'x', nil);
	atfcheck("strtoul 32-bit", strtoul("4294967295", nil, 10) == 4294967295UL, "%lud", strtoul("4294967295", nil, 10));
	atfcheck("strtoll", strtoll("-9000000000000", nil, 0) == -9000000000000LL, nil);
	atfcheck("strtoull hex", strtoull("0xffffffffffffffff", nil, 0) == ~0ULL, nil);
	atfcheck("atoi", atoi("  77") == 77, nil);
	atfcheck("strtod", strtod("2.5e3", nil) == 2500.0, nil);
}

static void
testrune(void)
{
	Rune r, rr;
	char buf[UTFmax+1];
	int n, bad;

	bad = 0;
	for(r = 0; r < 0x10FFFF; r += 7){
		if(r >= 0xD800 && r < 0xE000)
			continue;
		n = runetochar(buf, &r);
		if(chartorune(&rr, buf) != n || rr != r){
			bad = r;
			break;
		}
	}
	atfcheck("runetochar/chartorune round trip", bad == 0, "rune %#x", bad);
	atfcheck("toupperrune/tolowerrune", toupperrune(L'ä') == L'Ä' && tolowerrune(L'Ω') == L'ω', nil);
	atfcheck("isalpharune/isdigitrune", isalpharune(L'ß') && !isalpharune('1') && isdigitrune('7'), nil);
	atfcheck("utflen/utfrune", utflen("aäb€") == 4 && utfrune("aäb€", L'€') != nil, nil);
}

static void
testdate(void)
{
	Tm tm;
	char buf[64];

	tmtime(&tm, 0, nil);
	atfcheck("tmtime epoch", tm.year == 70 && tm.mon == 0 && tm.mday == 1 && tm.hour == 0, "%d-%d-%d", tm.year, tm.mon, tm.mday);
	tmtime(&tm, 1791394412, nil);
	snprint(buf, sizeof buf, "%τ", tmfmt(&tm, "YYYY-MM-DD hh:mm:ss"));
	atfcheck("tmfmt 2026", strcmp(buf, "2026-10-07 17:33:32") == 0, "%s", buf);
	atfcheck("tmnorm round trip", tmnorm(&tm) == 1791394412, "%lld", tmnorm(&tm));
	tmtime(&tm, 2147483648LL+86400*400, nil);
	atfcheck("tmnorm after 2038", tmnorm(&tm) == 2147483648LL+86400*400, "%lld", tmnorm(&tm));
	tmtime(&tm, -86400LL*365, nil);
	atfcheck("tmtime before epoch", tm.year == 69 && tmnorm(&tm) == -86400LL*365, "year %d", tm.year);
	atfcheck("tmparse", tmparse(&tm, "YYYY-MM-DD", "1999-12-31", nil, nil) != nil && tmnorm(&tm) == 946598400, nil);
}

static void
testtime(void)
{
	vlong a, b;
	long t;

	a = nsec();
	sleep(20);
	b = nsec();
	atfcheck("nsec monotonic, sleep(20)", b - a >= 15*1000*1000LL, "delta %lld", b - a);
	t = time(nil);
	atfcheck("time vs nsec", t - b/1000000000LL <= 1, "time %ld", t);
	/* a machine without rtc (qemu's icicle) starts at 0: the host's run.sh sets nortc */
	if(getenv("nortc") == nil)
		atfcheck("time is the date", t > 1600000000, "time %ld", t);
}

static void
testmem(void)
{
	char *p, *q;
	int i, a[100];

	p = malloc(100000);
	memset(p, 'a', 100000);
	q = realloc(p, 200000);
	atfcheck("malloc/realloc keep contents", q != nil && q[99999] == 'a', nil);
	free(q);
	for(i = 0; i < 100; i++)
		a[i] = (i*37) % 100;
	qsort(a, 100, sizeof a[0], (int(*)(void*, void*))intcmp);
	atfcheck("qsort", a[0] == 0 && a[50] == 50 && a[99] == 99, nil);
	atfcheck("muldiv/umuldiv", muldiv(-7, 3, 2) == -10 && umuldiv(4000000000U, 3, 4) == 3000000000U, nil);
	testmemmove();
}

/*
 * memmove and memcpy (9front's memcpy copies overlapping memory as well)
 * against a byte at a time: every alignment of the source, the
 * destination before and after it, overlapping or not, lengths 0 to 100
 * and a long one; the bytes around stay
 */
static void
testmemmove(void)
{
	static uchar b[2048], want[2048];
	uchar *src, *dst;
	int f, so, d, n, i, k, bad;
	static int lens[] = {0, 1, 2, 7, 8, 9, 15, 16, 17, 31, 33, 64, 100, 1000};

	bad = 0;
	for(f = 0; f < 2 && !bad; f++)
	for(so = 0; so < 8 && !bad; so++)
	for(d = -20; d <= 20 && !bad; d++)
	for(k = 0; k < nelem(lens) && !bad; k++){
		n = lens[k];
		for(i = 0; i < nelem(b); i++)
			b[i] = want[i] = i*7 + 3;
		src = b + 512 + so;
		dst = src + d;
		for(i = 0; i < n; i++)
			want[dst-b+i] = (src-b+i)*7 + 3;
		if((f ? memcpy(dst, src, n) : memmove(dst, src, n)) != dst || memcmp(b, want, sizeof b) != 0){
			bad = 1;
			atfcheck("memmove/memcpy at every alignment", 0, "%s source +%d destination %+d length %d",
				f ? "memcpy" : "memmove", so, d, n);
		}
	}
	if(!bad)
		atfcheck("memmove/memcpy at every alignment", 1, nil);
}

static int
intcmp(void *a, void *b)
{
	return *(int*)a - *(int*)b;
}

static jmp_buf jb;

static void
deep(int n)
{
	if(n == 0)
		longjmp(jb, 7);
	deep(n-1);
}

static void
testjmp(void)
{
	volatile int v;
	int r;

	v = 1;
	r = setjmp(jb);
	if(r == 0){
		v = 2;
		deep(10);
	}
	atfcheck("setjmp/longjmp", r == 7 && v == 2, "r=%d v=%d", r, v);
}

static int gotnote;

static void
handler(void*, char *msg)
{
	if(strcmp(msg, "libctest") == 0)
		gotnote = 1;
	noted(NCONT);
}

static void
testnote(void)
{
	notify(handler);
	postnote(PNPROC, getpid(), "libctest");
	sleep(50);
	atfcheck("notify/postnote", gotnote, nil);
	notify(nil);
}

static void
testnotifynil(void)
{
	Waitmsg *w;

	switch(fork()){
	case 0:
		notify(handler);
		notify(nil);
		postnote(PNPROC, getpid(), "byenote");
		sleep(1000);
		exits("survived");
	}
	w = wait();
	atfcheck("notify(nil): note gets the default action", w != nil && strstr(w->msg, "byenote") != nil,
		"%s", w ? w->msg : "no wait");
	free(w);
}

/*
 * 9space: notify(2)'s handler is the process's own: one that shares the
 * memory (RFMEM: libthread's, rio's) and calls notify(nil) does not take
 * it away (the gcc port's trampoline kept one handler for them all: the
 * other died at pc 0); and it is entered as a System V function: the
 * stack 16-byte aligned in its frame (386: 4, as its code is compiled
 * for: -mincoming-stack-boundary=2, a function that needs more aligns itself)
 */
#ifdef __i386__
#define STACKALIGN 4
#else
#define STACKALIGN 16
#endif
static int sharedok;

static void
sharedhandler(void*, char *msg)
{
	uintptr fp;

#ifdef __GNUC__
	fp = (uintptr)__builtin_frame_address(0);
#else
	fp = 0;		/* kencc aligns no frames */
#endif
	if(strcmp(msg, "shared") == 0)
		sharedok = (fp & (STACKALIGN-1)) == 0 ? 1 : 2;
	noted(NCONT);
}

static void
testnotifyshared(void)
{
	Waitmsg *w;

	switch(fork()){
	case 0:
		notify(sharedhandler);
		switch(rfork(RFPROC|RFMEM)){
		case 0:
			notify(nil);
			_exits(nil);
		case -1:
			exits("rfork");
		}
		free(wait());
		postnote(PNPROC, getpid(), "shared");
		sleep(50);
		exits(sharedok == 1 ? nil : sharedok == 2 ? "misaligned" : "no handler");
	}
	w = wait();
	atfcheck("notify: the handler the process's own (RFMEM, notify(nil) in the other), stack aligned",
		w != nil && w->msg[0] == 0, "%s", w ? w->msg : "no wait");
	free(w);
}

static void
testliterals(void)
{
	char *s;

	/* 8l keeps string literals in the data segment (amd64/plan9.ld). Through
	 * a volatile pointer: gcc -O2 folds a literal's bytes it read back in
	 * the same function to their old values (ISO C: writing one is undefined) */
	{
		char *volatile v = "literal";
		s = v;
	}
	s[0] = 'L';
	atfcheck("string literals are writable", s[0] == 'L', nil);
}

static void
testatomic(void)
{
	long x;
	Along a;

	x = 0;
	atfcheck("adec(long) goes negative", adec(&x) == -1 && x == -1, "x=%ld", x);
	atfcheck("ainc(long) back to 0", ainc(&x) == 0 && x == 0, "x=%ld", x);
	a.v = -5;
	if(sizeof(long) == 8)
		atfcheck("aincl/agetl/acasl on 64-bit long", aincl(&a, 2) == -3 && agetl(&a) == -3
			&& acasl(&a, -3, 1LL<<40) && a.v == 1LL<<40, "v=%lld", (vlong)a.v);
	else	/* 386: long is 32 bits under gcc -m32 too */
		atfcheck("aincl/agetl/acasl on 32-bit long", aincl(&a, 2) == -3 && agetl(&a) == -3
			&& acasl(&a, -3, 1L<<30) && a.v == 1L<<30, "v=%lld", (vlong)a.v);

	/* Aint: 32 bits on every arch (a semaphore's word) */
	{
		Aint i;

		i.v = -5;
		atfcheck("Aint is 32 bits", sizeof i.v == 4, "%d", (int)sizeof i.v);
		atfcheck("ainci/ageti", ainci(&i, 2) == -3 && ageti(&i) == -3, "v=%d", i.v);
		atfcheck("acasi swaps when equal, not else", acasi(&i, -3, 1<<30) && i.v == 1<<30
			&& !acasi(&i, 5, 7) && i.v == 1<<30, "v=%d", i.v);
		atfcheck("aswapi gives the old value", aswapi(&i, 9) == 1<<30 && i.v == 9, "v=%d", i.v);
	}
}

static uchar bigbss[0x100000+4];	/* like aux/realemu's memory[] */

static void
testbigbss(void)
{
	char *p, buf[1024];
	int fd, n;

	bigbss[sizeof bigbss - 1] = 1;
	p = malloc(344);
	atfcheck("malloc after a 1MB bss", p != nil, "%r");
	if(p == nil){
		snprint(buf, sizeof buf, "/proc/%d/segment", getpid());
		fd = open(buf, OREAD);
		n = fd >= 0 ? read(fd, buf, sizeof buf - 1) : 0;
		buf[n > 0 ? n : 0] = 0;
		print("%s", buf);
		close(fd);
	}
	free(p);
}

static int gotalarm;

static void
alarmhandler(void*, char *msg)
{
	if(strcmp(msg, "alarm") == 0){
		gotalarm = 1;
		noted(NCONT);
	}
	noted(NDFLT);
}

static void
testalarm(void)
{
	vlong t;
	long left;

	notify(alarmhandler);
	gotalarm = 0;
	t = nsec();
	alarm(300);
	sleep(1000);	/* interrupted by the alarm note */
	t = nsec() - t;
	atfcheck("alarm(300) fires after ~300ms", gotalarm && t >= 250*1000000LL && t < 900*1000000LL,
		"note %d after %lld ms", gotalarm, t/1000000);
	gotalarm = 0;
	alarm(30*1000);
	sleep(100);
	left = alarm(0);
	atfcheck("alarm(30000) pending after 100ms", !gotalarm && left > 29000 && left <= 30000,
		"note %d, %ld ms left", gotalarm, left);
	notify(nil);
}

static void
testexec(void)
{
	int p[2], n;
	char buf[64];
	Waitmsg *w;

	pipe(p);
	switch(fork()){
	case 0:
		close(p[0]);
		dup(p[1], 1);
		execl("/bin/echo", "echo", "exec", "ok", nil);
		exits("execl failed");
	}
	close(p[1]);
	n = readn(p[0], buf, sizeof buf - 1);
	buf[n > 0 ? n : 0] = 0;
	close(p[0]);
	w = wait();
	atfcheck("fork/execl/pipe/wait", strcmp(buf, "exec ok\n") == 0 && w != nil && w->msg[0] == 0,
		"%q %s", buf, w ? w->msg : "no wait");
	free(w);
}

static void
testrendez(void)
{
	void *v;

	switch(rfork(RFPROC|RFMEM|RFNOWAIT)){
	case 0:
		rendezvous((void*)0x1234, (void*)0x5678);
		exits(nil);
	}
	v = rendezvous((void*)0x1234, (void*)0x9abc);
	atfcheck("rendezvous exchanges values", v == (void*)0x5678, "%p", v);
}

/*
 * user semaphores are 32 bits in the kernel (the Plan 9 ABI's long);
 * gcc's 64-bit long holds the value in its low half
 */
static int sem;	/* a semaphore: 32 bits (semacquire(2)) */
static Aint asem;

static void
testsem(void)
{
	long r;
	int n;

	sem = 0;
	r = semrelease(&sem, 2);
	atfcheck("semrelease returns the new value", r == 2 && sem == 2, "%ld %d", r, sem);
	n = semacquire(&sem, 0) + semacquire(&sem, 0);
	atfcheck("semacquire twice", n == 2 && sem == 0, "%d %d", n, sem);
	atfcheck("non-blocking semacquire on 0", semacquire(&sem, 0) == 0 && sem == 0, "%d", sem);
	atfcheck("tsemacquire times out", tsemacquire(&sem, 50) == 0, nil);
	switch(rfork(RFPROC|RFMEM|RFNOWAIT)){
	case 0:
		sleep(100);
		semrelease(&sem, 1);
		exits(nil);
	}
	n = semacquire(&sem, 1);
	atfcheck("blocking semacquire woken by another proc", n == 1 && sem == 0, "%d %d", n, sem);

	/* gefs' and cwfs' channels: a fast path with acasi on the word the
	 * kernel's semaphore calls change (Aint, 32 bits as theirs) */
	asem.v = 0;
	switch(rfork(RFPROC|RFMEM|RFNOWAIT)){
	case 0:
		for(n = 0; n < 1000; n++)
			semrelease(&asem.v, 1);
		exits(nil);
	}
	r = 0;
	for(n = 0; n < 1000; n++){
		int v;

		v = ageti(&asem);
		if(v == 0 || !acasi(&asem, v, v-1))
			semacquire(&asem.v, 1);
		r++;
	}
	atfcheck("acasi and semacquire on one Aint (1000 releases taken)", r == 1000 && ageti(&asem) == 0, "%ld %d", r, ageti(&asem));
}

static void
testfile(void)
{
	int fd;
	Dir *d;
	long n;
	Biobuf *b;
	char *l;

	fd = create("/tmp/libctest", ORDWR, 0666);
	atfcheck("create", fd >= 0, "%r");
	if(fd < 0)
		return;
	fprint(fd, "line one\nline two\n");
	atfcheck("seek end", seek(fd, 0, 2) == 18, "%lld", seek(fd, 0, 2));
	{
		char buf[4];
		atfcheck("seek set + read", seek(fd, 5, 0) == 5 && read(fd, buf, 3) == 3 && memcmp(buf, "one", 3) == 0, nil);
	}
	close(fd);
	d = dirstat("/tmp/libctest");
	atfcheck("dirstat length", d != nil && d->length == 18, nil);
	free(d);
	b = Bopen("/tmp/libctest", OREAD);
	l = b ? Brdline(b, '\n') : nil;
	atfcheck("Bopen/Brdline", l != nil && strncmp(l, "line one", 8) == 0, nil);
	if(b)
		Bterm(b);
	remove("/tmp/libctest");
	fd = open("/bin", OREAD);
	n = fd >= 0 ? dirreadall(fd, &d) : -1;
	atfcheck("dirreadall /bin", n > 100, "%ld entries", n);
	if(n > 0)
		free(d);
	close(fd);
}

static void
testregexp(void)
{
	Reprog *re;
	Resub m[2];

	re = regcomp("b(c+)d");
	memset(m, 0, sizeof m);
	atfcheck("regcomp/regexec", re != nil && regexec(re, "abcccde", m, 2) && m[1].sp != nil
		&& m[1].ep - m[1].sp == 3, nil);
	free(re);
}

/*
 * a pool that moves its blocks (Pool.move, as ramfs's), always nearly full: a
 * block moved while poolrealloc makes room for it stays whole
 */
typedef struct Mov Mov;
struct Mov {
	Mov	**link;
	ulong	n;
	uchar	d[];
};

static int nmoved;

static void*
movalloc(ulong n)
{
	void *v;

	v = sbrk(n);
	return v == (void*)-1 ? nil : v;
}

static void
moved(void*, void *to)
{
	Mov *m;

	m = to;
	*m->link = m;
	nmoved++;
}

static void
movlock(Pool*)
{
}

static void
movpanic(Pool*, char*, ...)
{
	atffail("poolrealloc in a compacted pool: panic");
}

static Pool movpool = {
	.name=	"mov",
	.maxsize=	512*1024,
	.minarena=	4*1024,
	.quantum=	32,
	.alloc=	movalloc,
	.move=	moved,
	.lock=	movlock,
	.unlock=	movlock,
	.print=	movpanic,
	.panic=	movpanic,
};

static void
testpoolalign(void)
{
	uchar *p, *guard;
	int i, k, bad;

	bad = 0;
	for(k = 0; k < 64; k++){
		p = mallocalign(1000+k*8, 16<<(k%6), 0, 0);
		guard = malloc(64);		/* it cannot grow in place */
		for(i = 0; i < 1000; i++)
			p[i] = i+k;
		p = realloc(p, 20000);
		for(i = 0; i < 1000; i++)
			if(p[i] != (uchar)(i+k))
				bad++;
		free(p);
		free(guard);
	}
	atfcheck("realloc of aligned memory", bad == 0, "%d bytes wrong", bad);
}

static void
testpool(void)
{
	static Mov *tab[200];
	Mov *m;
	int i, k, bad, full;
	ulong n, j;

	bad = full = 0;
	srand(1);
	for(k = 0; k < 40000; k++){
		i = nrand(nelem(tab));
		if(tab[i] != nil && nrand(3) == 0){
			poolfree(&movpool, tab[i]);
			tab[i] = nil;
			continue;
		}
		n = 1 + nrand(6000);
		m = poolrealloc(&movpool, tab[i], sizeof(Mov) + n);
		if(m == nil){
			full++;
			continue;
		}
		if(tab[i] == nil)
			m->n = 0;
		m->link = &tab[i];
		tab[i] = m;
		for(j = 0; j < m->n && j < n; j++)
			if(m->d[j] != (uchar)i)
				bad++;
		m->n = n;
		memset(m->d, i, n);
	}
	for(i = 0; i < nelem(tab); i++)
		if(tab[i] != nil)
			for(j = 0; j < tab[i]->n; j++)
				if(tab[i]->d[j] != (uchar)i)
					bad++;
	atfcheck("poolrealloc in a compacted pool", bad == 0 && nmoved > 0, "%d bytes wrong, %d blocks moved, %d times full", bad, nmoved, full);
}

/* ramfs: files removed as they are closed, among others that stay */
static void
testramfs(void)
{
	char name[64], buf[64], want[64];
	int i, k, fd, bad, status;
	Waitmsg *w;
	Dir d;

	switch(rfork(RFPROC|RFFDG|RFNAMEG|RFENVG)){
	case 0:
		if(rfork(RFPROC|RFMEM|RFFDG) == 0){
			execl("/bin/ramfs", "ramfs", "-m", "/tmp", nil);
			exits("exec");
		}
		if((w = wait()) == nil || w->msg[0] != 0)
			exits("ramfs");
		bad = 0;
		for(k = 0; k < 300; k++){
			snprint(name, sizeof name, "/tmp/k%d", k);
			if((fd = create(name, OWRITE, 0600)) < 0)
				bad++;
			fprint(fd, "file %d", k);
			close(fd);
			for(i = 0; i < 4; i++){
				snprint(name, sizeof name, "/tmp/r%d", i);
				if((fd = create(name, ORDWR|ORCLOSE, 0600)) < 0)
					bad++;
				fprint(fd, "gone");
				close(fd);
				if(access(name, AEXIST) == 0)
					bad++;
			}
		}
		for(k = 0; k < 300; k++){
			snprint(name, sizeof name, "/tmp/k%d", k);
			snprint(want, sizeof want, "file %d", k);
			memset(buf, 0, sizeof buf);
			if((fd = open(name, OREAD)) < 0 || read(fd, buf, sizeof buf-1) < 0 || strcmp(buf, want) != 0)
				bad++;
			close(fd);
		}
		if(bad)
			exits("bad");
		/*
		 * a file closed, made exclusive-use, closed and opened again: the
		 * mount driver closes a cached file's fids later, in closeproc
		 */
		for(k = 0; k < 300; k++){
			snprint(name, sizeof name, "/tmp/x%d", k);
			if((fd = create(name, ORDWR, 0600)) < 0)
				exits("create x");
			close(fd);
			fd = open(name, ORDWR);
			nulldir(&d);
			d.mode = DMEXCL|0600;
			if(dirfwstat(fd, &d) < 0)
				exits("fwstat x");
			close(fd);
			if((fd = open(name, ORDWR)) < 0)
				exits("exclusive-use: locked by its own close");
			if((i = open(name, ORDWR)) >= 0)
				exits("exclusive-use: opened twice");
			close(fd);
			remove(name);
		}
		exits(nil);
	default:
		w = wait();
		status = w != nil && w->msg[0] == 0;
		atfcheck("ramfs: remove on close, exclusive use", status, "%s", w != nil ? w->msg : "no child");
		free(w);
	}
}

static int
alarmed(void*, char *s)
{
	return strcmp(s, "alarm") == 0;
}

/*
 * kbdfs: keys and a character written to kbdin at once come out of kbd in
 * that order (the character overtook the keys still queued)
 */
static void
testkbdin(void)
{
	static char in[] = "r\xef\x80\x91\0R\xef\x80\x91\0r\xef\x80\x92\0R\xef\x80\x92\0cX";
	char buf[512], order[64], *p;
	int i, n, no, bad, kbd, kbdin;
	Rune r;

	kbd = open("/dev/kbd", OREAD);
	if(kbd < 0){
		rerrstr(buf, sizeof buf);
		if(strstr(buf, "in use") != nil)	/* a window system reads it */
			atfskip("%s", buf);
		werrstr("%s", buf);
	}
	kbdin = open("/dev/kbdin", OWRITE);
	if(kbd < 0 || kbdin < 0){
		atfcheck("kbdfs: /dev/kbd, /dev/kbdin", 0, "%r");
		return;
	}
	atnotify(alarmed, 1);
	bad = 0;
	for(i = 0; i < 20; i++){
		if(write(kbdin, in, sizeof in) != sizeof in)
			bad++;
		no = 0;
		alarm(5000);
		while((no == 0 || order[no-1] != 'X') && (n = read(kbd, buf, sizeof buf)) > 0)
			for(p = buf; p < buf+n; p += strlen(p)+1)
				if(*p == 'c' && no < sizeof order-1){
					chartorune(&r, p+1);
					order[no++] = r == Kleft ? '<' : r == Kright ? '>' : r;
				}
		alarm(0);
		order[no] = 0;
		if(strcmp(order, "<>X") != 0){
			if(bad++ == 0)
				print("kbdfs: left right X came as %s\n", order);
		}
	}
	atnotify(alarmed, 0);
	close(kbdin);
	close(kbd);
	atfcheck("kbdfs: keys and a character in the order written", bad == 0, "%d of 20 not", bad);
}

static Atfcase cases[] = {
	{"fmt", "print(2)'s verbs", testfmt},
	{"strto", "strtol and its kin, atoi, strtod", teststrto},
	{"rune", "runes and UTF-8", testrune},
	{"date", "tmdate(2)", testdate},
	{"time", "nsec, sleep, time", testtime},
	{"mem", "malloc, realloc, qsort, muldiv, memmove", testmem},
	{"pool", "poolrealloc in a pool that is compacted", testpool},
	{"poolalign", "realloc of mallocalign's memory", testpoolalign},
	{"jmp", "setjmp, longjmp", testjmp},
	{"note", "notify, postnote", testnote},
	{"notifynil", "notify(nil)", testnotifynil},
	{"notifyshared", "a handler is the process's own", testnotifyshared},
	{"literals", "string literals can be written", testliterals},
	{"atomic", "atomic operations", testatomic},
	{"bigbss", "malloc after a large bss", testbigbss},
	{"alarm", "alarm", testalarm},
	{"exec", "fork, exec, pipe, wait", testexec},
	{"rendez", "rendezvous", testrendez},
	{"sem", "semaphores", testsem},
	{"file", "create, seek, dirstat, bio, dirread", testfile},
	{"ramfs", "files removed on close, exclusive use", testramfs},
	{"kbdin", "kbdfs keeps the order of keys", testkbdin, 0, "files=/dev/kbdin"},
	{"regexp", "regcomp, regexec", testregexp},
	{nil},
};

void
main(int argc, char **argv)
{
	tmfmtinstall();
	quotefmtinstall();
	atfmain(argc, argv, cases);
}
