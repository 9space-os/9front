/*
 * What gcc's APE adds for the gcc driver's programs (sys/src/ape/lib/ap/gnu,
 * sys/src/ape/lib/musl, the headers' parts under _APE_GNU), run inside 9front
 * (sys/src/build/host/tests/guest/run.sh): C99's printf over musl's engine, the wide functions,
 * aligned blocks (plan9/malloc.c), mmap, munmap of a part, mprotect (W^X), POSIX additions, pthreads, select and
 * poll on a pipe written by a thread and by a forked child (gnu/buf.c: more
 * than a buffer, the end, close, fork; a file's dup polled, the original read), and exit with a thread and
 * a copy proc still running. What foot needs: C11 threads, getopt_long,
 * pipe2, mkostemp, strchrnul, mbrtoc32, locale objects, syslog, a thread's
 * name in /proc, timercmp, byte swaps, regex (musl's TRE); a pty of ptyfs
 * with an APE program and rc in it (line editing, echo, raw modes, size,
 * interrupt, hangup, end of file); SIGCHLD; MSG_NOSIGNAL (EPIPE, no SIGPIPE);
 * fds past 96 and streams past FOPEN_MAX (9front-ng: OPEN_MAX is the kernel's);
 * the *at functions relative to a directory's descriptor (gnu/at.c);
 * pthread_cleanup_push/pop and sigaltstack (9space: notestack(2));
 * file locks (9space: fcntl, flock, lockf; dup(3)); what CPython needs (9space: IPv4
 * addresses of 32 bits, getrusage, getpwent, nl_langinfo, timegm).
 *
 * Output: one "ok name" or "FAIL name: detail" line per check, then
 * "apegnutest: N ok, M failed".
 */
#define _BSD_EXTENSION
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdarg.h>
#include <inttypes.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <setjmp.h>
#include <poll.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <wchar.h>
#include <math.h>
#include <float.h>
#include <complex.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <sys/un.h>	/* 9space: twice, it had no guard */
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <langinfo.h>
#include <pwd.h>
#include <grp.h>
#include <dirent.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <time.h>
#include <threads.h>
#include <getopt.h>
#include <uchar.h>
#include <locale.h>
#include <syslog.h>
#include <byteswap.h>
#include <regex.h>
#include <pwd.h>
#include <grp.h>
#include <signal.h>
#include <sys/uio.h>
#include <sys/timerfd.h>
#include <sys/eventfd.h>
#include <sys/ioctl.h>
#include <pty.h>
#include <termios.h>
#include <sys/ioctl.h>
#include <sys/epoll.h>
#include <sys/eventfd.h>
#include <sys/stat.h>
#include <dirent.h>

static int nok, nfail;

static void
check1(char *name, int ok, char *fmt, ...)
{
	char buf[256];
	va_list arg;

	if(ok){
		nok++;
		printf("ok %s\n", name);
		return;
	}
	nfail++;
	buf[0] = 0;
	if(fmt != NULL){
		va_start(arg, fmt);
		vsnprintf(buf, sizeof buf, fmt, arg);
		va_end(arg);
	}
	printf("FAIL %s: %s\n", name, buf);
}

/*
 * The condition first, then the message's arguments: C leaves the order of
 * a call's arguments open, and gcc evaluated strerror(errno) before the
 * call that sets errno (a stale errno in the message)
 */
#define check(name, cond, ...) do { int ok_ = (cond); check1(name, ok_, __VA_ARGS__); } while(0)

/* what musl 1.2.6 corrects of APE's part: %a's rounding at a long double's last hex digit, fma's sign, catan near pi/2 */
static void
musl126(void)
{
	char buf[80], want[80];
	volatile long double one = 1.0L;
	volatile double tiny = DBL_MIN, big = 1e17;
	int p = (LDBL_MANT_DIG-1)/4;	/* 15 (x87), 28 (binary128): the last whole hex digit */
	int n;

	/* 1 + 3/4 of the last of n digits rounds up to 1 there (n < the digits there are) */
	n = (LDBL_MANT_DIG-1) % 4 == 0 ? p-1 : p;
#if defined(__i386__) || defined(__x86_64__)
	/* the x87 starts with 53 bits (the kernel's fldcw 0x232): all 64 for this check */
	unsigned short cw, cwext;

	__asm__ volatile("fnstcw %0" : "=m"(cw));
	cwext = cw | 0x300;
	__asm__ volatile("fldcw %0" : : "m"(cwext));
#endif
	snprintf(buf, sizeof buf, "%.*La", n, one + scalbnl(3.0L, -4*n-2));
#if defined(__i386__) || defined(__x86_64__)
	__asm__ volatile("fldcw %0" : : "m"(cw));
#endif
	snprintf(want, sizeof want, "0x1.%0*dp+0", n, 1);
	check("printf %La rounds at the last hex digit", strcmp(buf, want) == 0, "%s, want %s", buf, want);
	check("fma(-tiny, tiny, 0) is -0", fma(-tiny, tiny, 0.0) == 0 && signbit(fma(-tiny, tiny, 0.0)), NULL);
	check("catan(1e17) is pi/2", fabs(creal(catan(big)) - M_PI_2) < 1e-15, "%g", creal(catan(big)));
	check("catanf(1e10) is pi/2", fabsf(crealf(catanf(1e10f)) - (float)M_PI_2) < 1e-6f, "%g", (double)crealf(catanf(1e10f)));
}

static void
teststdio(void)
{
	char buf[128];
	wchar_t wb[32];
	int n;

	n = snprintf(buf, sizeof buf, "%Lf %a %zu %jd %hhd", 1.5L, 1.0, sizeof(int), (intmax_t)-3, (char)300);
	check("C99 printf (long double, %a, z, j, hh)", strcmp(buf, "1.500000 0x1p+0 4 -3 44") == 0 && n == (int)strlen(buf),
		"%s", buf);
	check("snprintf(NULL, 0) counts", snprintf(NULL, 0, "%d", 12345) == 5, NULL);
	check("strtold", strtold("2.5", NULL) == 2.5L, NULL);
	check("C99 math (float, long double)", sqrtf(16.0f) == 4.0f && fabsl(-2.0L) == 2.0L, NULL);
	{
		/* APE's sin, cos, tan (fdlibm's since 2026-12-02): Plan 9's gave
		 * cos(M_PI) 2 ulp off and sin(M_PI) -0; volatile: no folding */
		volatile double pi = M_PI, big = 1e22, q = M_PI/4;
		double c = cos(pi), s = sin(pi), sb = sin(big), t = tan(q);

		check("sin, cos, tan (double) correctly reduced",
			c == -0x1p+0 && s == 0x1.1a62633145c07p-53 && sb == -0x1.b453ab76bf397p-1 && t == 0x1.fffffffffffffp-1,
			"cos(pi) %a sin(pi) %a sin(1e22) %a tan(pi/4) %a", c, s, sb, t);
	}
	swprintf(wb, 32, L"%ls-%d", L"ab", 7);
	check("swprintf", wcscmp(wb, L"ab-7") == 0, NULL);

	/*
	 * setvbuf with no buffer and size 0: stdio picks one (it was a buffer of
	 * no bytes the writes ran past, into the block after it: free aborted)
	 */
	{
		FILE *f;
		char *p;
		int i;

		if((f = fopen("/tmp/apegnutest.vbuf", "w")) == NULL){
			check("setvbuf(NULL, 0)", 0, "fopen: %s", strerror(errno));
			return;
		}
		setvbuf(f, NULL, _IOLBF, 0);
		p = malloc(2);
		for(i = 0; i < 20; i++)
			fprintf(f, "a line longer than no buffer at all, number %d\n", i);
		free(p);
		fclose(f);
		f = fopen("/tmp/apegnutest.vbuf", "r");
		n = f != NULL ? (int)fread(buf, 1, sizeof buf, f) : -1;
		if(f != NULL)
			fclose(f);
		check("setvbuf(NULL, 0): a buffer of stdio's, the heap whole", n == sizeof buf && strncmp(buf, "a line longer", 13) == 0, "%d", n);
		remove("/tmp/apegnutest.vbuf");
	}
}

static void
testalloc(void)
{
	char *p, *q;
	void *a;

	p = aligned_alloc(64, 100);
	check("aligned_alloc(64)", p != NULL && ((uintptr_t)p & 63) == 0, "%p", p);
	if(p == NULL)
		return;
	memset(p, 1, 100);
	q = realloc(p, 5000);
	check("realloc of an aligned block", q != NULL && q[99] == 1, NULL);
	free(q);
	a = NULL;
	check("posix_memalign(4096)", posix_memalign(&a, 4096, 10000) == 0 && ((uintptr_t)a & 4095) == 0, "%p", a);
	free(a);
	check("posix_memalign(3): EINVAL", posix_memalign(&a, 3, 10) != 0, NULL);
}

static void
testmmap(void)
{
	char *p;
	int fd;

	p = mmap(NULL, 10000, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
	check("mmap anonymous: zeros", p != MAP_FAILED && p[0] == 0 && p[9999] == 0, NULL);
	if(p != MAP_FAILED){
		p[5] = 'x';
		check("munmap", munmap(p, 10000) == 0, NULL);
	}
	/*
	 * 9space: a new mapping's pages are segfree(2)'s, not written: a
	 * reservation larger than the guest's memory (as OCaml's minor heaps)
	 * costs nothing until touched, and memory malloc used before comes
	 * back zero
	 */
	{
		/* 386: a segment has at most 1984 MB (pc/mem.h, SEGMAPSIZE) */
		size_t big = (size_t)(sizeof(void *) == 8 ? 2048 : 512)*1024*1024, i;
		char *q;
		int zero;

		p = mmap(NULL, big, PROT_NONE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
		check(sizeof(void *) == 8 ? "mmap PROT_NONE of 2 GB (more than the memory)" : "mmap PROT_NONE of 512 MB", p != MAP_FAILED, "%s", strerror(errno));
		if(p != MAP_FAILED){
			check("then a page of it read-write: zeros",
				mprotect(p + big/2, 4096, PROT_READ|PROT_WRITE) == 0 && p[big/2] == 0 && p[big/2 + 4095] == 0, NULL);
			check("munmap of it", munmap(p, big) == 0, NULL);
		}
		q = malloc(1<<20);
		memset(q, 0x5a, 1<<20);
		free(q);
		p = mmap(NULL, (1<<20) + 100, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
		zero = p != MAP_FAILED;
		for(i = 0; zero && i < (1<<20) + 100; i++)
			zero = p[i] == 0;
		check("mmap of memory malloc used before: zeros", zero, NULL);
		if(p != MAP_FAILED)
			munmap(p, (1<<20) + 100);
	}
	fd = open("/tmp/apegnutest", O_RDWR|O_CREAT|O_TRUNC, 0666);
	if(fd < 0){
		check("mmap of a file", 0, "open: %s", strerror(errno));
		return;
	}
	write(fd, "mapped file", 11);
	p = mmap(NULL, 11, PROT_READ, MAP_PRIVATE, fd, 0);
	check("mmap of a file", p != MAP_FAILED && memcmp(p, "mapped file", 11) == 0, NULL);
	if(p != MAP_FAILED)
		munmap(p, 11);
	close(fd);
	remove("/tmp/apegnutest");
}

/*
 * 9space: munmap of a part of a mapping unmaps that part only (before, the whole
 * mapping went, memory still in use: SpiderMonkey's GC trims a mapping to an aligned
 * chunk so). msync tells what is still mapped (ENOMEM where nothing is). A shared,
 * writable file mapping writes back the part unmapped; the rest at its own munmap.
 */
static void
testmunmap(void)
{
	enum { P = 4096 };
	char *p, buf[2];
	int fd, i;

	p = mmap(NULL, 4*P, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
	if(p == MAP_FAILED){
		check("munmap of a part", 0, "mmap: %s", strerror(errno));
		return;
	}
	for(i = 0; i < 4; i++)
		p[i*P] = 'a' + i;
	check("munmap of a page in the middle", munmap(p + P, P) == 0, "%s", strerror(errno));
	check("the pages before and after it stay mapped",
		msync(p, P, MS_SYNC) == 0 && msync(p + 2*P, P, MS_SYNC) == 0 && msync(p + 3*P, P, MS_SYNC) == 0, NULL);
	check("the page unmapped is not", msync(p + P, P, MS_SYNC) < 0 && errno == ENOMEM, NULL);
	check("their bytes kept", p[0] == 'a' && p[2*P] == 'c' && p[3*P] == 'd', NULL);
	check("munmap of the head and the tail (an aligned chunk's trim)",
		munmap(p, P) == 0 && munmap(p + 3*P, P) == 0, "%s", strerror(errno));
	check("the page left stays", msync(p + 2*P, P, MS_SYNC) == 0 && p[2*P] == 'c', NULL);
	check("munmap of a range with nothing mapped", munmap(p, 2*P) == 0, "%s", strerror(errno));
	check("munmap not at a page: EINVAL", munmap(p + 2*P + 1, 1) < 0 && errno == EINVAL, NULL);
	check("munmap of the last part", munmap(p + 2*P, P) == 0 && msync(p + 2*P, P, MS_SYNC) < 0, NULL);

	fd = open("/tmp/apegnutest.munmap", O_RDWR|O_CREAT|O_TRUNC, 0666);
	if(fd < 0){
		check("munmap of a part of a shared file mapping", 0, "open: %s", strerror(errno));
		return;
	}
	ftruncate(fd, 2*P);
	p = mmap(NULL, 2*P, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0);
	if(p == MAP_FAILED){
		check("munmap of a part of a shared file mapping", 0, "mmap: %s", strerror(errno));
		close(fd);
		return;
	}
	p[0] = 'y';
	p[P] = 'x';
	check("munmap of its second page", munmap(p + P, P) == 0, "%s", strerror(errno));
	check("that page written back, the first not yet",
		pread(fd, buf, 1, P) == 1 && buf[0] == 'x' && pread(fd, buf, 1, 0) == 1 && buf[0] == 0, NULL);
	check("then the first at its munmap",
		munmap(p, P) == 0 && pread(fd, buf, 1, 0) == 1 && buf[0] == 'y', NULL);
	close(fd);
	remove("/tmp/apegnutest.munmap");
}

/*
 * 9space: mprotect (segprot(2)): PROT_NONE and read only fault (in a child),
 * never write and execute at once (EACCES), code made executable and run,
 * mmap with PROT_NONE and PROT_EXEC, munmap gives malloc its pages back with
 * their rights, a shared memory object's pages get rights too
 */
/* the child's fault: an exit (unhandled, the proc would stay Broken) */
static void
segvexit(int sig)
{
	(void)sig;
	_exit(1);
}

static int
childfaults(volatile char *p, int write)
{
	int pid, st;

	if((pid = fork()) == 0){
		signal(SIGSEGV, segvexit);
		if(write)
			*p = 1;
		else
			st = *p;
		_exit(0);
	}
	if(pid < 0 || waitpid(pid, &st, 0) != pid)
		return 0;
	return !(WIFEXITED(st) && WEXITSTATUS(st) == 0);
}

typedef int Codefn(void);

static void
testmprotect(void)
{
	enum { P = 4096 };
	char *p, *q, *b[64];
	int fd, i, n;

	p = mmap(NULL, 3*P, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
	if(p == MAP_FAILED){
		check("mprotect", 0, "mmap: %s", strerror(errno));
		return;
	}
	memset(p, 7, 3*P);
	check("mprotect PROT_NONE", mprotect(p, P, PROT_NONE) == 0, "%s", strerror(errno));
	check("PROT_NONE: read faults", childfaults(p, 0), NULL);
	check("PROT_NONE: the next page writable", !childfaults(p + P, 1), NULL);
	check("mprotect PROT_READ", mprotect(p, P, PROT_READ) == 0 && p[10] == 7, "%s", strerror(errno));
	check("PROT_READ: write faults", childfaults(p, 1), NULL);
	check("PROT_READ|PROT_WRITE|PROT_EXEC: EACCES (W^X)",
		mprotect(p, P, PROT_READ|PROT_WRITE|PROT_EXEC) < 0 && errno == EACCES, NULL);
	check("mprotect not at a page: EINVAL", mprotect(p + 1, P, PROT_READ) < 0 && errno == EINVAL, NULL);
	check("mmap PROT_WRITE|PROT_EXEC: EACCES (W^X)",
		mmap(NULL, P, PROT_READ|PROT_WRITE|PROT_EXEC, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0) == MAP_FAILED && errno == EACCES, NULL);
#if defined(__x86_64__) || defined(__i386__)
	q = p + 2*P;
	memcpy(q, "\xb8\x2a\x00\x00\x00\xc3", 6);	/* movl $42, %eax; ret */
	check("mprotect PROT_READ|PROT_EXEC", mprotect(q, P, PROT_READ|PROT_EXEC) == 0, "%s", strerror(errno));
	n = ((Codefn*)q)();
	check("code run", n == 42, "%d", n);
#else
	(void)q; (void)n;
#endif
	check("munmap after mprotect", munmap(p, 3*P) == 0, "%s", strerror(errno));
	/* malloc's blocks there again are writable */
	for(i = 0; i < 64; i++)
		if((b[i] = malloc(P)) != NULL)
			memset(b[i], 1, P);
	for(i = 0; i < 64; i++)
		free(b[i]);
	check("malloc's memory after munmap writable", 1, NULL);

	p = mmap(NULL, 2*P, PROT_NONE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
	check("mmap PROT_NONE", p != MAP_FAILED, "%s", strerror(errno));
	if(p != MAP_FAILED){
		check("mmap PROT_NONE: read faults", childfaults(p, 0), NULL);
		check("then PROT_READ|PROT_WRITE: zeros, writable",
			mprotect(p, 2*P, PROT_READ|PROT_WRITE) == 0 && p[0] == 0 && p[2*P-1] == 0 && (p[5] = 3) == 3, NULL);
		munmap(p, 2*P);
	}

	fd = memfd_create("mprotect", 0);
	if(fd >= 0 && ftruncate(fd, 2*P) == 0 && (p = mmap(NULL, 2*P, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0)) != MAP_FAILED){
		p[0] = 9;
		check("memfd: mprotect PROT_READ", mprotect(p, P, PROT_READ) == 0 && p[0] == 9, "%s", strerror(errno));
		check("memfd: write faults", childfaults(p, 1), NULL);
		check("memfd: PROT_READ|PROT_WRITE again", mprotect(p, P, PROT_READ|PROT_WRITE) == 0 && (p[0] = 4) == 4, NULL);
		munmap(p, 2*P);
	}else
		check("memfd: mprotect", 0, "memfd: %s", strerror(errno));
	if(fd >= 0)
		close(fd);
}

/*
 * 9front-ng: shared memory objects (memfd_create, shm_open): segments at an
 * address the kernel chooses, the same memory in every process; a child
 * that detaches what fork gave it and maps the descriptor again sees the
 * parent's bytes and writes some back; memfd's segment goes with its last
 * descriptor
 */
/*
 * 9front-ng: a memfd's seals (F_ADD_SEALS, F_GET_SEALS: weston's anonymous
 * files): without MFD_ALLOW_SEALING none can be added; shrink and grow
 * sealed, ftruncate to another size fails; write sealed, a writable shared
 * mapping fails, a readable one not; F_SEAL_SEAL ends adding
 */
static void
testseals(void)
{
	char *p;
	int fd, pfd[2];

	fd = memfd_create("seals0", 0);
	if(fd >= 0){
		check("a memfd without MFD_ALLOW_SEALING: F_GET_SEALS is F_SEAL_SEAL", fcntl(fd, F_GET_SEALS) == F_SEAL_SEAL, NULL);
		check("its F_ADD_SEALS: EPERM", fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK) < 0 && errno == EPERM, "%s", strerror(errno));
		close(fd);
	}
	fd = memfd_create("seals", MFD_CLOEXEC|MFD_ALLOW_SEALING);
	check("memfd_create MFD_ALLOW_SEALING", fd >= 0, "%s", strerror(errno));
	if(fd < 0)
		return;
	check("no seals yet", fcntl(fd, F_GET_SEALS) == 0, NULL);
	ftruncate(fd, 8192);
	check("F_ADD_SEALS shrink and grow", fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK|F_SEAL_GROW) == 0, "%s", strerror(errno));
	check("F_GET_SEALS: them", fcntl(fd, F_GET_SEALS) == (F_SEAL_SHRINK|F_SEAL_GROW), NULL);
	check("ftruncate smaller: EPERM", ftruncate(fd, 4096) < 0 && errno == EPERM, "%s", strerror(errno));
	check("ftruncate larger: EPERM", ftruncate(fd, 16384) < 0 && errno == EPERM, "%s", strerror(errno));
	check("ftruncate to its size", ftruncate(fd, 8192) == 0, "%s", strerror(errno));
	check("F_ADD_SEALS write", fcntl(fd, F_ADD_SEALS, F_SEAL_WRITE) == 0, NULL);
	check("a writable shared mapping: EPERM", mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0) == MAP_FAILED && errno == EPERM, NULL);
	p = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, 0);
	check("a readable one", p != MAP_FAILED, "%s", strerror(errno));
	if(p != MAP_FAILED)
		munmap(p, 4096);
	check("F_ADD_SEALS F_SEAL_SEAL", fcntl(fd, F_ADD_SEALS, F_SEAL_SEAL) == 0, NULL);
	check("then no more: EPERM", fcntl(fd, F_ADD_SEALS, F_SEAL_GROW) < 0 && errno == EPERM, NULL);
	close(fd);
	if(pipe(pfd) == 0){
		check("F_GET_SEALS of a pipe: EINVAL", fcntl(pfd[0], F_GET_SEALS) < 0 && errno == EINVAL, NULL);
		close(pfd[0]);
		close(pfd[1]);
	}
}

/* the mode of segment dir (its ctl's, as devsegment shows it), -1 without */
static int
segmode(const char *dir)
{
	char ctl[96];
	struct stat st;

	snprintf(ctl, sizeof ctl, "%s/ctl", dir);
	return stat(ctl, &st) < 0 ? -1 : (int)(st.st_mode & 0777);
}

static void
testshm(void)
{
	char seg[64];
	char *p, *q, path[64];
	int fd, fd2, st;
	size_t len;	/* the object's at last: only on 64 bits it reserves addresses to grow (ap/gnu/mman.c) */
	pid_t pid;

	len = sizeof(void *) == 8 ? 2<<20 : 1<<20;
	snprintf(seg, sizeof seg, "#g/apegnutest.%d", getpid());
	if(mkdir(seg, 0700) == 0){
		check("a new segment is 0660, as front's (create's 0700 not taken)", segmode(seg) == 0660, "%#o", segmode(seg));
		rmdir(seg);
	} else
		check("a segment by mkdir", 0, "%s", strerror(errno));
	fd = memfd_create("apegnutest", MFD_CLOEXEC);
	check("memfd_create", fd >= 0, "%s", strerror(errno));
	if(fd < 0)
		return;
	check("mmap of a memfd before ftruncate fails", mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0) == MAP_FAILED, NULL);
	check("ftruncate a memfd", ftruncate(fd, 1<<20) == 0, "%s", strerror(errno));
	p = mmap(NULL, 1<<20, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0);
	check("mmap MAP_SHARED of a memfd", p != MAP_FAILED, "%s", strerror(errno));
	if(p == MAP_FAILED){
		close(fd);
		return;
	}
	q = mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 8192);
	check("a second mmap: the same memory at an offset", q == p + 8192, "%p %p", p, q);
	strcpy(p + 8192, "parent");
	if(len > 1<<20)
		check("ftruncate larger, within what it reserved", ftruncate(fd, len) == 0, "%s", strerror(errno));
	else
		check("ftruncate larger fails: nothing reserved", ftruncate(fd, 2<<20) < 0 && errno == EFBIG, "%s", strerror(errno));
	switch(pid = fork()){
	case -1:
		check("fork", 0, "%s", strerror(errno));
		break;
	case 0:
		munmap(q, 4096);
		munmap(p, 1<<20);
		p = mmap(NULL, len, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0);
		if(p == MAP_FAILED || strcmp(p + 8192, "parent") != 0)
			_exit(1);
		strcpy(p + len - 4096 + 5, "child");
		_exit(0);
	default:
		waitpid(pid, &st, 0);
		check("another mapping in the child sees the parent's bytes", WIFEXITED(st) && WEXITSTATUS(st) == 0, "%#x", st);
		check("the child's write seen here", strcmp(p + len - 4096 + 5, "child") == 0, NULL);
	}
	fd2 = dup(fd);
	if(fd2 >= 0){
		q = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd2, 0);
		check("mmap of a dup: the same segment", q == p, "%p %p", p, q);
		if(q != MAP_FAILED)
			munmap(q, 4096);
		close(fd2);
	}
	/* 9front-ng: a private mapping is a copy (xkbcommon maps Wayland's keymap so) */
	q = mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_PRIVATE, fd, 8192);
	check("mmap MAP_PRIVATE of a memfd: a copy of its bytes", q != MAP_FAILED && q != p + 8192 && strcmp(q, "parent") == 0, "%p", q);
	if(q != MAP_FAILED){
		strcpy(q, "copy");
		check("written, the memfd's bytes stay", strcmp(p + 8192, "parent") == 0, NULL);
		munmap(q, 4096);
	}
	munmap(p + 8192, 4096);
	check("munmap of the last mapping", munmap(p, 1<<20) == 0, NULL);
	snprintf(path, sizeof path, "#g/ape.memfd.%d.0", getpid());
	check("the memfd's segment in #g while open", access(path, 0) == 0, "%s", path);
	check("its mode 0600 (devsegment gives 0660, as front; a wstat of ctl after the create)", segmode(path) == 0600, "%#o", segmode(path));
	close(fd);
	check("gone with the last descriptor", access(path, 0) < 0, "%s", path);

	fd = shm_open("/apegnutest", O_RDWR|O_CREAT|O_EXCL, 0600);
	check("shm_open O_CREAT", fd >= 0, "%s", strerror(errno));
	if(fd >= 0){
		check("shm_open O_EXCL of an existing one: EEXIST", shm_open("/apegnutest", O_RDWR|O_CREAT|O_EXCL, 0600) < 0 && errno == EEXIST, NULL);
		check("shm_open's segment has its mode, 0600", segmode("#g/ape.shm.apegnutest") == 0600, "%#o", segmode("#g/ape.shm.apegnutest"));
		ftruncate(fd, 4096);
		p = mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0);
		if(p != MAP_FAILED)
			strcpy(p, "named");
		fd2 = shm_open("/apegnutest", O_RDWR, 0);
		q = fd2 >= 0 ? mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd2, 0) : MAP_FAILED;
		check("shm_open by name: the same memory", p != MAP_FAILED && q == p && strcmp(q, "named") == 0, NULL);
		if(q != MAP_FAILED)
			munmap(q, 4096);
		if(p != MAP_FAILED)
			munmap(p, 4096);
		close(fd2);
		close(fd);
		check("shm_unlink", shm_unlink("/apegnutest") == 0 && shm_open("/apegnutest", O_RDWR, 0) < 0, NULL);
	}
}

/*
 * 9space: a shared memory object mapped by a program that inherited its
 * segment (attached by the parent, kept over fork and exec): its own
 * segattach fails ("segments overlap") and APE takes the attached one.
 * Before, the mmap failed: on the X1 every program wsys started could not
 * map Mesa's shader cache index, so the cache stayed off.
 */
static void
testshminherit(char *argv0)
{
	char *p;
	int fd, pid, st;

	fd = shm_open("/apegnutest.inherit", O_RDWR|O_CREAT|O_EXCL, 0600);
	if(fd < 0){
		check("shm_open for the inherit test", 0, "%s", strerror(errno));
		return;
	}
	ftruncate(fd, 4096);
	p = mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0);
	if(p == MAP_FAILED){
		check("mmap for the inherit test", 0, "%s", strerror(errno));
		close(fd);
		shm_unlink("/apegnutest.inherit");
		return;
	}
	strcpy(p, "inherited");
	st = -1;
	switch(pid = fork()){
	case -1:
		break;
	case 0:
		execl(argv0, argv0, "-shm", NULL);
		_exit(2);
	default:
		waitpid(pid, &st, 0);
	}
	check("a shm object whose segment the program inherited maps (after exec)",
		pid > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0, "status %#x", st);
	check("and the child's write is the parent's memory", strcmp(p, "child") == 0, "%s", p);
	munmap(p, 4096);
	close(fd);
	shm_unlink("/apegnutest.inherit");
}

/*
 * 9space: the logged-in user is known to getpwuid and getpwnam, with
 * /adm/users or without it (gefs: run.rc runs "-pw" with /adm hidden), as
 * foot and others look up their own user for the shell and home
 */
static void
testgetpw(void)
{
	struct passwd *p;
	char *l, name[64];
	uid_t uid;

	l = getlogin();
	check("getlogin", l != NULL, "null");
	if(l == NULL)
		return;
	snprintf(name, sizeof name, "%s", l);
	uid = getuid();
	p = getpwuid(uid);
	check("getpwuid(getuid()) is the logged-in user", p != NULL && strcmp(p->pw_name, name) == 0,
		"%s", p ? p->pw_name : "null");
	if(p != NULL)
		check("with its home and rc", strncmp(p->pw_dir, "/usr/", 5) == 0 &&
			strcmp(p->pw_dir+5, name) == 0 && strcmp(p->pw_shell, "/bin/rc") == 0,
			"%s %s", p->pw_dir, p->pw_shell);
	p = getpwnam(name);
	check("getpwnam(getlogin()) has getuid's uid", p != NULL && p->pw_uid == uid,
		"%d", p ? (int)p->pw_uid : -1);
}

/*
 * 9front-ng: a dup of a file (a mounted one: not a stream) polled, the
 * original read, as libwayland does with its fd sources: both read through
 * one buffer, in order; another open of the file has its own offset
 */
static void
testdupfile(void)
{
	char *path = "/tmp/apegnutest.dup", buf[8];
	struct pollfd pf;
	int fd, d2, fd3, n;

	if((fd = open(path, O_RDWR|O_CREAT|O_TRUNC, 0600)) < 0){
		check("create a file for dup", 0, "%s", strerror(errno));
		return;
	}
	write(fd, "abcdef", 6);
	close(fd);
	fd = open(path, O_RDONLY);
	d2 = dup(fd);
	pf.fd = d2;
	pf.events = POLLIN;
	pf.revents = 0;
	check("poll of a file's dup: readable", poll(&pf, 1, 2000) == 1 && (pf.revents & POLLIN), "%#x", pf.revents);
	n = read(fd, buf, 3);
	check("the original read: the start", n == 3 && memcmp(buf, "abc", 3) == 0, "%d", n);
	n = read(d2, buf, 3);
	check("the dup read: the rest", n == 3 && memcmp(buf, "def", 3) == 0, "%d", n);
	check("then the end", read(fd, buf, 3) == 0, NULL);
	fd3 = open(path, O_RDONLY);
	n = read(fd3, buf, 3);
	check("another open: its own offset", n == 3 && memcmp(buf, "abc", 3) == 0, "%d", n);
	close(fd3);
	close(d2);
	close(fd);
	unlink(path);
}

/*
 * 9front-ng: descriptors over a PF_UNIX socket (sendmsg/recvmsg,
 * SCM_RIGHTS: Wayland's way to hand over shared memory): a child connects
 * and sends a memfd with some data; the parent takes the data in two
 * reads (the rest waits in the pipe: poll says so), maps the memfd and
 * sees the child's bytes; a plain write reads as plain data
 */
static void
testscm(void)
{
	struct sockaddr_un a;
	struct msghdr m;
	struct iovec iov;
	struct cmsghdr *c;
	struct pollfd pf;
	char buf[64], cbuf[CMSG_SPACE(sizeof(int))];
	char *p;
	int s, cs, fd, st, mfd;
	pid_t pid;

	memset(&a, 0, sizeof a);
	a.sun_family = AF_UNIX;
	strcpy(a.sun_path, "/tmp/apegnutest.sock");
	s = socket(AF_UNIX, SOCK_STREAM, 0);
	if(s < 0 || bind(s, (struct sockaddr *)&a, sizeof a) < 0 || listen(s, 1) < 0){
		check("PF_UNIX socket, bind, listen", 0, "%s", strerror(errno));
		return;
	}
	switch(pid = fork()){
	case -1:
		check("fork", 0, "%s", strerror(errno));
		return;
	case 0:
		cs = socket(AF_UNIX, SOCK_STREAM, 0);
		if(cs < 0 || connect(cs, (struct sockaddr *)&a, sizeof a) < 0)
			_exit(1);
		mfd = memfd_create("scm", 0);
		if(mfd < 0 || ftruncate(mfd, 4096) < 0)
			_exit(2);
		p = mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_SHARED, mfd, 0);
		if(p == MAP_FAILED)
			_exit(3);
		strcpy(p, "through the socket");
		memset(&m, 0, sizeof m);
		iov.iov_base = "0123456789abcdef";
		iov.iov_len = 16;
		m.msg_iov = &iov;
		m.msg_iovlen = 1;
		m.msg_control = cbuf;
		m.msg_controllen = sizeof cbuf;
		c = CMSG_FIRSTHDR(&m);
		c->cmsg_level = SOL_SOCKET;
		c->cmsg_type = SCM_RIGHTS;
		c->cmsg_len = CMSG_LEN(sizeof(int));
		memcpy(CMSG_DATA(c), &mfd, sizeof(int));
		if(sendmsg(cs, &m, MSG_NOSIGNAL) != 16)
			_exit(4);
		if(write(cs, "plain", 5) != 5)
			_exit(5);
		/* the parent has it: this one's descriptor and mapping may go */
		read(cs, buf, 1);
		_exit(0);
	}
	fd = accept(s, NULL, NULL);
	check("accept", fd >= 0, "%s", strerror(errno));
	if(fd < 0)
		return;
	memset(&m, 0, sizeof m);
	iov.iov_base = buf;
	iov.iov_len = 10;
	m.msg_iov = &iov;
	m.msg_iovlen = 1;
	m.msg_control = cbuf;
	m.msg_controllen = sizeof cbuf;
	check("recvmsg: 10 of the 16 bytes", recvmsg(fd, &m, MSG_CMSG_CLOEXEC) == 10 && memcmp(buf, "0123456789", 10) == 0, NULL);
	c = CMSG_FIRSTHDR(&m);
	mfd = -1;
	if(c != NULL && c->cmsg_level == SOL_SOCKET && c->cmsg_type == SCM_RIGHTS && c->cmsg_len == CMSG_LEN(sizeof(int)))
		memcpy(&mfd, CMSG_DATA(c), sizeof(int));
	check("SCM_RIGHTS: a descriptor came", mfd >= 0, NULL);
	pf.fd = fd;
	pf.events = POLLIN;
	pf.revents = 0;
	check("poll: the rest is there", poll(&pf, 1, 1000) == 1 && (pf.revents & POLLIN), NULL);
	m.msg_control = NULL;
	m.msg_controllen = 0;
	iov.iov_len = sizeof buf;
	check("recvmsg: the other 6", recvmsg(fd, &m, 0) == 6 && memcmp(buf, "abcdef", 6) == 0, NULL);
	check("recvmsg of a plain write: its data", recvmsg(fd, &m, 0) == 5 && memcmp(buf, "plain", 5) == 0, NULL);
	if(mfd >= 0){
		p = mmap(NULL, 4096, PROT_READ, MAP_SHARED, mfd, 0);
		check("the passed memfd maps the sender's memory", p != MAP_FAILED && strcmp(p, "through the socket") == 0, NULL);
		if(p != MAP_FAILED)
			munmap(p, 4096);
		close(mfd);
	}
	write(fd, "x", 1);
	waitpid(pid, &st, 0);
	check("the sender", WIFEXITED(st) && WEXITSTATUS(st) == 0, "%#x", st);
	close(fd);
	close(s);
	unlink("/tmp/apegnutest.sock");
}

/*
 * 9space: two sockets with the same last element are two (their entries in
 * /srv were one: dune's in each directory), a relative path is the one at
 * bind; accept on a socket whose entry is gone fails (it looped)
 */
static void
testunixnames(void)
{
	static char *dir[2] = {"/tmp/apeun1", "/tmp/apeun2"};
	struct sockaddr_un a;
	char c, path[64], cwd[256];
	int i, s[2], cs, fd, st;
	pid_t pid;

	if(getcwd(cwd, sizeof cwd) == NULL)
		strcpy(cwd, "/");
	for(i = 0; i < 2; i++){
		mkdir(dir[i], 0777);
		memset(&a, 0, sizeof a);
		a.sun_family = AF_UNIX;
		strcpy(a.sun_path, i == 0 ? "/tmp/apeun1/s" : "./x/../s");
		if(chdir(dir[i]) < 0 || (s[i] = socket(AF_UNIX, SOCK_STREAM, 0)) < 0 ||
		    bind(s[i], (struct sockaddr *)&a, sizeof a) < 0 || chdir(cwd) < 0 || listen(s[i], 1) < 0){
			check("two Unix sockets", 0, "%s", strerror(errno));
			return;
		}
	}
	for(i = 0; i < 2; i++){
		if((pid = fork()) == 0){
			snprintf(a.sun_path, sizeof a.sun_path, "%s/s", dir[i]);
			cs = socket(AF_UNIX, SOCK_STREAM, 0);
			if(cs < 0 || connect(cs, (struct sockaddr *)&a, sizeof a) < 0)
				_exit(1);
			c = '0' + i;
			write(cs, &c, 1);
			read(cs, &c, 1);
			_exit(0);
		}
		alarm(20);	/* the wrong socket: accept waits */
		fd = accept(s[i], NULL, NULL);
		c = 0;
		if(fd >= 0)
			read(fd, &c, 1);
		alarm(0);
		check(i == 0 ? "Unix sockets of one name: the first" : "Unix sockets of one name: the second",
			c == '0' + i, "%d %#x %s", fd, c, strerror(errno));
		if(fd >= 0){
			write(fd, "x", 1);
			close(fd);
		}
		waitpid(pid, &st, 0);
	}
	/* the entries go: nobody can connect any more */
	{
		DIR *d;
		struct dirent *e;

		if((d = opendir("/srv")) != NULL){
			while((e = readdir(d)) != NULL)
				if(strncmp(e->d_name, "UD.", 3) == 0 && strlen(e->d_name) == 3+16+2 && strcmp(e->d_name+3+16, ".s") == 0){
					snprintf(path, sizeof path, "/srv/%s", e->d_name);
					unlink(path);
				}
			closedir(d);
		}
	}
	alarm(20);
	errno = 0;
	fd = accept(s[0], NULL, NULL);
	alarm(0);
	check("accept, the socket's entry gone", fd == -1 && errno == EINVAL, "%d %s", fd, strerror(errno));
	{
		struct stat d;

		i = stat("/tmp/apeun1/s", &d) == 0 && chmod("/tmp/apeun1/s", 0600) == 0 && unlink("/tmp/apeun1/s") == 0;	/* not the second: it was given through ./x, which does not exist */
		check("a Unix socket's name is a file", i, "%s", strerror(errno));
	}
	for(i = 0; i < 2; i++){
		close(s[i]);
		rmdir(dir[i]);
	}
}

static void
testposix(void)
{
	struct rlimit rl;
	size_t big;

	big = SIZE_MAX;	/* not a constant: gcc would warn of the bound */
	check("strncasecmp(SIZE_MAX)", strncasecmp("ABC", "abd", big) < 0, NULL);
	check("strncasecmp(3)", strncasecmp("ABCx", "abcy", 3) == 0, NULL);
	check("fsync", fsync(1) == 0, NULL);
	check("getrlimit(RLIMIT_STACK)", getrlimit(RLIMIT_STACK, &rl) == 0 && rl.rlim_cur > 0, NULL);
	/* 9space: POSIX's strerror_r without _GNU_SOURCE, as glibc's */
	{
		char eb[64], small[4];
		int r;

		r = strerror_r(ENOENT, eb, sizeof eb);
		check("strerror_r (POSIX): 0 and the message", r == 0 && strcmp(eb, strerror(ENOENT)) == 0, "%d %s", r, eb);
		r = strerror_r(ENOENT, small, sizeof small);
		check("strerror_r (POSIX): ERANGE, cut", r == ERANGE && strlen(small) == sizeof small - 1, "%d", r);
	}
	/* 9space: POSIX's getlogin_r: 0 and getlogin's name, ERANGE if short */
	{
		char lb[64], tiny[1];
		char *g;
		int r;

		r = getlogin_r(lb, sizeof lb);
		g = getlogin();
		check("getlogin_r (POSIX): 0, getlogin's name", r == 0 && g != NULL && strcmp(lb, g) == 0, "%d", r);
		check("getlogin_r (POSIX): ERANGE", getlogin_r(tiny, sizeof tiny) == ERANGE, NULL);
	}
	/* 9space: fstat tells a socket (S_IFSOCK, its own value) from a pipe */
	{
		struct stat st;
		int sv[2], p[2], s, d;

		check("S_IFSOCK is not S_IFIFO", S_IFSOCK != S_IFIFO, NULL);
		if(pipe(p) == 0){
			check("fstat of a pipe: S_ISFIFO, not S_ISSOCK",
				fstat(p[0], &st) == 0 && S_ISFIFO(st.st_mode) && !S_ISSOCK(st.st_mode), "%#o", (unsigned)st.st_mode);
			close(p[0]);
			close(p[1]);
		}
		if(socketpair(AF_UNIX, SOCK_STREAM, 0, sv) == 0){
			check("fstat of a socketpair's end: S_ISSOCK", fstat(sv[0], &st) == 0 && S_ISSOCK(st.st_mode), "%#o", (unsigned)st.st_mode);
			d = dup(sv[1]);
			check("and of a dup of it", d >= 0 && fstat(d, &st) == 0 && S_ISSOCK(st.st_mode), "%#o", (unsigned)st.st_mode);
			close(d);
			close(sv[0]);
			close(sv[1]);
		}else
			check("socketpair", 0, "%s", strerror(errno));
		s = socket(AF_INET, SOCK_STREAM, 0);
		check("fstat of a TCP socket: S_ISSOCK", s >= 0 && fstat(s, &st) == 0 && S_ISSOCK(st.st_mode), "%#o", (unsigned)st.st_mode);
		if(s >= 0)
			close(s);
	}
	/* 9space: getprotobynumber, cs(8)'s answer to getprotobyname turned round */
	{
		struct protoent *pe;
		int num;

		pe = getprotobyname("tcp");
		check("getprotobyname(tcp)", pe != NULL && pe->p_proto == 6, "%d", pe ? pe->p_proto : -1);
		num = pe != NULL ? pe->p_proto : 6;
		pe = getprotobynumber(num);
		check("getprotobynumber(6): tcp", pe != NULL && strcmp(pe->p_name, "tcp") == 0, "%s", pe ? pe->p_name : "nil");
	}
}

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static long counter;
static int ready, others;
static pthread_t mainself;

static void *
worker(void *v)
{
	int i;

	for(i = 0; i < 20000; i++){
		pthread_mutex_lock(&mu);
		counter++;
		pthread_mutex_unlock(&mu);
	}
	pthread_mutex_lock(&mu);
	ready++;
	if(!pthread_equal(pthread_self(), mainself))
		others++;
	pthread_cond_broadcast(&cv);
	pthread_mutex_unlock(&mu);
	return v;
}

static void
testthreads(void)
{
	pthread_t t[4];
	void *r;
	int i, ok;

	mainself = pthread_self();
	check("pthread_self", pthread_equal(mainself, pthread_self()), NULL);
	ok = 1;
	for(i = 0; i < 4; i++)
		ok &= pthread_create(&t[i], NULL, worker, (void*)(uintptr_t)i) == 0;
	check("pthread_create", ok, NULL);
	pthread_mutex_lock(&mu);
	while(ready < 4)
		pthread_cond_wait(&cv, &mu);
	pthread_mutex_unlock(&mu);
	ok = 1;
	for(i = 0; i < 4; i++)
		ok &= pthread_join(t[i], &r) == 0 && r == (void*)(uintptr_t)i;
	check("pthread_join", ok, NULL);
	check("mutex: 4 x 20000", counter == 80000, "%ld", counter);
	check("pthread_self in threads", others == 4, "%d", others);
}

/* 9space: pthread_cleanup_push/pop: pop(0) drops, pop(1) runs, pthread_exit
 * runs the rest, last pushed first */
static char cleanorder[8];
static int ncleanorder;

static void
cleanup(void *v)
{
	cleanorder[ncleanorder++] = *(char*)v;
}

static void *
cleanthread(void *v)
{
	static char a = 'a', b = 'b', c = 'c', d = 'd';

	pthread_cleanup_push(cleanup, &a);
	pthread_cleanup_push(cleanup, &b);
	pthread_cleanup_push(cleanup, &c);
	pthread_cleanup_pop(0);
	pthread_cleanup_push(cleanup, &d);
	pthread_cleanup_pop(1);
	pthread_exit(v);
	pthread_cleanup_pop(0);
	pthread_cleanup_pop(0);
	return NULL;
}

static void
testcleanup(void)
{
	pthread_t t;
	void *r;

	r = NULL;
	check("pthread_cleanup_push/pop, pthread_exit runs the rest",
		pthread_create(&t, NULL, cleanthread, (void*)7) == 0 && pthread_join(t, &r) == 0 &&
		r == (void*)7 && ncleanorder == 3 && memcmp(cleanorder, "dba", 3) == 0,
		"%.*s", ncleanorder, cleanorder);
}

/*
 * 9space: kill(2) of a signal already pending succeeds (POSIX), also when
 * the proc's queue of notes is full (it said EPERM): a stopped child gets
 * ten SIGUSR1, then a different note fails while the queue is full
 */
static volatile int usr1count;

static void
countusr1(int sig)
{
	usr1count++;
}

static void
testkillpending(void)
{
	int p[2], i, ok, st, fd, last;
	pid_t pid;
	char buf[64], c;

	if(pipe(p) < 0)
		return;
	pid = fork();
	if(pid == 0){
		/*
		 * spins without system calls: a stop (ctl) takes it at a clock
		 * interrupt (one sleeping in pause would never get to it)
		 */
		signal(SIGUSR1, countusr1);
		write(p[1], "r", 1);
		for(last = 0;;)
			if(usr1count != last){
				last = usr1count;
				c = '0' + last;
				write(p[1], &c, 1);
			}
	}
	read(p[0], &c, 1);
	snprintf(buf, sizeof buf, "/proc/%d/ctl", pid);
	fd = open(buf, O_WRONLY);
	ok = fd >= 0 && write(fd, "stop", 4) == 4;
	check("stop the child", ok, "%s", strerror(errno));
	for(i = 0; ok && i < 10; i++)
		ok = kill(pid, SIGUSR1) == 0;
	check("ten SIGUSR1 to a stopped proc: all posted", ok, "the %dth: %s", i, strerror(errno));
	check("a different one with the queue full: fails", kill(pid, SIGUSR2) < 0, NULL);
	if(fd >= 0){
		write(fd, "start", 5);
		close(fd);
	}
	/* delivered: once per note queued (5), not ten times */
	sleep(1);
	kill(pid, SIGKILL);
	waitpid(pid, &st, 0);
	close(p[1]);
	i = 0;
	while(read(p[0], &c, 1) == 1)
		i = c - '0';
	close(p[0]);
	check("the child handled it, once per queued note", i >= 1 && i <= 5, "%d", i);
}

/*
 * 9space: fork's child keeps the forking thread's values of pthread keys,
 * from main and from a thread: the port gcc's __thread is emutls on them
 * (this test's own build, the host gcc, has none: no __thread here)
 */
static pthread_key_t forkkey;

static int
forkkeeps(int v)
{
	pid_t pid;
	int st;

	pthread_setspecific(forkkey, (void*)(uintptr_t)v);
	pid = fork();
	if(pid == 0)
		_exit(pthread_getspecific(forkkey) == (void*)(uintptr_t)v ? 0 : 1);
	return pid > 0 && waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

/* a child that a thread forked: the same pthread_self, and its return from the thread's function ends the child */
static void *
forkself(void *v)
{
	pthread_t me;
	int pid, st;

	me = pthread_self();
	pid = fork();
	if(pid == 0){
		if(!pthread_equal(me, pthread_self()))
			_exit(9);
		return NULL;
	}
	st = -1;
	waitpid(pid, &st, 0);
	return (void*)(uintptr_t)st;
}

static void *
forkthread(void *v)
{
	return (void*)(uintptr_t)forkkeeps(23);
}

static void
testforktls(void)
{
	pthread_t t;
	void *r;

	pthread_key_create(&forkkey, NULL);
	check("fork from main: the child keeps its key values", forkkeeps(17), NULL);
	r = (void*)1;
	check("fork from a thread: the child has its pthread_self, returns from it",
		pthread_create(&t, NULL, forkself, NULL) == 0 && pthread_join(t, &r) == 0 && r == NULL, "%p", r);
	check("fork from a thread: the child keeps its values",
		pthread_create(&t, NULL, forkthread, NULL) == 0 && pthread_join(t, &r) == 0 && r == (void*)1, NULL);
}

/*
 * 9space: sigaltstack (notestack(2)): a handler runs on the stack set,
 * which says SS_ONSTACK there and cannot be changed from it; a thread
 * starts without one, a forked child keeps it
 */
static char *altbase;
static volatile uintptr_t althere;
static volatile int altflags, altchange;

static void
althandler(int sig)
{
	stack_t cur, nw;
	char here;

	althere = (uintptr_t)&here;
	altflags = sigaltstack(NULL, &cur) == 0 ? cur.ss_flags : -1;
	nw.ss_sp = altbase;
	nw.ss_size = SIGSTKSZ;
	nw.ss_flags = 0;
	altchange = sigaltstack(&nw, NULL) < 0 && errno == EPERM;
}

static void *
altthread(void *v)
{
	stack_t cur;

	return (void*)(uintptr_t)(sigaltstack(NULL, &cur) == 0 && cur.ss_flags == SS_DISABLE);
}

static void
testaltstack(void)
{
	struct sigaction sa;
	stack_t ss, cur;
	pthread_t t;
	void *r;
	int st;
	pid_t pid;

	check("sigaltstack: none at first", sigaltstack(NULL, &cur) == 0 && cur.ss_flags == SS_DISABLE, "%d", cur.ss_flags);
	altbase = malloc(SIGSTKSZ);
	ss.ss_sp = altbase;
	ss.ss_size = MINSIGSTKSZ - 1;
	ss.ss_flags = 0;
	check("sigaltstack below MINSIGSTKSZ: ENOMEM", sigaltstack(&ss, NULL) < 0 && errno == ENOMEM, NULL);
	ss.ss_size = SIGSTKSZ;
	check("sigaltstack set", sigaltstack(&ss, NULL) == 0 && sigaltstack(NULL, &cur) == 0 &&
		cur.ss_sp == altbase && cur.ss_size == SIGSTKSZ && cur.ss_flags == 0, NULL);
	memset(&sa, 0, sizeof sa);
	sa.sa_handler = althandler;
	sa.sa_flags = SA_ONSTACK;
	sigaction(SIGUSR1, &sa, NULL);
	raise(SIGUSR1);
	check("the handler runs on the alternate stack",
		althere > (uintptr_t)altbase && althere <= (uintptr_t)altbase + SIGSTKSZ,
		"%#" PRIxPTR " not in %p+%d", althere, altbase, SIGSTKSZ);
	check("SS_ONSTACK in the handler", altflags == SS_ONSTACK, "%d", altflags);
	check("no change while on it: EPERM", altchange, NULL);
	check("a thread starts without one",
		pthread_create(&t, NULL, altthread, NULL) == 0 && pthread_join(t, &r) == 0 && r == (void*)1, NULL);
	pid = fork();
	if(pid == 0)
		_exit(sigaltstack(NULL, &cur) == 0 && cur.ss_sp == altbase && cur.ss_flags == 0 ? 0 : 1);
	check("a forked child keeps it", pid > 0 && waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0, NULL);
	ss.ss_flags = SS_DISABLE;
	check("SS_DISABLE", sigaltstack(&ss, NULL) == 0 && sigaltstack(NULL, &cur) == 0 && cur.ss_flags == SS_DISABLE, NULL);
	althere = 0;
	raise(SIGUSR1);
	check("then the handler runs on the stack it interrupted",
		althere != 0 && (althere <= (uintptr_t)altbase || althere > (uintptr_t)altbase + SIGSTKSZ), NULL);
	signal(SIGUSR1, SIG_DFL);
	free(altbase);
}

/* main's locals shared with threads: main runs on shared memory (pthread.c's
 * __plan9_mainstack, from APE's _apemain: the tree links without --wrap=main) */
struct Shared {
	pthread_mutex_t	mu;
	long	n;
};

static void *
addlocal(void *v)
{
	struct Shared *sh = v;
	int i;

	for(i = 0; i < 10000; i++){
		pthread_mutex_lock(&sh->mu);
		sh->n++;
		pthread_mutex_unlock(&sh->mu);
	}
	return NULL;
}

static void
testlocals(void)
{
	struct Shared sh;
	pthread_t t[2];

	pthread_mutex_init(&sh.mu, NULL);
	sh.n = 0;
	pthread_create(&t[0], NULL, addlocal, &sh);
	pthread_create(&t[1], NULL, addlocal, &sh);
	pthread_join(t[0], NULL);
	pthread_join(t[1], NULL);
	check("threads on main's locals", sh.n == 20000, "%ld", sh.n);
}

static int pfd[2];

static void *
writer(void *v)
{
	usleep(200*1000);
	write(pfd[1], "hello", 5);
	return v;
}

static void
testselect(void)
{
	char buf[16];
	pthread_t w;
	fd_set rf;
	struct timeval tv;
	struct pollfd pf;
	int n;

	if(pipe(pfd) < 0){
		check("pipe", 0, "%s", strerror(errno));
		return;
	}
	pf.fd = pfd[0];
	pf.events = POLLIN;
	check("poll: nothing yet", poll(&pf, 1, 100) == 0, NULL);
	pthread_create(&w, NULL, writer, NULL);
	FD_ZERO(&rf);
	FD_SET(pfd[0], &rf);
	tv.tv_sec = 5;
	tv.tv_usec = 0;
	n = select(pfd[0]+1, &rf, NULL, NULL, &tv);
	check("select: a thread's write", n == 1 && FD_ISSET(pfd[0], &rf), "%d", n);
	check("poll: ready", poll(&pf, 1, 0) == 1 && (pf.revents & POLLIN), NULL);
	n = read(pfd[0], buf, sizeof buf);
	check("read after select", n == 5 && memcmp(buf, "hello", 5) == 0, "%d", n);
	pthread_join(w, NULL);
}

/*
 * APE's read buffering (ap/gnu/buf.c) without threads: a forked child
 * writes; more than a buffer holds (PERFDMAX 16K: the copy proc waits
 * for room); the end (EOF, POLLHUP); two descriptors; close of a buffered
 * descriptor (its copy proc goes); fork after buffering (the child reads
 * its descriptor itself).
 */
static void
testbuf(void)
{
	char buf[8192], c;
	int a[2], b[2], n, total, st, ok;
	pid_t pid;
	fd_set rf;
	struct timeval tv;
	struct pollfd pf[2];
	long want;
	int i;

	if(pipe(a) < 0 || pipe(b) < 0){
		check("buf: pipes", 0, "%s", strerror(errno));
		return;
	}
	pid = fork();
	if(pid == 0){
		close(a[0]);
		close(b[0]);
		usleep(100*1000);
		write(b[1], "B", 1);	/* the second descriptor first */
		for(i = 0; i < 100000; i++){	/* 100000 bytes: six buffers */
			c = i % 251;
			write(a[1], &c, 1);
		}
		close(a[1]);
		close(b[1]);
		_exit(0);
	}
	close(a[1]);
	close(b[1]);
	FD_ZERO(&rf);
	FD_SET(a[0], &rf);
	FD_SET(b[0], &rf);
	tv.tv_sec = 5;
	tv.tv_usec = 0;
	n = select((a[0] > b[0] ? a[0] : b[0]) + 1, &rf, NULL, NULL, &tv);
	check("buf: select on two, without threads", n >= 1 && (FD_ISSET(a[0], &rf) || FD_ISSET(b[0], &rf)), "%d", n);
	pf[0].fd = b[0];
	pf[0].events = POLLIN;
	n = poll(pf, 1, 5000);
	check("buf: poll, the second", n == 1 && (pf[0].revents & POLLIN) && read(b[0], &c, 1) == 1 && c == 'B', "%d", n);
	/* all of it, through select, in order */
	total = 0;
	ok = 1;
	for(;;){
		FD_ZERO(&rf);
		FD_SET(a[0], &rf);
		tv.tv_sec = 5;
		tv.tv_usec = 0;
		if(select(a[0]+1, &rf, NULL, NULL, &tv) != 1){
			ok = 0;
			break;
		}
		n = read(a[0], buf, sizeof buf);
		if(n <= 0)
			break;
		for(i = 0; i < n; i++)
			if((unsigned char)buf[i] != (total+i) % 251)
				ok = 0;
		total += n;
	}
	want = 100000;
	check("buf: 100000 bytes through select, in order, then EOF", ok && total == want && n == 0, "%d bytes, ok %d", total, ok);
	pf[0].fd = a[0];
	pf[0].events = POLLIN;
	check("buf: poll after the end: POLLHUP", poll(pf, 1, 0) == 1 && (pf[0].revents & POLLHUP), "%x", pf[0].revents);
	pf[1].fd = b[0];
	pf[1].events = POLLIN;
	n = poll(pf+1, 1, 5000);
	check("buf: the second's end", n == 1 && read(b[0], &c, 1) == 0, "%d", n);
	check("buf: close of buffered descriptors", close(a[0]) == 0 && close(b[0]) == 0, NULL);
	check("buf: the writer", waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0, "%x", st);

	/* close while the copy proc waits in a read: it goes */
	if(pipe(a) < 0)
		return;
	pf[0].fd = a[0];
	pf[0].events = POLLIN;
	check("buf: poll times out", poll(pf, 1, 50) == 0, NULL);
	check("buf: close with a copy proc reading", close(a[0]) == 0, NULL);
	close(a[1]);

	/* fork after buffering: the child reads the descriptor itself */
	if(pipe(a) < 0)
		return;
	pf[0].fd = a[0];
	pf[0].events = POLLIN;
	poll(pf, 1, 10);
	pid = fork();
	if(pid == 0){
		n = read(a[0], buf, sizeof buf);
		_exit(n == 2 && memcmp(buf, "hi", 2) == 0 ? 0 : 1);
	}
	usleep(100*1000);
	write(a[1], "hi", 2);
	/* the parent's copy proc may take it first: then give it back */
	usleep(100*1000);
	if(poll(pf, 1, 0) == 1){
		n = read(a[0], buf, sizeof buf);
		write(a[1], buf, n);
	}
	check("buf: fork after buffering", waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0, "%x", st);
	close(a[0]);
	close(a[1]);
}

static void *
sleeper(void *v)
{
	for(;;)
		sleep(1);
	return v;
}

/* 9front-ng: getentropy (POSIX.1-2024): random bytes from /dev/random, at most 256 */
static void
testentropy(void)
{
	unsigned char a[32], b[32], big[257];
	int i, zero;

	check("getentropy 32 bytes", getentropy(a, sizeof a) == 0, "%s", strerror(errno));
	check("getentropy again", getentropy(b, sizeof b) == 0, "%s", strerror(errno));
	zero = 1;
	for(i = 0; i < 32; i++)
		if(a[i] != 0)
			zero = 0;
	check("getentropy: not all zero", !zero, NULL);
	check("getentropy: two calls differ", memcmp(a, b, sizeof a) != 0, NULL);
	errno = 0;
	check("getentropy of 257 bytes: EINVAL", getentropy(big, sizeof big) < 0 && errno == EINVAL, "errno %d", errno);
}

static mtx_t c11m;
static cnd_t c11c;
static int c11v;
static tss_t c11k;
static once_flag c11once = ONCE_FLAG_INIT;
static int c11ones;

static void c11one(void) { c11ones++; }

static int
c11thread(void *a)
{
	tss_set(c11k, a);
	mtx_lock(&c11m);
	c11v = (int)(intptr_t)tss_get(c11k);
	cnd_signal(&c11c);
	mtx_unlock(&c11m);
	call_once(&c11once, c11one);
	return 42;
}

static void
testc11threads(void)
{
	thrd_t t;
	int r;
	struct timespec ts;

	check("mtx_init, cnd_init, tss_create", mtx_init(&c11m, mtx_plain) == thrd_success &&
		cnd_init(&c11c) == thrd_success && tss_create(&c11k, NULL) == thrd_success, NULL);
	call_once(&c11once, c11one);
	mtx_lock(&c11m);
	check("thrd_create", thrd_create(&t, c11thread, (void*)7) == thrd_success, NULL);
	while(c11v == 0)
		cnd_wait(&c11c, &c11m);
	mtx_unlock(&c11m);
	check("the thread's tss and the condition", c11v == 7, "%d", c11v);
	check("thrd_join: its result", thrd_join(t, &r) == thrd_success && r == 42, "%d", r);
	check("call_once: once", c11ones == 1, "%d", c11ones);
	check("tss_get in main: not the thread's", tss_get(c11k) == NULL, NULL);
	mtx_init(&c11m, mtx_recursive);
	check("mtx_recursive: twice", mtx_lock(&c11m) == thrd_success && mtx_trylock(&c11m) == thrd_success, NULL);
	mtx_unlock(&c11m);
	mtx_unlock(&c11m);
	timespec_get(&ts, TIME_UTC);
	ts.tv_nsec += 20000000;
	if(ts.tv_nsec >= 1000000000){
		ts.tv_sec++;
		ts.tv_nsec -= 1000000000;
	}
	mtx_lock(&c11m);
	check("cnd_timedwait: thrd_timedout", cnd_timedwait(&c11c, &c11m, &ts) == thrd_timedout, NULL);
	mtx_unlock(&c11m);
	ts.tv_sec = 0;
	ts.tv_nsec = 1000000;
	check("thrd_sleep", thrd_sleep(&ts, NULL) == 0, NULL);
}

static void
testgetoptlong(void)
{
	static const struct option lo[] = {
		{"config", required_argument, NULL, 'c'},
		{"log-level", optional_argument, NULL, 'l'},
		{"hold", no_argument, NULL, 'H'},
		{NULL, 0, NULL, 0},
	};
	char *argv[] = {"foot", "-Hc", "a.ini", "--log-level=info", "--hold", "-lwarn", "--conf", "b.ini", "-x", "rc", "-l", NULL};
	char got[128];
	int c, n;

	opterr = 0;
	optind = 0;
	got[0] = 0;
	n = 0;
	while((c = getopt_long(11, argv, "+c:Hl::", lo, NULL)) != -1)
		n += snprintf(got + n, sizeof got - n, "%c%s ", c, optarg != NULL ? optarg : "");
	check("getopt_long: short, grouped, long, =, abbreviated, optional, unknown, stops at the command",
		strcmp(got, "H ca.ini linfo H lwarn cb.ini ? ") == 0 && optind == 9, "%s, optind %d", got, optind);
	opterr = 1;
	optind = 1;
}

static void
testgnuext(void)
{
	char tmpl[] = "/tmp/apegnuXXXXXX", buf[64];
	int fd[2], f, n;
	char32_t c;
	mbstate_t st;
	locale_t l;
	struct timeval a = {1, 500}, b = {1, 700}, r;

	check("pipe2 O_CLOEXEC|O_NONBLOCK", pipe2(fd, O_CLOEXEC|O_NONBLOCK) == 0, "%s", strerror(errno));
	check("pipe2: close-on-exec, non-blocking", (fcntl(fd[0], F_GETFD) & FD_CLOEXEC) != 0 &&
		(fcntl(fd[1], F_GETFL) & O_NONBLOCK) != 0, NULL);
	close(fd[0]);
	close(fd[1]);
	errno = 0;
	check("pipe2 with other flags: EINVAL", pipe2(fd, O_APPEND) < 0 && errno == EINVAL, NULL);
	f = mkostemp(tmpl, O_CLOEXEC);
	check("mkostemp O_CLOEXEC", f >= 0 && (fcntl(f, F_GETFD) & FD_CLOEXEC) != 0 && strncmp(tmpl, "/tmp/apegnu", 11) == 0 &&
		strcmp(tmpl + 11, "XXXXXX") != 0, "%s", tmpl);
	if(f >= 0){
		close(f);
		unlink(tmpl);
	}
	f = open("/dev/null", O_RDONLY|O_CLOEXEC);
	check("open O_CLOEXEC: FD_CLOEXEC", f >= 0 && (fcntl(f, F_GETFD) & FD_CLOEXEC) != 0, NULL);
	close(f);
	f = open("/dev/null", O_RDONLY);
	check("open without: not", f >= 0 && (fcntl(f, F_GETFD) & FD_CLOEXEC) == 0, NULL);
	close(f);
	f = open("/tmp", O_RDONLY|O_CLOEXEC|O_DIRECTORY);
	check("open O_DIRECTORY: a directory", f >= 0, "%s", strerror(errno));
	if(f >= 0)
		close(f);
	errno = 0;
	f = open("/dev/null", O_RDONLY|O_DIRECTORY);
	check("open O_DIRECTORY: a file, ENOTDIR", f < 0 && errno == ENOTDIR, "%d %s", f, strerror(errno));
	if(f >= 0)
		close(f);
	check("strchrnul", *strchrnul("abc", 'x') == 0 && *strchrnul("abc", 'b') == 'b', NULL);
	memset(&st, 0, sizeof st);
	check("mbrtoc32 of ö", mbrtoc32(&c, "\xc3\xb6", 2, &st) == 2 && c == 0xf6, NULL);
	check("c32rtomb of €", c32rtomb(buf, 0x20ac, &st) == 3 && memcmp(buf, "\xe2\x82\xac", 3) == 0, NULL);
	check("setlocale(LC_CTYPE, \"\")", setlocale(LC_CTYPE, "") != NULL, NULL);
	l = newlocale(LC_NUMERIC_MASK, "C", (locale_t)0);
	check("newlocale C, uselocale", l != (locale_t)0 && uselocale(l) != (locale_t)0, NULL);
	freelocale(l);
	errno = 0;
	check("newlocale de_DE: ENOENT", newlocale(LC_ALL_MASK, "de_DE", (locale_t)0) == (locale_t)0 && errno == ENOENT, NULL);
	timersub(&b, &a, &r);
	check("timercmp, timersub", timercmp(&a, &b, <) && !timercmp(&a, &b, >=) && r.tv_sec == 0 && r.tv_usec == 200, NULL);
	check("bswap_16/32/64", bswap_16(0x1234) == 0x3412 && bswap_32(0x12345678) == 0x78563412 &&
		bswap_64(0x0102030405060708ULL) == 0x0807060504030201ULL, NULL);

	check("pthread_setname_np", pthread_setname_np(pthread_self(), "apegnu-name") == 0, NULL);
	snprintf(tmpl, sizeof tmpl, "/proc/%d/args", getpid());
	buf[0] = 0;
	if((f = open(tmpl, O_RDONLY)) >= 0){
		n = read(f, buf, sizeof buf - 1);
		buf[n > 0 ? n : 0] = 0;
		close(f);
	}
	check("its /proc/n/args: name [args]", strcmp(buf, "apegnutest [apegnu-name]") == 0, "%s", buf);

	/* syslog to standard error (no /sys/log/apegnutest) */
	if(pipe(fd) == 0){
		int e = dup(2);

		dup2(fd[1], 2);
		openlog("apegnutest", LOG_PERROR|LOG_PID, LOG_USER);
		errno = ENOENT;
		syslog(LOG_ERR, "hello %d: %m", 5);
		closelog();
		dup2(e, 2);
		close(e);
		close(fd[1]);
		n = read(fd[0], buf, sizeof buf - 1);
		buf[n > 0 ? n : 0] = 0;
		close(fd[0]);
		snprintf(tmpl, sizeof tmpl, "apegnutest[%d]: hello 5: ", getpid());
		check("syslog LOG_PERROR, LOG_PID, %m", strncmp(buf, tmpl, strlen(tmpl)) == 0 && buf[strlen(buf)-1] == '\n', "%s", buf);
	}
}

static void
testregex(void)
{
	regex_t re;
	regmatch_t m[3];
	const char *s = "siehe https://9front.org/über-uns oder nicht";
	char buf[64];
	int e;

	e = regcomp(&re, "(https?|ftp)://[^[:space:]]+", REG_EXTENDED);
	check("regcomp ERE", e == 0, "%d", e);
	if(e == 0){
		e = regexec(&re, s, 3, m, 0);
		check("regexec: the URL, through the ü", e == 0 && m[0].rm_so == 6 && m[0].rm_eo == 34 &&
			m[1].rm_so == 6 && m[1].rm_eo == 11 && re.re_nsub == 1,
			"%d: %ld-%ld %ld-%ld", e, (long)m[0].rm_so, (long)m[0].rm_eo, (long)m[1].rm_so, (long)m[1].rm_eo);
		check("regexec: no match", regexec(&re, "kein link", 0, NULL, 0) == REG_NOMATCH, NULL);
		regfree(&re);
	}
	check("REG_ICASE on ÄÖ", regcomp(&re, "^äö$", REG_EXTENDED|REG_ICASE|REG_NOSUB) == 0 &&
		regexec(&re, "ÄÖ", 0, NULL, 0) == 0, NULL);
	regfree(&re);
	e = regcomp(&re, "a(b", REG_EXTENDED);
	regerror(e, &re, buf, sizeof buf);
	check("regerror: Missing ')'", e == REG_EPAREN && strcmp(buf, "Missing ')'") == 0, "%d %s", e, buf);
}

static volatile int ptyalarm, ptyint;

static void ptyonalarm(int s) { (void)s; ptyalarm = 1; }
static void ptyonint(int s) { (void)s; ptyint = 1; }
static volatile int ptywinch;
static void ptyonwinch(int s) { (void)s; ptywinch++; }

/* ms since an earlier ptyms() */
static long
ptyms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/*
 * the master's output until want shows (10 s at most): what came up to
 * its end in got; what came after it stays for the next call
 */
static char ptybuf[1024];
static int nptybuf;

static int
ptyexpect(int m, char *want, char *got, int ngot)
{
	char *e;
	int k, n;

	ptyalarm = 0;
	alarm(10);
	ptybuf[nptybuf] = 0;
	while((e = strstr(ptybuf, want)) == NULL && nptybuf < (int)sizeof ptybuf - 1 && !ptyalarm){
		k = read(m, ptybuf + nptybuf, sizeof ptybuf - 1 - nptybuf);
		if(k <= 0)
			break;
		nptybuf += k;
		ptybuf[nptybuf] = 0;
	}
	alarm(0);
	n = e != NULL ? (int)(e - ptybuf) + (int)strlen(want) : nptybuf;
	snprintf(got, ngot, "%.*s", n, ptybuf);
	memmove(ptybuf, ptybuf + n, nptybuf - n);
	nptybuf -= n;
	ptybuf[nptybuf] = 0;
	return e != NULL;
}

static void
ptysay(char *fmt, ...)
{
	char buf[128];
	va_list a;

	va_start(a, fmt);
	vsnprintf(buf, sizeof buf, fmt, a);
	va_end(a);
	write(1, buf, strlen(buf));
}

/* /env/name as the kernel has it (APE's getenv has its copy from the start) */
static char*
ptyenv(char *name, char *buf, int n)
{
	char path[64];
	int f, k;

	snprintf(path, sizeof path, "/env/%s", name);
	buf[0] = 0;
	if((f = open(path, O_RDONLY)) >= 0){
		k = read(f, buf, n - 1);
		buf[k > 0 ? k : 0] = 0;
		close(f);
	}
	return buf;
}

/* the programs in the pty: an APE one, then rc */
static void
ptychild(char *name)
{
	struct termios t, cooked;
	struct winsize w;
	char buf[64];
	int s, n, c;

	setsid();
	if((s = open(name, O_RDWR)) < 0 || ioctl(s, TIOCSCTTY, 0) < 0)
		_exit(10);
	dup2(s, 0);
	dup2(s, 1);
	dup2(s, 2);
	if(s > 2)
		close(s);
	ptysay("hi isatty=%d tc=%d\n", isatty(0), tcgetattr(0, &cooked) == 0 && (cooked.c_lflag & ICANON) != 0);
	n = read(0, buf, sizeof buf - 1);
	buf[n > 0 ? n : 0] = 0;
	ptysay("got[%s]\n", buf);
	t = cooked;
	t.c_lflag &= ~(ICANON|ECHO);
	t.c_cc[VMIN] = 1;
	tcsetattr(0, TCSANOW, &t);
	ptysay("raw\n");
	n = read(0, buf, sizeof buf - 1);
	buf[n > 0 ? n : 0] = 0;
	ptysay("rawgot[%s]\n", buf);
	tcsetattr(0, TCSANOW, &cooked);
	memset(&w, 0, sizeof w);
	ioctl(0, TIOCGWINSZ, &w);
	ptysay("ws %d %d\n", w.ws_row, w.ws_col);
	if((c = open("/dev/consctl", O_WRONLY)) >= 0)
		write(c, "rawon", 5);
	ptysay("rawon %d\n", c >= 0);
	n = read(0, buf, 1);
	buf[n > 0 ? n : 0] = 0;
	ptysay("cons[%s]\n", buf);
	/* raw as cons(3)'s: Return's CR stays CR (ssh sends it on as typed) */
	n = read(0, buf, 1);
	ptysay("rawcr %02x\n", n == 1 ? (unsigned char)buf[0] : 0);
	if(c >= 0)
		close(c);
	signal(SIGINT, ptyonint);
	/*
	 * the read for ^C non-canonical with a timeout (VTIME 2 s): the
	 * note may come before the read starts (the parent writes ^C as
	 * soon as it sees "sig"); ptyfs then drops the input, and a read
	 * waiting for a line waited for good.  Either way the handler ran
	 */
	t = cooked;
	t.c_lflag &= ~ICANON;
	t.c_cc[VMIN] = 0;
	t.c_cc[VTIME] = 20;
	tcsetattr(0, TCSANOW, &t);
	ptysay("sig\n");
	n = read(0, buf, sizeof buf);
	tcsetattr(0, TCSANOW, &cooked);
	ptysay("int %d %d\n", ptyint, n);

	/* VMIN and VTIME (ptyfs' timer) */
	t = cooked;
	t.c_lflag &= ~(ICANON|ECHO);
	t.c_cc[VMIN] = 3;
	t.c_cc[VTIME] = 0;
	tcsetattr(0, TCSANOW, &t);
	ptysay("min3\n");
	n = read(0, buf, sizeof buf - 1);
	buf[n > 0 ? n : 0] = 0;
	ptysay("min3[%s]\n", buf);
	t.c_cc[VMIN] = 0;
	t.c_cc[VTIME] = 3;
	tcsetattr(0, TCSANOW, &t);
	{
		long t0 = ptyms(), dt;

		n = read(0, buf, sizeof buf - 1);
		dt = ptyms() - t0;
		ptysay("time0 %d %d\n", n, dt >= 250 && dt < 2000);
	}
	t.c_cc[VMIN] = 5;
	t.c_cc[VTIME] = 2;
	tcsetattr(0, TCSANOW, &t);
	ptysay("inter\n");
	n = read(0, buf, sizeof buf - 1);
	buf[n > 0 ? n : 0] = 0;
	ptysay("inter[%s]\n", buf);
	tcsetattr(0, TCSANOW, &cooked);

	/* SIGWINCH: the size changed, the handler runs */
	signal(SIGWINCH, ptyonwinch);
	ptysay("winch on\n");
	{
		long t0 = ptyms();

		while(ptywinch == 0 && ptyms() - t0 < 5000)
			usleep(10000);
	}
	memset(&w, 0, sizeof w);
	ioctl(0, TIOCGWINSZ, &w);
	ptysay("winch %d ws %d %d\n", ptywinch, w.ws_row, w.ws_col);
	/* vt(1)'s way for native programs (ssh): winchon, then interrupt and the size in /env */
	ptyint = 0;
	signal(SIGINT, ptyonint);
	if((c = open("/dev/consctl", O_WRONLY)) >= 0)
		write(c, "winchon", 7);
	ptysay("vt on\n");
	{
		long t0 = ptyms();

		while(ptyint == 0 && ptyms() - t0 < 5000)
			usleep(10000);
	}
	{
		char l[16], k[16];

		ptysay("vt %d lines %s cols %s\n", ptyint, ptyenv("LINES", l, sizeof l), ptyenv("COLS", k, sizeof k));
	}
	if(c >= 0)
		close(c);
	/* rc after this exec: it must not get "winch" (it would die of it) */
	/* then an rc of its own: interactive on the slave (TIOCSCTTY: fd 0 is /dev/cons), its prompt (set: the guest's own is in the environment) */
	execl("/bin/rc", "rc", "-c", "echo native; x=`{read}; echo rc got $x; prompt=('ptyrc% ' '') exec rc", NULL);
	_exit(11);
}

static void
testpty(void)
{
	char got[512], *name;
	struct winsize w = {30, 100, 0, 0};
	int m, st, pid;
	void (*old)(int);

	old = signal(SIGALRM, ptyonalarm);
	m = posix_openpt(O_RDWR|O_NOCTTY);
	check("posix_openpt (ptyfs started)", m >= 0, "%s", strerror(errno));
	if(m < 0)
		return;
	/*
	 * ptyfs is no child of ours: its first proc ends after posting the
	 * service, and its wait message came here (waitpid(-1) returned it,
	 * the SIGCHLD watcher reported it as a child). Without the watcher
	 * WNOHANG says 0 while there is no message, children or not.
	 */
	usleep(300000);
	errno = 0;
	pid = waitpid(-1, &st, WNOHANG);
	check("ptyfs leaves no wait message: waitpid gives no pid", pid <= 0, "%d %d", pid, errno);
	name = ptsname(m);
	check("ptsname: /dev/pttyN", name != NULL && strncmp(name, "/dev/ptty", 9) == 0, "%s", name ? name : "nil");
	check("grantpt, unlockpt", grantpt(m) == 0 && unlockpt(m) == 0, NULL);
	check("TIOCSWINSZ on the master", ioctl(m, TIOCSWINSZ, &w) == 0, "%s", strerror(errno));
	if((pid = fork()) == 0){
		close(m);
		ptychild(name);
	}
	check("the slave a tty with termios; NL is CR NL", ptyexpect(m, "hi isatty=1 tc=1\r\n", got, sizeof got), "%s", got);
	write(m, "abc\177d\r", 6);
	check("a line edited, echoed", ptyexpect(m, "got[abd\r\n]", got, sizeof got) && strstr(got, "abc\b \bd\r\n") != NULL, "%s", got);
	check("raw mode", ptyexpect(m, "raw\r\n", got, sizeof got), "%s", got);
	write(m, "xy", 2);
	check("raw: the bytes at once, no echo", ptyexpect(m, "rawgot[xy]", got, sizeof got) && strcmp(got, "rawgot[xy]") == 0, "%s", got);
	check("TIOCGWINSZ on the slave: the master's size", ptyexpect(m, "ws 30 100", got, sizeof got), "%s", got);
	check("consctl rawon (TIOCSCTTY bound it)", ptyexpect(m, "rawon 1", got, sizeof got), "%s", got);
	write(m, "q", 1);
	check("rawon: a byte, no echo", ptyexpect(m, "cons[q]", got, sizeof got) && strcmp(got, "\r\ncons[q]") == 0, "%s", got);
	write(m, "\r", 1);
	check("rawon: CR stays CR (no ICRNL: ssh sends Return as typed)", ptyexpect(m, "rawcr 0d", got, sizeof got), "%s", got);
	check("SIGINT handler set", ptyexpect(m, "sig\r\n", got, sizeof got), "%s", got);
	write(m, "\003", 1);
	check("^C: interrupt to the note group (SIGINT)", ptyexpect(m, "int 1", got, sizeof got), "%s", got);
	check("VMIN 3: raw mode set", ptyexpect(m, "min3\r\n", got, sizeof got), "%s", got);
	write(m, "a", 1);
	usleep(300000);
	write(m, "bc", 2);
	check("VMIN 3: the read waits for three bytes", ptyexpect(m, "min3[abc]", got, sizeof got), "%s", got);
	check("VMIN 0, VTIME 3: nothing after about 0.3 s", ptyexpect(m, "time0 0 1", got, sizeof got), "%s", got);
	check("VMIN 5, VTIME 2: set", ptyexpect(m, "inter\r\n", got, sizeof got), "%s", got);
	write(m, "xy", 2);
	check("VMIN 5, VTIME 2: the two bytes after a pause of 0.2 s", ptyexpect(m, "inter[xy]", got, sizeof got), "%s", got);
	check("SIGWINCH handler set", ptyexpect(m, "winch on\r\n", got, sizeof got), "%s", got);
	w.ws_row = 40;
	w.ws_col = 120;
	ioctl(m, TIOCSWINSZ, &w);
	check("a new size: SIGWINCH to the program that catches it", ptyexpect(m, "winch 1 ws 40 120", got, sizeof got), "%s", got);
	check("vt(1)'s winchon written to the pty's consctl", ptyexpect(m, "vt on\r\n", got, sizeof got), "%s", got);
	w.ws_row = 33;
	w.ws_col = 99;
	ioctl(m, TIOCSWINSZ, &w);
	check("winchon: a new size posts interrupt, LINES and COLS in /env (vt(1), ssh)", ptyexpect(m, "vt 1 lines 33 cols 99", got, sizeof got), "%s", got);
	check("rc in the pty", ptyexpect(m, "native\r\n", got, sizeof got), "%s", got);
	/* rc took the process over by exec: a new size must not kill it */
	w.ws_row = 50;
	w.ws_col = 132;
	ioctl(m, TIOCSWINSZ, &w);
	usleep(300000);
	write(m, "zz\r", 3);
	check("rc reads a line of it", ptyexpect(m, "rc got zz\r\n", got, sizeof got), "%s", got);
	check("rc without arguments is interactive in the pty: its prompt", ptyexpect(m, "ptyrc% ", got, sizeof got), "%s", got);
	write(m, "exit ''\r", 8);
	nptybuf = 0;
	ptyalarm = 0;
	alarm(10);
	while(read(m, got, sizeof got) > 0)
		;
	alarm(0);
	check("the slave gone: the master reads end of file", !ptyalarm, NULL);
	ptyalarm = 0;
	alarm(10);
	st = -1;
	if(waitpid(pid, &st, 0) < 0)
		kill(pid, SIGKILL);	/* not to hang the tests */
	alarm(0);
	check("the programs exited", st != -1 && WIFEXITED(st) && WEXITSTATUS(st) == 0, "%x", st);
	close(m);

	/* hangup: the master closes under a reader */
	nptybuf = 0;
	m = posix_openpt(O_RDWR);
	name = ptsname(m);
	if((pid = fork()) == 0){
		char b[8];
		int s;

		close(m);
		setsid();
		signal(SIGHUP, SIG_IGN);
		s = open(name, O_RDWR);
		ioctl(s, TIOCSCTTY, 0);
		write(s, "r\n", 2);
		_exit(read(s, b, sizeof b) == 0 ? 7 : 8);
	}
	ptyexpect(m, "r\r\n", got, sizeof got);
	close(m);
	ptyalarm = 0;
	alarm(10);
	st = 0;
	if(waitpid(pid, &st, 0) < 0)
		kill(pid, SIGKILL);
	alarm(0);
	check("the master closed: the slave reads end of file", !ptyalarm && WIFEXITED(st) && WEXITSTATUS(st) == 7, "%x", st);
	signal(SIGALRM, old);
}

static volatile int nchld;

static void onchld(int s) { (void)s; nchld++; }

/*
 * a child forked while SIGCHLD was not handled, the handler set after: the
 * watcher's wait knows it (it said ECHILD at once, the status was lost)
 */
static void
testsigchldearly(void)
{
	struct sigaction sa;
	int pid, st, r;

	memset(&sa, 0, sizeof sa);
	sa.sa_handler = SIG_DFL;
	sigaction(SIGCHLD, &sa, NULL);
	if((pid = fork()) == 0){
		usleep(200000);
		_exit(9);
	}
	sa.sa_handler = onchld;
	sigaction(SIGCHLD, &sa, NULL);
	st = 0;
	r = waitpid(pid, &st, 0);
	check("waitpid of a child forked before the handler: its status 9", r == pid && WIFEXITED(st) && WEXITSTATUS(st) == 9, "%d %x %d", r, st, errno);
	errno = 0;
	r = waitpid(-1, &st, WNOHANG);
	check("then none left: -1, ECHILD", r == -1 && errno == ECHILD, "%d %d", r, errno);
	signal(SIGCHLD, SIG_DFL);	/* as testsigchld leaves it: the "child" notes interrupt the tests after (buf's select) */
}

/* SIGCHLD (gnu/sigchld.c): the handler on a child's exit, its status by waitpid */
#if defined(__x86_64__)
#define _PLAN9_SOURCE
#include <ureg.h>

static volatile int trapsig;
static void *volatile trapaddr;

/* past the trapping instruction: ud2 (2 bytes), movq (%rax), %rax (3 bytes, rax set to 42) */
static void
trapskip(int sig, siginfo_t *si, void *ctx)
{
	struct Ureg *u = ctx;

	trapsig = sig;
	trapaddr = si->si_addr;
	if(sig == SIGILL)
		u->pc += 2;
	else if(sig == SIGSEGV){
		u->ax = 42;
		u->pc += 3;
	}
}

/*
 * 9space: a trap's handler (SA_SIGINFO) gets the Ureg as its context and
 * may change it: execution goes on at the pc and with the registers it
 * set, as SpiderMonkey's wasm trap handler does on Unix.  ud2 is 9front's
 * "sys: trap: invalid opcode" (SIGILL), a fault "sys: trap: fault read
 * addr=..." (SIGSEGV, si_addr)
 */
static void
testtrapcontext(void)
{
	struct sigaction sa, oill, osegv;
	unsigned long long v;

	memset(&sa, 0, sizeof sa);
	sa.sa_sigaction = trapskip;
	sa.sa_flags = SA_SIGINFO|SA_NODEFER;
	sigemptyset(&sa.sa_mask);
	sigaction(SIGILL, &sa, &oill);
	sigaction(SIGSEGV, &sa, &osegv);
	trapsig = 0;
	__asm__ volatile("ud2");
	check("ud2 is SIGILL; the handler moved the pc past it", trapsig == SIGILL, "%d", trapsig);
	trapsig = 0;
	__asm__ volatile("movq (%%rax), %%rax" : "=a"(v) : "a"(0x10ULL) : "memory");
	check("a fault is SIGSEGV with si_addr; the handler set a register and the pc",
		trapsig == SIGSEGV && trapaddr == (void*)0x10 && v == 42, "%d %p %llu", trapsig, trapaddr, v);
	sigaction(SIGILL, &oill, NULL);
	sigaction(SIGSEGV, &osegv, NULL);
}

static void*
trapthread(void *a)
{
	(void)a;
	testtrapcontext();
	return NULL;
}

/* the same in a thread (another proc of the program, pthread.c): wasm traps come there */
static void
testtrapthread(void)
{
	pthread_t t;

	if(pthread_create(&t, NULL, trapthread, NULL) == 0)
		pthread_join(t, NULL);
	else
		check("pthread_create for the trap test", 0, "%s", strerror(errno));
}
#else
static void testtrapcontext(void) {}
static void testtrapthread(void) {}
#endif

/*
 * 9space: mkdir of one name from two threads at once: each gets 0 or EEXIST,
 * never EPERM (the create turned into an OTRUNC open of the other's
 * directory: SQLite's dotfile locks, plan9/mkdir.c)
 */
static volatile int mkdirbad, mkdirerr;

static void*
mkdirloop(void *a)
{
	char *name = a;
	int i;

	for(i = 0; i < 200; i++){
		if(mkdir(name, 0777) < 0 && errno != EEXIST){
			mkdirbad++;
			mkdirerr = errno;
		}
		rmdir(name);
	}
	return NULL;
}

static void
testmkdirrace(void)
{
	pthread_t t;
	char name[64];

	snprintf(name, sizeof name, "/tmp/apegnu.mkdir.%d", (int)getpid());
	mkdirbad = 0;
	pthread_create(&t, NULL, mkdirloop, name);
	mkdirloop(name);
	pthread_join(t, NULL);
	rmdir(name);
	check("mkdir of one name from two threads: 0 or EEXIST", mkdirbad == 0, "%d failures, errno %d", mkdirbad, mkdirerr);
}

static void
testsigchld(void)
{
	struct sigaction sa;
	int pid, pid2, st, r, i;

	memset(&sa, 0, sizeof sa);
	sa.sa_handler = onchld;
	sigemptyset(&sa.sa_mask);
	check("sigaction SIGCHLD", sigaction(SIGCHLD, &sa, NULL) == 0, NULL);
	if((pid = fork()) == 0)
		_exit(3);
	for(i = 0; i < 500 && nchld == 0; i++)
		usleep(10000);
	check("SIGCHLD when the child exited", nchld == 1, "%d", nchld);
	st = 0;
	r = waitpid(-1, &st, WNOHANG);
	check("waitpid WNOHANG: its pid and status 3", r == pid && WIFEXITED(st) && WEXITSTATUS(st) == 3, "%d %x", r, st);
	errno = 0;
	r = waitpid(-1, &st, WNOHANG);
	check("waitpid WNOHANG with no child left: -1, ECHILD (was 0)", r == -1 && errno == ECHILD, "%d %d", r, errno);
	errno = 0;
	r = waitpid(-1, &st, 0);
	check("waitpid with no child left: -1, ECHILD (hung)", r == -1 && errno == ECHILD, "%d %d", r, errno);
	errno = 0;
	r = waitpid(12345678, &st, 0);
	check("waitpid of a pid that is no child: -1, ECHILD", r == -1 && errno == ECHILD, "%d %d", r, errno);
	if((pid = fork()) == 0){
		usleep(300000);
		_exit(6);
	}
	check("waitpid WNOHANG while a child runs: 0", waitpid(-1, &st, WNOHANG) == 0, NULL);
	r = waitpid(pid, &st, 0);
	check("then its status 6", r == pid && WEXITSTATUS(st) == 6, "%d %x", r, st);
	for(i = 0; i < 100 && nchld < 2; i++)
		usleep(10000);
	if((pid = fork()) == 0){
		usleep(200000);
		_exit(4);
	}
	if((pid2 = fork()) == 0)
		_exit(5);
	st = 0;
	r = waitpid(pid, &st, 0);
	check("waitpid of the later child, the other exited first", r == pid && WEXITSTATUS(st) == 4, "%d %x", r, st);
	r = waitpid(pid2, &st, 0);
	check("then the other's", r == pid2 && WEXITSTATUS(st) == 5, "%d %x", r, st);
	for(i = 0; i < 100 && nchld < 4; i++)
		usleep(10000);
	check("SIGCHLD for each", nchld == 4, "%d", nchld);
	{
		sigset_t set, old;
		int fd[2], ep, n0;
		char c;
		struct epoll_event ev;

		sigemptyset(&set);
		check("sigaddset SIGTERM, SIGCHLD (APE refused them)", sigaddset(&set, SIGTERM) == 0 && sigaddset(&set, SIGCHLD) == 0 &&
			sigismember(&set, SIGCHLD) == 1, NULL);
		sigprocmask(SIG_BLOCK, &set, &old);
		n0 = nchld;
		pipe(fd);
		if((pid = fork()) == 0){
			usleep(100000);
			write(fd[1], "x", 1);	/* after the parent's child below exited */
			_exit(0);
		}
		if((pid2 = fork()) == 0)
			_exit(7);
		r = read(fd[0], &c, 1);
		check("a blocked SIGCHLD interrupts no read", r == 1 && nchld == n0, "%d %d", r, nchld - n0);
		usleep(100000);
		ep = epoll_create1(0);
		memset(&ev, 0, sizeof ev);
		ev.events = EPOLLIN;
		epoll_ctl(ep, EPOLL_CTL_ADD, fd[0], &ev);
		r = epoll_pwait(ep, &ev, 1, 2000, &old);
		check("epoll_pwait opening the mask: the pending SIGCHLD, EINTR", r < 0 && errno == EINTR && nchld > n0, "%d %d", r, nchld - n0);
		sigprocmask(SIG_SETMASK, &old, NULL);
		waitpid(pid, &st, 0);
		waitpid(pid2, &st, 0);
		close(ep);
		close(fd[0]);
		close(fd[1]);
	}
	{
		/* an eventfd written by plain write, as foot's shutdown does: readable on it */
		struct epoll_event ev;
		uint64_t v;
		int e, ep;

		e = eventfd(0, EFD_CLOEXEC|EFD_NONBLOCK);
		ep = epoll_create1(0);
		memset(&ev, 0, sizeof ev);
		ev.events = EPOLLIN;
		epoll_ctl(ep, EPOLL_CTL_ADD, e, &ev);
		v = 1;
		check("eventfd: write(2) on it", write(e, &v, sizeof v) == sizeof v, "%s", strerror(errno));
		check("eventfd: epoll sees it readable", epoll_wait(ep, &ev, 1, 2000) == 1, NULL);
		v = 0;
		check("eventfd: its value read back", read(e, &v, sizeof v) == sizeof v && v == 1, "%llu", (unsigned long long)v);
		close(ep);
		close(e);
	}
	signal(SIGCHLD, SIG_DFL);
	if((pid = fork()) == 0)
		_exit(6);
	r = waitpid(pid, &st, 0);
	check("SIG_DFL: the note ignored, waitpid as before", r == pid && WEXITSTATUS(st) == 6, "%d %x", r, st);
}

static int npipe;
static void onpipe(int s) { (void)s; npipe++; }

/* a write to a pipe whose reader is gone: SIGPIPE, but not with MSG_NOSIGNAL (libwayland's sends) */
static void
testnosignal(void)
{
	struct msghdr m;
	struct iovec iov;
	int p[2], n, e;

	if(pipe(p) < 0){
		check("pipe", 0, "%s", strerror(errno));
		return;
	}
	close(p[0]);
	signal(SIGPIPE, SIG_DFL);
	n = send(p[1], "x", 1, MSG_NOSIGNAL);
	e = errno;
	check("send with MSG_NOSIGNAL to a gone reader: EPIPE, alive", n == -1 && e == EPIPE, "%d %s", n, strerror(e));
	memset(&m, 0, sizeof m);
	iov.iov_base = "y";
	iov.iov_len = 1;
	m.msg_iov = &iov;
	m.msg_iovlen = 1;
	n = sendmsg(p[1], &m, MSG_NOSIGNAL);
	e = errno;
	check("sendmsg with MSG_NOSIGNAL: EPIPE, alive", n == -1 && e == EPIPE, "%d %s", n, strerror(e));
	signal(SIGPIPE, onpipe);
	n = send(p[1], "z", 1, 0);
	check("send without it: SIGPIPE", n == -1 && npipe == 1, "%d, %d signals", n, npipe);
	signal(SIGPIPE, SIG_DFL);
	close(p[1]);
}

/*
 * 9front-ng: past 96 fds and 90 streams. OPEN_MAX is the kernel's (5000):
 * a fd numbered past 96 reads, writes and survives exec (_fdinit reads
 * all of /proc/n/fd); streams past FOPEN_MAX come from the heap, fflush(NULL)
 * reaches them; threads opening at once each get a stream of their own
 */
enum {
	Nmany = 200,
	Nthr = 8,
	Nround = 100,
};

static void *
fopener(void *v)
{
	char name[64], line[64];
	FILE *f;
	int i, id, bad;

	id = (int)(intptr_t)v;
	bad = 0;
	snprintf(name, sizeof name, "/tmp/apegnu.thr.%d.%d", getpid(), id);
	for(i = 0; i < Nround; i++){
		if((f = fopen(name, "w")) == NULL){
			bad++;
			continue;
		}
		fprintf(f, "thread %d round %d\n", id, i);
		fclose(f);
		if((f = fopen(name, "r")) == NULL){
			bad++;
			continue;
		}
		snprintf(line, sizeof line, "thread %d round %d\n", id, i);
		{
			char got[64];

			if(fgets(got, sizeof got, f) == NULL || strcmp(got, line) != 0)
				bad++;
		}
		fclose(f);
	}
	unlink(name);
	return (void *)(intptr_t)bad;
}

static void
testmanyfds(char *argv0)
{
	int fd[Nmany], i, n, hi, st, bad;
	FILE *f[Nmany], *w, *ms;
	char name[64], buf[64], arg[16], *mbuf;
	size_t msize;
	pthread_t t[Nthr];
	void *r;
	pid_t pid;

	check("OPEN_MAX is the kernel's", sysconf(_SC_OPEN_MAX) == 5000, "%ld", sysconf(_SC_OPEN_MAX));
	n = 0;
	for(i = 0; i < Nmany; i++)
		if((fd[i] = open("/dev/null", O_RDONLY)) >= 0)
			n++;
	hi = fd[Nmany-1];
	check("200 fds open", n == Nmany && hi >= Nmany, "%d, the last %d: %s", n, hi, strerror(errno));
	snprintf(name, sizeof name, "/tmp/apegnu.hi.%d", getpid());
	i = open(name, O_RDWR|O_CREAT|O_TRUNC, 0666);
	check("a fd past 96: write, seek, read", i > 96 && write(i, "high", 4) == 4 && lseek(i, 0, SEEK_SET) == 0
		&& read(i, buf, 4) == 4 && memcmp(buf, "high", 4) == 0 && (fcntl(i, F_GETFL) & O_ACCMODE) == O_RDWR,
		"fd %d: %s", i, strerror(errno));
	check("dup2 to a fd past 96", dup2(i, 4000) == 4000 && lseek(4000, 0, SEEK_SET) == 0 && read(4000, buf, 4) == 4, "%s", strerror(errno));
	close(4000);
	close(i);
	unlink(name);

	/* exec: the child has the fd too (more of /proc/n/fd than 8 KB) */
	snprintf(arg, sizeof arg, "%d", hi);
	pid = fork();
	if(pid == 0){
		execl(argv0, argv0, "-fd", arg, NULL);
		_exit(2);
	}
	st = -1;
	waitpid(pid, &st, 0);
	check("a fd past 96 after exec", pid > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0, "%s %s: status %#x", argv0, arg, st);
	for(i = 0; i < Nmany; i++)
		if(fd[i] >= 0)
			close(fd[i]);

	/* streams past FOPEN_MAX */
	n = 0;
	for(i = 0; i < Nmany; i++)
		if((f[i] = fopen("/dev/null", "r")) != NULL)
			n++;
	check("200 streams open (FOPEN_MAX is 90)", n == Nmany, "%d: %s", n, strerror(errno));
	snprintf(name, sizeof name, "/tmp/apegnu.st.%d", getpid());
	w = fopen(name, "w");
	if(w != NULL)
		fputs("flushed\n", w);
	check("fflush(NULL) reaches a stream from the heap", w != NULL && fflush(NULL) == 0
		&& (i = open(name, O_RDONLY)) >= 0 && read(i, buf, 8) == 8 && memcmp(buf, "flushed\n", 8) == 0, NULL);
	if(i >= 0)
		close(i);
	if(w != NULL)
		fclose(w);
	unlink(name);
	ms = open_memstream(&mbuf, &msize);
	if(ms != NULL){
		fprintf(ms, "mem %d", 42);
		fclose(ms);
	}
	check("open_memstream past FOPEN_MAX", ms != NULL && msize == 6 && strcmp(mbuf, "mem 42") == 0, NULL);
	if(ms != NULL)
		free(mbuf);
	check("fwide on a stream from the heap", fwide(f[Nmany-1], 1) > 0, NULL);
	for(i = 0; i < Nmany; i++)
		if(f[i] != NULL)
			fclose(f[i]);

	/* threads opening at once: a stream each */
	for(i = 0; i < Nthr; i++)
		pthread_create(&t[i], NULL, fopener, (void *)(intptr_t)i);
	bad = 0;
	for(i = 0; i < Nthr; i++){
		pthread_join(t[i], &r);
		bad += (int)(intptr_t)r;
	}
	check("8 threads fopen and fclose at once, each its own stream", bad == 0, "%d wrong", bad);
}

/*
 * 9space: file locks (dup(3), plan9/filelock.c, gnu/flock.c). Another
 * process's view: a child that opens the file anew (or uses fd, if it is
 * not -1) and exits with the operation's errno, 0 if it was granted.
 */
static char *lockname;

static int
setlk(int fd, int cmd, int type, off_t start, off_t len)
{
	struct flock lk;

	memset(&lk, 0, sizeof lk);
	lk.l_type = type;
	lk.l_whence = SEEK_SET;
	lk.l_start = start;
	lk.l_len = len;
	return fcntl(fd, cmd, &lk);
}

static int
childerr(int pid)
{
	int st;

	if(waitpid(pid, &st, 0) != pid || !WIFEXITED(st))
		return -1;
	return WEXITSTATUS(st);
}

static int
otherlk(int type, off_t start, off_t len)
{
	int pid, fd;

	if((pid = fork()) == 0){
		fd = open(lockname, O_RDWR);
		_exit(fd < 0 ? 255 : setlk(fd, F_SETLK, type, start, len) < 0 ? errno : 0);
	}
	return childerr(pid);
}

static int
otherflock(int fd, int op)
{
	int pid;

	if((pid = fork()) == 0){
		if(fd < 0)
			fd = open(lockname, O_RDWR);
		_exit(fd < 0 ? 255 : flock(fd, op) < 0 ? errno : 0);
	}
	return childerr(pid);
}

static void
onalrm(int sig)
{
	(void)sig;
}

/* n processes add to the number in the file, each under the lock; what it is at the end */
static int
lockcount(int bsd, int n, int rounds)
{
	char buf[16];
	int i, r, fd, v;

	fd = open(lockname, O_RDWR|O_TRUNC);
	pwrite(fd, "0", 1, 0);
	close(fd);
	for(i = 0; i < n; i++)
		if(fork() == 0){
			fd = open(lockname, O_RDWR);
			for(r = 0; r < rounds; r++){
				if((bsd ? flock(fd, LOCK_EX) : setlk(fd, F_SETLKW, F_WRLCK, 0, 0)) < 0)
					_exit(1);
				memset(buf, 0, sizeof buf);
				pread(fd, buf, sizeof buf-1, 0);
				v = atoi(buf)+1;
				snprintf(buf, sizeof buf, "%d", v);
				pwrite(fd, buf, strlen(buf), 0);
				if((bsd ? flock(fd, LOCK_UN) : setlk(fd, F_SETLK, F_UNLCK, 0, 0)) < 0)
					_exit(1);
			}
			_exit(0);
		}
	for(i = 0; i < n; i++)
		wait(NULL);
	fd = open(lockname, O_RDONLY);
	memset(buf, 0, sizeof buf);
	pread(fd, buf, sizeof buf-1, 0);
	close(fd);
	return atoi(buf);
}

static void
testfilelocks(void)
{
	struct flock lk;
	struct timeval t0, t1;
	struct sigaction sa;
	char dir[64], name[96], cmd[512], c;
	int fd, fd2, r, r2, r3, pid, p[2], p2[2];
	long ms;

	snprintf(dir, sizeof dir, "/tmp/apelock.%d", getpid());
	mkdir(dir, 0700);
	snprintf(name, sizeof name, "%s/f", dir);
	lockname = name;
	fd = open(name, O_RDWR|O_CREAT, 0600);
	write(fd, "0123456789", 10);

	r = setlk(fd, F_SETLK, F_WRLCK, 2, 3);
	check("fcntl lock: granted", r == 0, "%s", strerror(errno));
	r = otherlk(F_WRLCK, 4, 1);
	r2 = otherlk(F_RDLCK, 0, 0);
	check("fcntl lock: keeps another process out", r == EAGAIN && r2 == EAGAIN, "%d %d", r, r2);
	r = otherlk(F_WRLCK, 0, 2);
	r2 = otherlk(F_WRLCK, 5, 0);
	check("fcntl lock: other bytes are free", r == 0 && r2 == 0, "%d %d", r, r2);
	if((pid = fork()) == 0){
		memset(&lk, 0, sizeof lk);
		lk.l_type = F_RDLCK;
		r = fcntl(fd, F_GETLK, &lk);
		_exit(r == 0 && lk.l_type == F_WRLCK && lk.l_whence == SEEK_SET && lk.l_start == 2 && lk.l_len == 3 && lk.l_pid == getppid() ? 0 : 1);
	}
	check("fcntl lock: F_GETLK says who", childerr(pid) == 0, "");
	memset(&lk, 0, sizeof lk);
	lk.l_type = F_WRLCK;
	r = fcntl(fd, F_GETLK, &lk);
	check("fcntl lock: F_GETLK, one's own is no conflict", r == 0 && lk.l_type == F_UNLCK, "%d type %d", r, lk.l_type);

	setlk(fd, F_SETLK, F_WRLCK, 0, 0);
	setlk(fd, F_SETLK, F_UNLCK, 4, 2);
	r = otherlk(F_WRLCK, 4, 2);
	r2 = otherlk(F_WRLCK, 3, 1);
	r3 = otherlk(F_WRLCK, 6, 1);
	check("fcntl lock: unlocked in the middle", r == 0 && r2 == EAGAIN && r3 == EAGAIN, "%d %d %d", r, r2, r3);
	setlk(fd, F_SETLK, F_RDLCK, 0, 0);
	r = otherlk(F_RDLCK, 0, 0);
	r2 = otherlk(F_WRLCK, 0, 0);
	check("fcntl lock: read locks share", r == 0 && r2 == EAGAIN, "%d %d", r, r2);
	fd2 = open(name, O_RDONLY);
	errno = 0;
	r = setlk(fd2, F_SETLK, F_WRLCK, 0, 0);
	check("fcntl lock: a write lock needs a file open for writing", r < 0 && errno == EBADF, "%d errno %d", r, errno);
	setlk(fd, F_SETLK, F_WRLCK, 0, 0);
	r = otherlk(F_WRLCK, 0, 0);
	close(fd2);
	r2 = otherlk(F_WRLCK, 0, 0);
	check("fcntl lock: gone with a close of the file", r == EAGAIN && r2 == 0, "%d %d", r, r2);
	memset(&lk, 0, sizeof lk);
	lk.l_type = 99;
	errno = 0;
	check("fcntl: no such lock", fcntl(fd, F_SETLK, &lk) < 0 && errno == EINVAL, "errno %d", errno);

	/* a child holds it, we wait: it unlocks, it is killed, it is another program */
	pipe(p);
	if((pid = fork()) == 0){
		setlk(fd, F_SETLKW, F_WRLCK, 0, 0);
		write(p[1], "x", 1);
		usleep(400*1000);
		setlk(fd, F_SETLK, F_UNLCK, 0, 0);
		sleep(2);
		_exit(0);
	}
	read(p[0], &c, 1);
	gettimeofday(&t0, NULL);
	r = setlk(fd, F_SETLKW, F_WRLCK, 0, 0);
	gettimeofday(&t1, NULL);
	ms = (t1.tv_sec-t0.tv_sec)*1000 + (t1.tv_usec-t0.tv_usec)/1000;
	check("fcntl lock: F_SETLKW waits", r == 0 && ms >= 200 && ms < 1800, "%d %ld ms", r, ms);
	setlk(fd, F_SETLK, F_UNLCK, 0, 0);
	kill(pid, SIGKILL);
	waitpid(pid, NULL, 0);
	if((pid = fork()) == 0){
		setlk(fd, F_SETLKW, F_WRLCK, 0, 0);
		flock(open(name, O_RDWR), LOCK_EX);
		write(p[1], "x", 1);
		sleep(30);
		_exit(0);
	}
	read(p[0], &c, 1);
	r = setlk(fd, F_SETLK, F_WRLCK, 0, 0) < 0 && flock(fd, LOCK_EX|LOCK_NB) < 0;
	kill(pid, SIGKILL);
	waitpid(pid, NULL, 0);
	r2 = setlk(fd, F_SETLKW, F_WRLCK, 0, 0);
	r3 = flock(fd, LOCK_EX);
	check("file locks: gone with a killed process", r && r2 == 0 && r3 == 0, "%d %d %d", r, r2, r3);
	flock(fd, LOCK_UN);
	setlk(fd, F_SETLK, F_UNLCK, 0, 0);
	if((pid = fork()) == 0){
		setlk(fd, F_SETLKW, F_WRLCK, 0, 0);
		write(p[1], "x", 1);
		execl("/bin/sleep", "sleep", "2", NULL);
		_exit(1);
	}
	read(p[0], &c, 1);
	usleep(700*1000);
	r = setlk(fd, F_SETLK, F_WRLCK, 0, 0);
	r2 = errno;
	waitpid(pid, NULL, 0);
	r3 = setlk(fd, F_SETLK, F_WRLCK, 0, 0);
	check("fcntl lock: kept over exec", r < 0 && r2 == EAGAIN && r3 == 0, "%d %d %d", r, r2, r3);
	setlk(fd, F_SETLK, F_UNLCK, 0, 0);

	/* the child waits for ours, then we would wait for it */
	pipe(p2);
	setlk(fd, F_SETLK, F_WRLCK, 0, 1);
	if((pid = fork()) == 0){
		setlk(fd, F_SETLKW, F_WRLCK, 1, 1);
		write(p[1], "x", 1);
		_exit(setlk(fd, F_SETLKW, F_WRLCK, 0, 1) < 0 ? errno : 0);
	}
	read(p[0], &c, 1);
	usleep(300*1000);
	r = setlk(fd, F_SETLKW, F_WRLCK, 1, 1);
	r2 = errno;
	setlk(fd, F_SETLK, F_UNLCK, 0, 0);
	r3 = childerr(pid);
	check("fcntl lock: EDEADLK", r < 0 && r2 == EDEADLK && r3 == 0, "%d %d %d", r, r2, r3);

	if((pid = fork()) == 0){
		setlk(fd, F_SETLKW, F_WRLCK, 0, 0);
		write(p[1], "x", 1);
		sleep(30);
		_exit(0);
	}
	read(p[0], &c, 1);
	memset(&sa, 0, sizeof sa);
	sa.sa_handler = onalrm;
	sigaction(SIGALRM, &sa, NULL);
	alarm(1);
	r = setlk(fd, F_SETLKW, F_WRLCK, 0, 0);
	r2 = errno;
	alarm(0);
	signal(SIGALRM, SIG_DFL);
	check("fcntl lock: a signal ends the wait", r < 0 && r2 == EINTR, "%d %d", r, r2);
	kill(pid, SIGKILL);
	waitpid(pid, NULL, 0);

	lseek(fd, 4, SEEK_SET);
	r = lockf(fd, F_TLOCK, 2);
	r2 = otherlk(F_WRLCK, 0, 4);
	r3 = otherlk(F_WRLCK, 5, 1);
	check("lockf", r == 0 && r2 == 0 && r3 == EAGAIN && lockf(fd, F_TEST, 2) == 0 && lockf(fd, F_ULOCK, 2) == 0 &&
		otherlk(F_WRLCK, 0, 0) == 0, "%d %d %d", r, r2, r3);

	/* flock: the open file holds it */
	fd2 = open(name, O_RDWR);
	r = flock(fd, LOCK_EX);
	r2 = flock(fd2, LOCK_SH|LOCK_NB);
	r3 = errno;
	check("flock: keeps another open out", r == 0 && r2 < 0 && r3 == EWOULDBLOCK, "%d %d %d", r, r2, r3);
	r = otherflock(fd, LOCK_EX|LOCK_NB);
	r2 = otherflock(-1, LOCK_EX|LOCK_NB);
	check("flock: a forked child's descriptor is the same holder", r == 0 && r2 == EWOULDBLOCK, "%d %d", r, r2);
	r = flock(fd, LOCK_SH);
	r2 = flock(fd2, LOCK_SH|LOCK_NB);
	r3 = flock(fd2, LOCK_EX|LOCK_NB);
	check("flock: shared", r == 0 && r2 == 0 && r3 < 0 && otherflock(-1, LOCK_SH|LOCK_NB) == 0 &&
		otherflock(-1, LOCK_EX|LOCK_NB) == EWOULDBLOCK, "%d %d %d", r, r2, r3);
	close(fd2);
	flock(fd, LOCK_EX);
	fd2 = dup(fd);
	close(fd);
	r = otherflock(-1, LOCK_EX|LOCK_NB);
	close(fd2);
	r2 = otherflock(-1, LOCK_EX|LOCK_NB);
	check("flock: free at the last close", r == EWOULDBLOCK && r2 == 0, "%d %d", r, r2);
	errno = 0;
	check("flock: no such lock", flock(p[0], 99) < 0 && errno == EINVAL && flock(4000, LOCK_EX) < 0 && errno == EBADF, "errno %d", errno);

	r = lockcount(0, 4, 100);
	check("fcntl lock: four processes count", r == 400, "%d", r);
	r = lockcount(1, 4, 100);
	check("flock: four processes count", r == 400, "%d", r);

	/* one file, its server mounted twice */
	snprintf(cmd, sizeof cmd, "/bin/rc -c 'mkdir -p %s/a %s/b; ramfs -S apelock.%d; mount -c /srv/apelock.%d %s/a; "
		"mount -c /srv/apelock.%d %s/b; rm -f /srv/apelock.%d; echo x >%s/a/f; echo x >%s/a/g'",
		dir, dir, getpid(), getpid(), dir, getpid(), dir, getpid(), dir, dir);
	system(cmd);
	snprintf(name, sizeof name, "%s/a/f", dir);
	fd = open(name, O_RDWR);
	snprintf(name, sizeof name, "%s/b/f", dir);
	fd2 = open(name, O_RDWR);
	r = flock(fd, LOCK_EX);
	r2 = flock(fd2, LOCK_EX|LOCK_NB);
	r3 = errno;
	check("flock: one file by two mounts", fd >= 0 && fd2 >= 0 && r == 0 && r2 < 0 && r3 == EWOULDBLOCK, "%d %d, %d %d %d", fd, fd2, r, r2, r3);
	close(fd2);
	snprintf(name, sizeof name, "%s/b/g", dir);
	fd2 = open(name, O_RDWR);
	r = flock(fd2, LOCK_EX|LOCK_NB);
	check("flock: another file is free", r == 0, "%s", strerror(errno));
	close(fd2);
	close(fd);
	close(p[0]);
	close(p[1]);
	close(p2[0]);
	close(p2[1]);
	snprintf(cmd, sizeof cmd, "/bin/rc -c 'unmount %s/a; unmount %s/b; rm -rf %s'", dir, dir, dir);
	system(cmd);
}

/* openat, fstatat, unlinkat, fchdir, dirfd relative to a directory's descriptor (gnu/at.c) */
static void
testat(void)
{
	char dir[64];
	struct stat st;
	DIR *d;
	int fd, df;

	snprintf(dir, sizeof dir, "/tmp/apeat.%d", (int)getpid());
	if(mkdir(dir, 0755) < 0){
		check("at: mkdir", 0, "%s: %s", dir, strerror(errno));
		return;
	}
	d = opendir(dir);
	df = d != NULL ? dirfd(d) : -1;
	check("at: dirfd", df >= 0, "opendir/dirfd %s: %s", dir, strerror(errno));
	if(df < 0)
		return;
	fd = openat(df, "f", O_WRONLY|O_CREAT|O_TRUNC, 0644);
	check("at: openat relative", fd >= 0 && write(fd, "hello", 5) == 5, "%s", strerror(errno));
	if(fd >= 0)
		close(fd);
	check("at: fstatat relative", fstatat(df, "f", &st, AT_SYMLINK_NOFOLLOW) == 0 && st.st_size == 5,
		"%s, size %lld", strerror(errno), (long long)st.st_size);
	check("at: fstatat AT_FDCWD", fstatat(AT_FDCWD, dir, &st, 0) == 0 && S_ISDIR(st.st_mode), "%s", strerror(errno));
	fd = open(dir, O_RDONLY);
	errno = 0;
	check("at: not a directory's fd", fd >= 0 && fstatat(open("/dev/null", O_RDONLY), "f", &st, 0) < 0 && errno == ENOTDIR,
		"errno %d", errno);
	if(fd >= 0)
		close(fd);
	{
		char was[256], now[256];

		check("at: fchdir", getcwd(was, sizeof was) != NULL && fchdir(df) == 0 &&
			getcwd(now, sizeof now) != NULL && strcmp(now, dir) == 0 && stat("f", &st) == 0 && chdir(was) == 0,
			"%s", strerror(errno));
		fd = open("/dev/null", O_RDONLY);
		errno = 0;
		check("at: fchdir, not a directory", fchdir(fd) < 0 && errno == ENOTDIR, "errno %d", errno);
		if(fd >= 0)
			close(fd);
	}
	check("at: fchmodat relative", fchmodat(df, "f", 0600, 0) == 0 && stat(dir, &st) == 0 &&
		fstatat(df, "f", &st, 0) == 0 && (st.st_mode & 0777) == 0600, "%s, mode %o", strerror(errno), (unsigned)st.st_mode & 0777);
	/* as chown on the same file: APE's needs the ids in /adm/users (EINVAL
	 * where the file server's users are others, a guest's ufs) */
	{
		char abs[96];
		int a, ea, b, eb;

		snprintf(abs, sizeof abs, "%s/f", dir);
		errno = 0;
		a = chown(abs, getuid(), getgid());
		ea = errno;
		errno = 0;
		b = fchownat(df, "f", getuid(), getgid(), AT_SYMLINK_NOFOLLOW);
		eb = errno;
		check("at: fchownat relative, as chown", a == b && (a == 0 || ea == eb),
			"chown %d (%s), fchownat %d (%s)", a, strerror(ea), b, strerror(eb));
	}
	check("at: unlinkat", unlinkat(df, "f", 0) == 0 && fstatat(df, "f", &st, 0) < 0 && errno == ENOENT,
		"%s", strerror(errno));
	closedir(d);
	check("at: unlinkat AT_REMOVEDIR", unlinkat(AT_FDCWD, dir, AT_REMOVEDIR) == 0 && stat(dir, &st) < 0,
		"%s", strerror(errno));
}

/* 9space: getgrnam_r and getgrgid_r: getgrnam's group, all of it in the caller's buffer */
static int
samegroup(struct group *g, struct group *h, char *buf, size_t n)
{
	int i;

#define IN(p) ((char *)(p) >= buf && (char *)(p) < buf + n)
	if(strcmp(g->gr_name, h->gr_name) != 0 || g->gr_gid != h->gr_gid ||
	    !IN(g->gr_name) || !IN(g->gr_passwd) || !IN(g->gr_mem))
		return 0;
	for(i = 0; h->gr_mem[i] != NULL; i++)
		if(g->gr_mem[i] == NULL || !IN(g->gr_mem[i]) || strcmp(g->gr_mem[i], h->gr_mem[i]) != 0)
			return 0;
#undef IN
	return g->gr_mem[i] == NULL;
}

static void
testgetgr(void)
{
	struct group g, *h, *res;
	char buf[4096];
	char *name;
	int e, fd;

	name = getlogin();

	h = getgrnam(name);
	check("getgrnam(getlogin())", h != NULL, "no group");
	if(h != NULL){
		e = getgrnam_r(name, &g, buf+1, sizeof buf-1, &res);
		check("getgrnam_r", e == 0 && res == &g && samegroup(&g, h, buf+1, sizeof buf-1), "error %d", e);
		e = getgrgid_r(h->gr_gid, &g, buf, sizeof buf, &res);
		check("getgrgid_r", e == 0 && res == &g && samegroup(&g, getgrnam(name), buf, sizeof buf), "error %d", e);
		e = getgrnam_r(name, &g, buf, 9, &res);
		check("getgrnam_r: a buffer too small", e == ERANGE && res == NULL, "error %d", e);
	}
	res = &g;
	e = getgrnam_r("no such group", &g, buf, sizeof buf, &res);
	check("getgrnam_r: no such group", e == 0 && res == NULL, "error %d", e);
	fd = open("/dev/null", O_RDONLY|O_NOFOLLOW);
	check("open with O_NOFOLLOW", fd >= 0, "errno %d", errno);
	if(fd >= 0)
		close(fd);
}

static void *
forker(void *a)
{
	pid_t pid;

	if((pid = fork()) == 0){
		usleep(200000);
		_exit(7);
	}
	*(pid_t*)a = pid;
	return NULL;
}

static void *
waiter(void *a)
{
	int e = 0;

	if(waitpid(*(pid_t*)a, &e, 0) != *(pid_t*)a)
		return (void*)-1L;
	return (void*)(long)WEXITSTATUS(e);
}

/* 9space: blocked signals are kept: sigpending, sigsuspend, sigwait, a mask per thread */
static volatile int sigcount;
static volatile int sigwho;

static void
countsig(int sig)
{
	(void)sig;
	sigcount++;
	sigwho = getpid();
}

static void*
maskthread(void *v)
{
	sigset_t s;
	int *r = v;

	/* its maker's mask, USR1 blocked; now not */
	pthread_sigmask(SIG_BLOCK, NULL, &s);
	r[0] = sigismember(&s, SIGUSR1);
	sigemptyset(&s);
	sigaddset(&s, SIGUSR1);
	pthread_sigmask(SIG_UNBLOCK, &s, NULL);
	r[1] = getpid();
	r[2] = 1;
	while(r[2] == 1)
		usleep(1000);
	return NULL;
}

static void*
waitthread(void *v)
{
	sigset_t s;
	int sig = 0;

	(void)v;
	sigemptyset(&s);
	sigaddset(&s, SIGUSR2);
	sigwait(&s, &sig);
	return (void*)(intptr_t)sig;
}

static void
testmasks(void)
{
	sigset_t s, old, p;
	struct timespec ts;
	siginfo_t si;
	sigjmp_buf jb;
	pthread_t t;
	void *ret;
	static int r[3];
	int i, n, st;

	signal(SIGUSR1, countsig);
	signal(SIGUSR2, countsig);
	sigemptyset(&s);
	sigaddset(&s, SIGUSR1);
	sigprocmask(SIG_BLOCK, &s, &old);
	raise(SIGUSR1);
	sigpending(&p);
	n = sigcount;
	i = sigismember(&p, SIGUSR1);
	sigprocmask(SIG_SETMASK, &old, NULL);
	check("a blocked signal waits for the unblocking", n == 0 && i == 1 && sigcount == 1, "%d handled, pending %d, then %d", n, i, sigcount);
	sigpending(&p);
	check("and is pending no longer", !sigismember(&p, SIGUSR1), NULL);

	sigprocmask(SIG_BLOCK, &s, NULL);
	raise(SIGUSR1);
	i = sigsuspend(&old);
	st = errno;
	raise(SIGUSR1);
	check("sigsuspend", i == -1 && st == EINTR && sigcount == 2, "%d, errno %d, %d handled", i, st, sigcount);
	i = 0;
	check("sigwait takes a pending one", sigwait(&s, &i) == 0 && i == SIGUSR1 && sigcount == 2, "signal %d, %d handled", i, sigcount);
	ts.tv_sec = 0;
	ts.tv_nsec = 50*1000*1000;
	i = sigtimedwait(&s, &si, &ts);
	check("sigtimedwait: the time", i == -1 && errno == EAGAIN, "%d, errno %d", i, errno);
	fflush(stdout);
	if((i = fork()) == 0){
		usleep(100*1000);
		kill(getppid(), SIGUSR1);
		_exit(0);
	}
	n = sigwaitinfo(&s, &si);
	waitpid(i, &st, 0);
	check("sigwaitinfo waits", n == SIGUSR1 && si.si_signo == SIGUSR1 && sigcount == 2, "%d", n);

	if(sigsetjmp(jb, 1) == 0){
		sigprocmask(SIG_UNBLOCK, &s, NULL);
		siglongjmp(jb, 1);
	}
	sigprocmask(SIG_BLOCK, NULL, &p);
	check("siglongjmp restores the mask", p == s, "%lx, not %lx", (long)p, (long)s);

	r[2] = 0;
	pthread_create(&t, NULL, maskthread, r);
	while(r[2] == 0)
		usleep(1000);
	kill(getpid(), SIGUSR1);
	for(i = 0; i < 1000 && sigcount == 2; i++)
		usleep(1000);
	check("a thread that does not block it takes the program's signal", r[0] == 1 && sigcount == 3 && sigwho == r[1], "inherited %d, %d handled, by %d, not %d", r[0], sigcount, sigwho, r[1]);
	pthread_kill(t, SIGUSR2);
	for(i = 0; i < 1000 && sigcount == 3; i++)
		usleep(1000);
	check("pthread_kill", sigcount == 4 && sigwho == r[1], "%d handled, by %d", sigcount, sigwho);
	r[2] = 2;
	pthread_join(t, NULL);

	sigaddset(&s, SIGUSR2);
	sigprocmask(SIG_BLOCK, &s, NULL);
	pthread_create(&t, NULL, waitthread, NULL);
	usleep(50*1000);
	kill(getpid(), SIGUSR2);
	pthread_join(t, &ret);
	check("sigwait in a thread", (int)(intptr_t)ret == SIGUSR2 && sigcount == 4, "signal %d, %d handled", (int)(intptr_t)ret, sigcount);
	sigprocmask(SIG_SETMASK, &old, NULL);
	signal(SIGUSR1, SIG_DFL);
	signal(SIGUSR2, SIG_DFL);
	check("strsignal", strcmp(strsignal(SIGINT), "Interrupt") == 0, "%s", strsignal(SIGINT));
}

static int
fmtis(const char *f, struct tm *tm, const char *want)
{
	char buf[200];

	buf[0] = 0;
	strftime(buf, sizeof buf, f, tm);
	check("strftime", strcmp(buf, want) == 0, "%s gives '%s', not '%s'", f, buf, want);
	return 0;
}

static void
testtime(void)
{
	struct tm tm, tb;
	time_t t, u;
	char *e, buf[100];

	setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
	tzset();
	check("TZ: timezone, tzname", timezone == -3600 && daylight == 1 && strcmp(tzname[0], "CET") == 0 && strcmp(tzname[1], "CEST") == 0, "%ld %d %s %s", timezone, daylight, tzname[0], tzname[1]);
	t = 1782000000;		/* 2026-06-21 00:00:00 UTC */
	localtime_r(&t, &tm);
	fmtis("%F %T %z %Z|%G-W%V-%u|%C|%D|%e", &tm, "2026-06-21 02:00:00 +0200 CEST|2026-W25-7|20|06/21/26|21");
	u = mktime(&tm);
	check("mktime, summer", u == t && tm.tm_isdst == 1, "%ld, not %ld", (long)u, (long)t);
	t = 1798761599;		/* 2026-12-31 23:59:59 UTC */
	localtime_r(&t, &tm);
	fmtis("%Y-%m-%d %H:%M:%S %Z %j", &tm, "2027-01-01 00:59:59 CET 001");
	memset(&tm, 0, sizeof tm);
	tm.tm_year = 126;
	tm.tm_mon = 2;
	tm.tm_mday = 29;
	tm.tm_hour = 3;
	tm.tm_isdst = -1;
	u = mktime(&tm);
	check("mktime at the change", u == 1774746000, "%ld", (long)u);
	setenv("TZ", "US/Eastern", 1);
	tzset();
	t = 1782000000;
	localtime_r(&t, &tm);
	fmtis("%F %T %z %Z", &tm, "2026-06-20 20:00:00 -0400 EDT");
	setenv("TZ", "UTC", 1);
	tzset();
	t = -1;
	localtime_r(&t, &tm);
	u = mktime(&tm);
	fmtis("%F %T", &tm, "1969-12-31 23:59:59");
	check("mktime of -1", u == -1 && tm.tm_wday == 3, "%ld, day %d", (long)u, tm.tm_wday);
	check("asctime", strcmp(asctime_r(&tm, buf), "Wed Dec 31 23:59:59 1969\n") == 0, "%s", buf);
	memset(&tb, 0, sizeof tb);
	e = strptime("Thu, 25 Dec 2026 18:30:05", "%a, %d %b %Y %H:%M:%S", &tb);
	check("strptime", e != NULL && *e == 0 && tb.tm_year == 126 && tb.tm_mon == 11 && tb.tm_mday == 25 && tb.tm_hour == 18 && tb.tm_sec == 5, "%s", e == NULL ? "nil" : e);
	unsetenv("TZ");
	tzset();
	{
		volatile double mz = -0.0, m1 = -1.0;

		check("atan2 of zeros", atan2(0.0, mz) == M_PI && atan2(mz, m1) == -M_PI && signbit(atan2(mz, 0.0)), "%g %g", atan2(0.0, mz), atan2(mz, m1));
	}
}

/* 9space: writes with O_NONBLOCK, poll of a full pipe or connection, a stack's guard page */
static void
nonblockwrite(char *what, int w, int r)
{
	static char big[256*1024];
	struct pollfd pf;
	char name[100];
	long total, got;
	int i, n, e, full, room;

	fcntl(w, F_SETFL, fcntl(w, F_GETFL) | O_NONBLOCK);
	total = 0;
	e = 0;
	for(i = 0; i < 2000; i++){
		n = write(w, big, sizeof big);
		if(n <= 0){
			e = n < 0 ? errno : -1;
			break;
		}
		total += n;
	}
	snprintf(name, sizeof name, "%s: a full one gives EAGAIN", what);
	check(name, e == EAGAIN && total > 0, "errno %d after %ld bytes", e, total);
	pf.fd = w;
	pf.events = POLLOUT;
	pf.revents = 0;
	full = poll(&pf, 1, 50);
	for(got = 0; got < total; got += n)
		if((n = read(r, big, sizeof big)) <= 0)
			break;
	pf.revents = 0;
	room = poll(&pf, 1, 5000);
	snprintf(name, sizeof name, "%s: poll says when there is room", what);
	check(name, full == 0 && room == 1 && (pf.revents & POLLOUT) && got == total, "full %d, room %d, %ld of %ld read", full, room, got, total);
}

static void*
overrun(void *v)
{
	pthread_attr_t a;
	void *lo;
	size_t size;

	if(pthread_getattr_np(pthread_self(), &a) != 0 || pthread_attr_getstack(&a, &lo, &size) != 0)
		_exit(3);
	if((char*)&a < (char*)lo || (char*)&a >= (char*)lo + size)
		_exit(4);
	((volatile char*)lo)[4096] = 1;	/* the lowest byte above the guard page */
	if(v != NULL)
		((volatile char*)lo)[100] = 1;
	_exit(0);
	return NULL;
}

static void*
_exitthread(void *v)
{
	(void)v;
	_exit(42);
	return NULL;
}

static void*
exitthread(void *v)
{
	(void)v;
	exit(43);
	return NULL;
}

static void
testnonblock(void)
{
	pthread_t t;
	int p[2], i, st[4];

	if(pipe(p) == 0){
		nonblockwrite("pipe", p[1], p[0]);
		close(p[0]);
		close(p[1]);
	}
	if(socketpair(AF_UNIX, SOCK_STREAM, 0, p) == 0){
		nonblockwrite("socketpair", p[1], p[0]);
		close(p[0]);
		close(p[1]);
	}
	for(i = 0; i < 2; i++){
		st[i] = -1;
		fflush(stdout);
		if(fork() == 0){
			pthread_create(&t, NULL, i ? exitthread : _exitthread, NULL);
			pause();
			_exit(5);
		}
		wait(&st[i]);
	}
	check("the status is the thread's that ends the program", WIFEXITED(st[0]) && WEXITSTATUS(st[0]) == 42 && WIFEXITED(st[1]) && WEXITSTATUS(st[1]) == 43,
		"_exit %#x, exit %#x", st[0], st[1]);
	for(i = 0; i < 4; i++){		/* thread, main; in bounds, over the end */
		st[i] = -1;
		fflush(stdout);
		if(fork() == 0){
			if(i & 2)
				overrun(i & 1 ? &i : NULL);
			pthread_create(&t, NULL, overrun, i & 1 ? &i : NULL);
			pause();
			_exit(5);
		}
		wait(&st[i]);
	}
	/* 3: main is on the kernel's stack: a program not linked by toolchain/gcc's gcc */
	check("pthread_getattr_np: the stack", st[0] == 0 && (st[2] == 0 || WEXITSTATUS(st[2]) == 3), "thread %#x, main %#x", st[0], st[2]);
	{
		sem_t *s, *s2;
		struct timespec ts;
		int v, x, y;

		sem_unlink("/apetest");
		s = sem_open("/apetest", O_CREAT|O_EXCL, 0600, 1);
		check("sem_open", s != SEM_FAILED, "errno %d", errno);
		if(s != SEM_FAILED){
			x = sem_open("/apetest", O_CREAT|O_EXCL, 0600, 1) == SEM_FAILED ? errno : 0;
			v = -1;
			sem_getvalue(s, &v);
			sem_wait(s);
			fflush(stdout);
			if(fork() == 0){
				s2 = sem_open("/apetest", 0);
				if(s2 == SEM_FAILED)
					_exit(1);
				sem_post(s);	/* the inherited one and the opened one */
				sem_post(s2);
				_exit(0);
			}
			clock_gettime(CLOCK_REALTIME, &ts);
			ts.tv_sec += 10;
			y = sem_timedwait(s, &ts) == 0 && sem_timedwait(s, &ts) == 0;
			wait(&i);
			check("sem_open: a child's posts", v == 1 && x == EEXIST && y && i == 0, "value %d, errno %d, waits %d, child %#x", v, x, y, i);
			i = sem_unlink("/apetest");
			s2 = sem_open("/apetest", O_CREAT, 0600, 7);
			sem_getvalue(s2, &v);
			check("sem_unlink: the name anew", i == 0 && s2 != SEM_FAILED && s2 != s && v == 7, "%d, value %d", i, v);
			sem_unlink("/apetest");
			check("sem_close", sem_close(s) == 0 && sem_close(s2) == 0, "errno %d", errno);
		}
	}
	check("running over a stack is a fault", WIFSIGNALED(st[1]) && (WIFSIGNALED(st[3]) || WEXITSTATUS(st[3]) == 3), "thread %#x, main %#x", st[1], st[3]);
}

/* 9space, for CPython and OpenSSL: addresses of 32 bits, getrusage, the user list, nl_langinfo, timegm */
static void
testpython(void)
{
	struct { unsigned char a[4]; unsigned char after[12]; } b;
	struct sockaddr_in sin;
	struct rusage ru;
	struct passwd *pw;
	struct dirent *de;
	struct tm tm;
	struct stat st;
	long long sec;
	time_t t;
	DIR *d;
	char path[300];
	volatile double x;
	int i, n, self, fd, ok, one;

	check("struct in_addr: 4 bytes", sizeof(struct in_addr) == 4 && sizeof(struct sockaddr_in) == 16 && offsetof(struct sockaddr_in, sin_addr) == 4,
		"in_addr %d, sockaddr_in %d", (int)sizeof(struct in_addr), (int)sizeof(struct sockaddr_in));
	memset(&b, 0xa5, sizeof b);
	i = inet_pton(AF_INET, "192.168.1.14", b.a);
	for(ok = 1, n = 0; n < (int)sizeof b.after; n++)
		ok &= b.after[n] == 0xa5;
	check("inet_pton writes 4 bytes", i == 1 && memcmp(b.a, "\xc0\xa8\x01\x0e", 4) == 0 && ok, "returned %d, the bytes after %s", i, ok ? "kept" : "overwritten");
	check("htonl, ntohl", htonl(INADDR_LOOPBACK) == inet_addr("127.0.0.1") && ntohl(htonl(0x89abcdefu)) == 0x89abcdefu && sizeof(htonl(1)) == 4,
		"%lx", (unsigned long)htonl(INADDR_LOOPBACK));
	memset(&sin, 0, sizeof sin);
	sin.sin_family = AF_INET;
	sin.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	i = getnameinfo((struct sockaddr*)&sin, sizeof sin, path, sizeof path, NULL, 0, NI_NUMERICHOST);
	check("getnameinfo of 127.0.0.1", i == 0 && strcmp(path, "127.0.0.1") == 0, "%d %s", i, path);
	one = 1;
	fd = socket(PF_INET, SOCK_STREAM, 0);
	check("setsockopt TCP_NODELAY", fd >= 0 && setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &one, sizeof one) == 0, "errno %d", errno);
	if(fd >= 0)
		close(fd);

	/* some 100 ms of user time at least */
	getrusage(RUSAGE_SELF, &ru);
	t = ru.ru_utime.tv_sec*1000 + ru.ru_utime.tv_usec/1000;
	for(x = 1, i = 0; i < 200*1000*1000; i++)
		x = x*1.0000001;
	i = getrusage(RUSAGE_SELF, &ru);
	t = ru.ru_utime.tv_sec*1000 + ru.ru_utime.tv_usec/1000 - t;
	check("getrusage: user time counts", i == 0 && t >= 20 && t < 60*1000, "%d, %ld ms", i, (long)t);
	check("getrusage: who", getrusage(17, &ru) == -1 && errno == EINVAL && getrusage(RUSAGE_CHILDREN, &ru) == 0, "errno %d", errno);

	n = self = 0;
	setpwent();
	while((pw = getpwent()) != NULL && n < 10000){
		n++;
		self |= strcmp(pw->pw_name, getlogin()) == 0;
	}
	endpwent();
	check("getpwent: the users, and me", n > 0 && self, "%d users", n);
	n = self = 0;
	setgrent();
	{
		struct group *g;
		while((g = getgrent()) != NULL && n < 10000){
			n++;
			self |= strcmp(g->gr_name, getlogin()) == 0;
		}
	}
	endgrent();
	check("getgrent: the groups, and mine", n > 0 && self, "%d groups", n);

	check("sysconf(_SC_IOV_MAX)", sysconf(_SC_IOV_MAX) >= 16, "%ld", sysconf(_SC_IOV_MAX));
	{
		volatile double two = 2, lo = 0x1.a934f0979a371p+1, hi = 0x1.a934f0979a372p+1, z = -0.0, sub = 0x1.ffffffffffffap-1023;

		check("pow to the last bit", pow(two, lo) < 10 && pow(two, hi) > 10, "%a %a", pow(two, lo), pow(two, hi));
		check("ldexp to a subnormal number", ldexp(two, -1075) == 0x1p-1074 && ldexp(sub, -1) > 0, "%a %a", ldexp(two, -1075), ldexp(sub, -1));
		check("the sign of a zero", signbit(floor(z)) && signbit(ldexp(z, 3)) && signbit(sinh(z)), NULL);
	}
	{
		fd_set r;
		struct timeval tv = {0, 0};
		char *av[] = {"/no/such/program", NULL};
		int p[2], k, e, e2;
		pid_t kid;

		fd = open("/dev/null", O_RDONLY);
		close(fd);
		FD_ZERO(&r);
		FD_SET(fd, &r);
		errno = 0;
		k = select(fd+1, &r, NULL, NULL, &tv);
		check("select of a closed descriptor: EBADF", k < 0 && errno == EBADF, "%d errno %d", k, errno);

		pipe(p);
		fcntl(p[1], F_SETFD, FD_CLOEXEC);
		if((kid = fork()) == 0){
			execv(av[0], av);
			e2 = errno;
			write(p[1], &e2, sizeof e2);
			_exit(0);
		}
		close(p[1]);
		e2 = 0;
		k = read(p[0], &e2, sizeof e2);
		close(p[0]);
		waitpid(kid, &e, 0);
		check("an exec that fails keeps the close-on-exec descriptors", k == sizeof e2 && e2 == ENOENT, "%d errno %d", k, e2);

		pipe(p);
		fcntl(p[1], F_SETFD, FD_CLOEXEC);
		if((kid = fork()) == 0){
			char *av[] = {"/bin/sleep", "20", NULL};

			execv(av[0], av);
			_exit(1);
		}
		close(p[1]);
		k = read(p[0], &e2, sizeof e2);
		close(p[0]);
		kill(kid, SIGTERM);
		waitpid(kid, &e, 0);
		check("close at exec; SIGTERM right after it; the status", k == 0 && WIFSIGNALED(e) && WTERMSIG(e) == SIGTERM, "%d status %#x", k, e);
		if((kid = fork()) == 0){
			char *av[] = {"/bin/sleep", "20", NULL};

			execv(av[0], av);
			_exit(1);
		}
		usleep(300000);
		kill(kid, SIGKILL);
		waitpid(kid, &e, 0);
		check("SIGKILL's status", WIFSIGNALED(e) && WTERMSIG(e) == SIGKILL, "status %#x", e);
		/* at any moment of the exec: none is lost */
		for(k = n = 0; k < 40; k++){
			if((kid = fork()) == 0){
				char *av[] = {"/bin/sleep", "1", NULL};

				execv(av[0], av);
				_exit(1);
			}
			usleep(k*100);
			kill(kid, SIGKILL);
			waitpid(kid, &e, 0);
			if(WIFSIGNALED(e) && WTERMSIG(e) == SIGKILL)
				n++;
		}
		check("SIGKILL during an exec", n == 40, "%d of 40", n);
	}
	/* the program's children, whichever thread forks or waits */
	{
		static pid_t kid;
		pthread_t th;
		int e, e2 = 0;
		void *r;

		pthread_create(&th, NULL, forker, &kid);
		pthread_join(th, NULL);
		e = waitpid(kid, &e2, 0);
		check("main waits for the child of a thread that ended", kid > 0 && e == kid && WEXITSTATUS(e2) == 7, "%d of %d, %#x", e, kid, e2);
		if((kid = fork()) == 0){
			usleep(100000);
			_exit(9);
		}
		pthread_create(&th, NULL, waiter, &kid);
		pthread_join(th, &r);
		check("a thread waits for main's child", (long)r == 9, "%ld", (long)r);
		check("waitpid for no child: ECHILD", waitpid(kid, &e2, 0) == -1 && errno == ECHILD && wait(&e2) == -1 && errno == ECHILD, "errno %d", errno);
		if((kid = fork()) == 0)
			_exit(system("exit 0") == 0 ? 5 : 6);
		e2 = 0;
		check("a child forks and waits too", waitpid(kid, &e2, 0) == kid && WEXITSTATUS(e2) == 5, "%#x", e2);
		e = inet_pton(AF_INET6, "2001:db8:0:0:1::7", &b) == 1;
		check("inet_ntop shortens zeros", e && inet_ntop(AF_INET6, &b, path, sizeof path) != NULL && strcmp(path, "2001:db8::1:0:0:7") == 0, "%s", path);
		memset(&b, 0, sizeof b);
		check("inet_ntop of ::", inet_ntop(AF_INET6, &b, path, sizeof path) != NULL && strcmp(path, "::") == 0, "%s", path);
	}
	setlocale(LC_ALL, "C");
	check("setlocale: the names", strcmp(setlocale(LC_ALL, NULL), "C") == 0 && strcmp(setlocale(LC_MESSAGES, "POSIX"), "C") == 0
		&& strcmp(setlocale(LC_CTYPE, ""), "C.UTF-8") == 0 && setlocale(LC_ALL, "de_DE") == NULL, "%s", setlocale(LC_ALL, NULL));
	snprintf(path, sizeof path, "%s", setlocale(LC_ALL, NULL));
	setlocale(LC_ALL, "");
	check("setlocale: LC_ALL kept and restored", strcmp(setlocale(LC_ALL, NULL), "C.UTF-8") == 0 && setlocale(LC_ALL, path) != NULL
		&& strcmp(setlocale(LC_CTYPE, NULL), "C.UTF-8") == 0 && strcmp(setlocale(LC_TIME, NULL), "C") == 0, "%s", path);
	check("nl_langinfo", strcmp(nl_langinfo(CODESET), "UTF-8") == 0 && strcmp(nl_langinfo(MON_12), "December") == 0
		&& strcmp(nl_langinfo(RADIXCHAR), ".") == 0 && strcmp(nl_langinfo(ABDAY_1), "Sun") == 0 && strcmp(nl_langinfo(T_FMT), "%H:%M:%S") == 0, "%s", nl_langinfo(CODESET));

	ok = 1;
	for(sec = -5000000000LL; sec < 9000000000LL && ok; sec += 86399*37){
		t = sec;
		if(t != sec)
			continue;	/* 386: 32 bits */
		gmtime_r(&t, &tm);
		ok = timegm(&tm) == t;
	}
	check("timegm is gmtime's inverse", ok, "at %lld", (long long)t);
	memset(&tm, 0, sizeof tm);
	tm.tm_year = 126; tm.tm_mon = 13; tm.tm_mday = 30;	/* 30 February 2027 */
	t = timegm(&tm);
	check("timegm carries", t == 1803945600 && tm.tm_mon == 2 && tm.tm_mday == 2 && tm.tm_year == 127, "%lld, %d-%d", (long long)t, tm.tm_mon, tm.tm_mday);

	check("FLT_ROUNDS", FLT_ROUNDS == 1, "%d", FLT_ROUNDS);
	d = opendir("/dev");
	ok = 0;
	while(d != NULL && (de = readdir(d)) != NULL)
		if(strcmp(de->d_name, "null") == 0){
			ok = stat("/dev/null", &st) == 0 && st.st_ino == de->d_ino;
			break;
		}
	if(d != NULL)
		closedir(d);
	check("dirent's d_ino", ok, "not stat's");
	fd = open("/dev/null", O_RDONLY);
	n = 0x55;
	check("ioctl: an unknown request", ioctl(fd, 0x9999, &n) == -1 && n == 0x55, "n %d", n);
	close(fd);
}

/*
 * sockets: datagrams with and without connect, recv's flags, the options kept,
 * shutdown's half close, a listener's port free after close, the sockets that go over exec
 */
static struct sockaddr_in
loop(int port)
{
	struct sockaddr_in a;

	memset(&a, 0, sizeof a);
	a.sin_family = AF_INET;
	a.sin_port = htons(port);
	a.sin_addr.s_addr = htonl(0x7f000001);
	return a;
}

static pthread_barrier_t dotbar;

static void *
dotthread(void *a)
{
	char *cwd;
	struct stat st;

	(void)a;
	pthread_barrier_wait(&dotbar);	/* it runs, in the old directory */
	pthread_barrier_wait(&dotbar);	/* main has changed it */
	check("thread: chdir of main, stat", stat("dotfile", &st) == 0, "%d", errno);
	cwd = getcwd(NULL, 0);
	check("thread: chdir of main, getcwd", cwd != NULL && strcmp(cwd, "/tmp/dotdir") == 0, "%s", cwd ? cwd : "nil");
	free(cwd);
	chdir("sub");
	return NULL;
}

static int appendfd;

static void *
appender(void *a)
{
	int i;

	for(i = 0; i < 200; i++)
		write(appendfd, a, 16);
	return NULL;
}

static char bigfile[65536];

static void
noexit1(int s)
{
	(void)s;
}

static void
testfiles(void)
{
	pthread_t t, t2;
	struct stat st;
	char buf[64], *cwd;
	uint64_t v;
	int fd, m, s, n, st1;
	struct winsize w;

	mkdir("/tmp/dotdir", 0777);
	mkdir("/tmp/dotdir/sub", 0777);
	close(open("/tmp/dotdir/dotfile", O_WRONLY|O_CREAT, 0666));
	{	/* a write that a signal interrupts: the count of what went */
		int pv[2];
		long got, k;

		pipe(pv);
		signal(SIGUSR1, noexit1);
		if((n = fork()) == 0){
			static char block[1000000];

			close(pv[0]);
			for(got = 0; got < sizeof block; got += k)
				if((k = write(pv[1], block+got, sizeof block - got)) < 0){
					if(errno != EINTR)
						break;
					k = 0;
				}
			_exit(0);
		}
		close(pv[1]);
		usleep(200000);
		kill(n, SIGUSR1);
		usleep(100000);
		kill(n, SIGUSR1);
		usleep(100000);
		for(got = 0; (k = read(pv[0], bigfile, sizeof bigfile)) > 0; got += k)
			;
		waitpid(n, NULL, 0);
		close(pv[0]);
		check("a write interrupted: nothing twice", got == 1000000, "%d", (int)got);
	}
	pthread_barrier_init(&dotbar, NULL, 2);
	pthread_create(&t, NULL, dotthread, NULL);
	pthread_barrier_wait(&dotbar);
	chdir("/tmp/dotdir");
	pthread_barrier_wait(&dotbar);
	pthread_join(t, NULL);
	cwd = getcwd(NULL, 0);
	check("main: chdir of a thread", cwd != NULL && strcmp(cwd, "/tmp/dotdir/sub") == 0, "%s", cwd ? cwd : "nil");
	free(cwd);
	errno = 0;
	check("getcwd: ERANGE", getcwd(buf, 5) == NULL && errno == ERANGE, "%d", errno);
	if(fork() == 0){
		execl("/bin/pwd", "pwd", NULL);
		_exit(1);
	}
	wait(&st1);
	chdir("/tmp");
	unlink("/tmp/dotdir/dotfile");
	rmdir("/tmp/dotdir/sub");
	rmdir("/tmp/dotdir");

	appendfd = open("/tmp/appended", O_WRONLY|O_CREAT|O_TRUNC|O_APPEND, 0666);
	pthread_create(&t, NULL, appender, "aaaaaaaaaaaaaaaa");
	pthread_create(&t2, NULL, appender, "bbbbbbbbbbbbbbbb");
	pthread_join(t, NULL);
	pthread_join(t2, NULL);
	fstat(appendfd, &st);
	check("two threads append", st.st_size == 2*200*16, "%d", (int)st.st_size);
	check("fchown: no change", fchown(appendfd, -1, -1) == 0 && fchown(appendfd, st.st_uid, st.st_gid) == 0, "%d", errno);
	close(appendfd);
	unlink("/tmp/appended");
	check("fchown: EBADF", fchown(appendfd, -1, -1) == -1 && errno == EBADF, "%d", errno);
	check("dup2: EBADF, the other stays", dup2(-1, 1) == -1 && errno == EBADF && fcntl(1, F_GETFD) >= 0, "%d", errno);
	errno = 0;
	check("open \"\": ENOENT", open("", O_RDONLY) == -1 && errno == ENOENT, "%d", errno);
	check("a directory for writing: EISDIR", open("/tmp", O_WRONLY) == -1 && errno == EISDIR, "%d", errno);

	fd = eventfd(40, EFD_NONBLOCK);
	v = 2;
	write(fd, &v, sizeof v);
	v = 0;
	n = read(fd, &v, sizeof v);
	check("eventfd adds up", n == 8 && v == 42, "%d %d", n, (int)v);
	n = read(fd, &v, sizeof v);
	check("eventfd empty", n == -1 && errno == EAGAIN, "%d", n);
	close(fd);
	fd = eventfd(2, EFD_NONBLOCK|EFD_SEMAPHORE);
	n = read(fd, &v, sizeof v) == 8 && v == 1 && read(fd, &v, sizeof v) == 8 && v == 1;
	check("eventfd semaphore", n && read(fd, &v, sizeof v) == -1, "%d", n);
	close(fd);

	memset(&w, 0, sizeof w);
	w.ws_row = 33;
	w.ws_col = 77;
	n = openpty(&m, &s, buf, NULL, &w);
	{
		struct stat a, b;

		check("fstat of a pty", n == 0 && fstat(m, &a) == 0 && fstat(s, &b) == 0 && S_ISCHR(a.st_mode) && S_ISCHR(b.st_mode), "%o %o", (int)a.st_mode, (int)b.st_mode);
	}
	{
		struct addrinfo h, *r = NULL;
		int e;

		memset(&h, 0, sizeof h);
		h.ai_socktype = SOCK_STREAM;
		h.ai_flags = AI_PASSIVE;
		e = getaddrinfo("::", "8000", &h, &r);
		check("getaddrinfo ::", e == 0 && r != NULL && r->ai_family == AF_INET6, "%d family %d", e, r != NULL ? r->ai_family : -1);
		if(r != NULL)
			freeaddrinfo(r);
	}
	check("openpty", n == 0 && isatty(s) && ttyname(s) != NULL && strcmp(ttyname(s), buf) == 0, "%d %s", n, n == 0 ? ttyname(s) : "");
	if(n == 0){
		memset(&w, 0, sizeof w);
		ioctl(m, TIOCGWINSZ, &w);
		check("openpty: size", w.ws_row == 33 && w.ws_col == 77, "%d %d", w.ws_row, w.ws_col);
		close(m);
		close(s);
	}
	n = forkpty(&m, NULL, NULL, NULL);
	if(n == 0){
		_exit(write(1, "child\n", 6) == 6 && isatty(0) ? 7 : 8);
	}
	n = read(m, buf, sizeof buf - 1);
	buf[n > 0 ? n : 0] = 0;
	wait(&st1);
	check("forkpty", strncmp(buf, "child", 5) == 0 && WEXITSTATUS(st1) == 7, "%s %x", buf, st1);
	close(m);
}

static void
noexit(void)
{
}

/* a shared object's size is the one ftruncate gave, for another process too */
static void
testshmsize(void)
{
	struct stat st;
	int fd, n;

	shm_unlink("/apegnutest.size");
	fd = shm_open("/apegnutest.size", O_CREAT|O_RDWR, 0600);
	ftruncate(fd, 4097);
	if((n = fork()) == 0){
		fd = shm_open("/apegnutest.size", O_RDWR, 0);
		_exit(fd >= 0 && fstat(fd, &st) == 0 && st.st_size == 4097 && S_ISREG(st.st_mode) ? 7 : 1);
	}
	waitpid(n, &n, 0);
	check("a shared object's size in another process", WIFEXITED(n) && WEXITSTATUS(n) == 7, "%#x", n);
	ftruncate(fd, 5);
	check("and after ftruncate", fstat(fd, &st) == 0 && st.st_size == 5, "%d", (int)st.st_size);
	close(fd);
	shm_unlink("/apegnutest.size");
}

/* getpid is the program's in every thread, and in a thread's child its own */
static void *
pidthread(void *v)
{
	int *r = v, st, p;

	r[0] = getpid();
	p = fork();
	if(p == 0)
		_exit(getpid() != r[0] && getppid() == r[0] ? 7 : 1);
	st = 0;
	waitpid(p, &st, 0);
	r[1] = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
	return NULL;
}

static void
testpid(void)
{
	pthread_t t;
	int r[2] = { 0, 0 };

	pthread_create(&t, NULL, pidthread, r);
	pthread_join(t, NULL);
	check("getpid in a thread", r[0] == getpid(), "%d %d", r[0], getpid());
	check("getpid, getppid in a thread's child", r[1] == 7, "%d", r[1]);
}

static void
testsockets(void)
{
	struct sockaddr_in a, b;
	struct pollfd p;
	struct msghdr m;
	struct iovec v[2];
	char buf[64], big[3000];
	int s, c, n, len, v1, sv[2], i;

	s = socket(AF_INET, SOCK_DGRAM, 0);
	a = loop(0);
	len = sizeof a;
	n = bind(s, &a, sizeof a);
	if(n == 0)
		n = getsockname(s, &a, &len);
	check("udp bind", n == 0 && ntohs(a.sin_port) != 0, "%s", strerror(errno));
	if(n != 0)
		return;	/* no loopback here */
	c = socket(AF_INET, SOCK_DGRAM, 0);
	n = sendto(c, "one", 3, 0, &a, sizeof a);
	check("udp sendto", n == 3, "%d %s", n, strerror(errno));
	len = sizeof b;
	n = recvfrom(s, buf, sizeof buf, 0, &b, &len);
	check("udp recvfrom", n == 3 && memcmp(buf, "one", 3) == 0 && len == sizeof b && b.sin_addr.s_addr == htonl(0x7f000001), "%d %d %s", n, len, strerror(errno));
	n = sendto(s, "back", 4, 0, &b, sizeof b);
	check("udp answer", n == 4 && recv(c, buf, sizeof buf, 0) == 4 && memcmp(buf, "back", 4) == 0, "%d %s", n, strerror(errno));
	sendto(c, "first", 5, 0, &a, sizeof a);
	sendto(c, "", 0, 0, &a, sizeof a);
	sendto(c, "third", 5, 0, &a, sizeof a);
	p.fd = s;
	p.events = POLLIN;
	n = poll(&p, 1, 5000);
	check("udp poll", n == 1 && (p.revents & POLLIN), "%d %x", n, p.revents);
	n = recv(s, buf, 2, MSG_PEEK);
	check("udp peek", n == 2 && memcmp(buf, "fi", 2) == 0, "%d", n);
	n = recv(s, buf, 2, 0);
	check("udp cut", n == 2, "%d", n);
	n = recv(s, buf, sizeof buf, 0);
	check("udp empty datagram", n == 0, "%d", n);
	n = recv(s, buf, sizeof buf, 0);
	check("udp next datagram", n == 5 && memcmp(buf, "third", 5) == 0, "%d", n);
	n = recv(s, buf, sizeof buf, MSG_DONTWAIT);
	check("udp don't wait", n == -1 && errno == EAGAIN, "%d %s", n, strerror(errno));
	n = connect(s, &b, sizeof b);
	n = n == 0 ? write(s, "conn", 4) : -1;
	check("udp connect after bind", n == 4 && read(c, buf, sizeof buf) == 4, "%d %s", n, strerror(errno));
	close(c);
	c = socket(AF_INET, SOCK_DGRAM, 0);
	n = send(c, "x", 1, 0);
	check("udp no peer", n == -1 && errno == EDESTADDRREQ, "%d %s", n, strerror(errno));
	close(c);
	close(s);

	s = socket(AF_INET, SOCK_STREAM, 0);
	v1 = 7;
	len = sizeof v1;
	n = getsockopt(s, SOL_SOCKET, SO_REUSEADDR, &v1, &len);
	check("SO_REUSEADDR unset", n == 0 && v1 == 0, "%d %d", n, v1);
	v1 = 1;
	setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &v1, sizeof v1);
	v1 = 0;
	n = getsockopt(s, SOL_SOCKET, SO_REUSEADDR, &v1, &len);
	check("SO_REUSEADDR set", n == 0 && v1 != 0, "%d %d", n, v1);
	len = sizeof b;
	n = getpeername(s, &b, &len);
	check("getpeername: not connected", n == -1 && errno == ENOTCONN, "%d %s", n, strerror(errno));
	a = loop(0);
	bind(s, &a, sizeof a);
	n = listen(s, 5);
	len = sizeof a;
	getsockname(s, &a, &len);
	check("tcp listen", n == 0 && a.sin_port != 0, "%s", strerror(errno));
	c = socket(AF_INET, SOCK_STREAM, 0);
	n = connect(c, &a, sizeof a);
	len = sizeof b;
	i = n == 0 ? accept(s, &b, &len) : -1;
	check("tcp accept", i >= 0 && len == sizeof b, "%s", strerror(errno));
	n = write(c, "abcdef", 6);
	n = recv(i, buf, 3, MSG_PEEK);
	check("tcp peek", n == 3 && recv(i, buf, sizeof buf, 0) == 6, "%d", n);
	write(c, "last", 4);
	n = shutdown(c, SHUT_WR);
	check("shutdown SHUT_WR", n == 0, "%s", strerror(errno));
	n = recv(i, buf, sizeof buf, 0);
	check("the data before it", n == 4, "%d", n);
	n = recv(i, buf, sizeof buf, 0);
	check("the end after it", n == 0, "%d", n);
	n = write(i, "still", 5);
	check("the other way still open", n == 5 && recv(c, buf, 5, MSG_WAITALL) == 5, "%d", n);
	close(i);
	close(c);
	close(s);
	/* listen must not use up atexit's places */
	for(i = 0; i < 40; i++){
		s = socket(AF_INET, SOCK_STREAM, 0);
		b = loop(0);
		if(bind(s, &b, sizeof b) < 0 || listen(s, 5) < 0)
			break;
		close(s);
	}
	check("40 listens, then atexit", i == 40 && atexit(noexit) == 0, "%d", i);
	/* a full connection on this machine: no wait (it went past the queue, tcp's bypass) */
	s = socket(AF_INET, SOCK_STREAM, 0);
	b = loop(0);
	bind(s, &b, sizeof b);
	listen(s, 5);
	len = sizeof b;
	getsockname(s, &b, &len);
	c = socket(AF_INET, SOCK_STREAM, 0);
	connect(c, &b, sizeof b);
	len = sizeof b;
	i = accept(s, &b, &len);
	fcntl(c, F_SETFL, fcntl(c, F_GETFL)|O_NONBLOCK);
	for(len = 0; len < 100000 && (n = write(c, big, sizeof big)) > 0; len++)
		;
	check("tcp full: EAGAIN", n == -1 && errno == EAGAIN, "%d after %d", n, len);
	p.fd = c;
	p.events = POLLOUT;
	check("tcp full: poll", poll(&p, 1, 50) == 0, "%x", p.revents);
	close(c);
	close(i);
	close(s);
	s = socket(AF_INET, SOCK_STREAM, 0);
	n = listen(s, 5);
	len = sizeof b;
	getsockname(s, &b, &len);
	check("listen without bind", n == 0 && b.sin_port != 0, "%d", n);
	close(s);
	{	/* a Unix socket's server and client in one thread, without O_NONBLOCK and with it */
		struct sockaddr_un un;
		int k;

		memset(&un, 0, sizeof un);
		un.sun_family = AF_UNIX;
		strcpy(un.sun_path, "/tmp/apegnu.sock");
		unlink(un.sun_path);
		s = socket(AF_UNIX, SOCK_STREAM, 0);
		bind(s, &un, sizeof un);
		listen(s, 5);
		for(k = 0; k < 2; k++){
			c = socket(AF_UNIX, k ? SOCK_STREAM|SOCK_NONBLOCK : SOCK_STREAM, 0);
			n = connect(c, &un, sizeof un);
			i = write(c, "early", 5);
			len = accept(s, NULL, NULL);
			memset(big, 0, 16);
			check("unix: connect before accept", n == 0 && i == 5 && read(len, big, 16) == 5 && memcmp(big, "early", 5) == 0, "%d %d", n, i);
			write(len, "answer", 6);
			p.fd = c;
			p.events = POLLIN;
			poll(&p, 1, 1000);
			n = read(c, big, 16);
			check("unix: the server's data alone", n == 6 && memcmp(big, "answer", 6) == 0, "%d", n);
			close(c);
			close(len);
		}
		/* two clients that write and are gone before the accept */
		for(k = 0; k < 2; k++){
			c = socket(AF_UNIX, SOCK_STREAM, 0);
			connect(c, &un, sizeof un);
			write(c, k ? "two" : "one", 3);
			close(c);
		}
		for(k = 0; k < 2; k++){
			len = accept(s, NULL, NULL);
			n = read(len, big, 16);
			i = read(len, big+16, 16);
			check("unix: a client gone before accept", len >= 0 && n == 3 && memcmp(big, k ? "two" : "one", 3) == 0 && i == 0, "%d %d", n, i);
			close(len);
		}
		close(s);
		c = socket(AF_UNIX, SOCK_STREAM, 0);
		n = connect(c, &un, sizeof un);
		check("unix: listener closed: ECONNREFUSED", n == -1 && errno == ECONNREFUSED, "%d %d", n, errno);
		close(c);
		s = socket(AF_UNIX, SOCK_STREAM, 0);
		check("unix: its name is free again", bind(s, &un, sizeof un) == 0, "%d", errno);
		close(s);
		unlink(un.sun_path);
	}
	{	/* a listener passed over exec: it lives on when the parent closes its own */
		struct sockaddr_un u2;
		char num[16], got[8];
		int k;
		char *av[] = { "/tests/apegnutest", "-accept", num, NULL };

		memset(&u2, 0, sizeof u2);
		u2.sun_family = AF_UNIX;
		strcpy(u2.sun_path, "/tmp/apegnutest.exec");
		unlink(u2.sun_path);
		s = socket(AF_UNIX, SOCK_STREAM, 0);
		bind(s, (struct sockaddr *)&u2, sizeof u2);
		listen(s, 5);
		sprintf(num, "%d", s);
		if((k = fork()) == 0){
			execv(av[0], av);
			_exit(1);
		}
		usleep(300000);
		close(s);
		c = socket(AF_UNIX, SOCK_STREAM, 0);
		n = connect(c, (struct sockaddr *)&u2, sizeof u2);
		memset(got, 0, sizeof got);
		if(n == 0)
			read(c, got, 5);
		check("unix: a listener passed over exec", n == 0 && strcmp(got, "hello") == 0, "%d %s", n, got);
		close(c);
		waitpid(k, NULL, 0);
		c = socket(AF_UNIX, SOCK_STREAM, 0);
		n = connect(c, (struct sockaddr *)&u2, sizeof u2);
		check("unix: and gone with its last process", n == -1, "%d", n);
		close(c);
		unlink(u2.sun_path);
	}
	{	/* a tcp listener over SCM_RIGHTS: a socket for the one who gets it */
		int sv2[2], k, got = -1;
		char cbuf[CMSG_SPACE(sizeof(int))], t[4];
		struct msghdr mh;
		struct iovec io = { "m", 1 };
		struct cmsghdr *h;

		memset(&b, 0, sizeof b);
		b.sin_family = AF_INET;
		b.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		s = socket(AF_INET, SOCK_STREAM, 0);
		bind(s, (struct sockaddr *)&b, sizeof b);
		listen(s, 5);
		len = sizeof b;
		getsockname(s, (struct sockaddr *)&b, &len);
		socketpair(AF_UNIX, SOCK_STREAM, 0, sv2);
		memset(&mh, 0, sizeof mh);
		memset(cbuf, 0, sizeof cbuf);
		mh.msg_iov = &io;
		mh.msg_iovlen = 1;
		mh.msg_control = cbuf;
		mh.msg_controllen = sizeof cbuf;
		if((k = fork()) == 0){
			close(s);
			close(sv2[0]);
			io.iov_base = t;
			if(recvmsg(sv2[1], &mh, 0) == 1 && (h = CMSG_FIRSTHDR(&mh)) != NULL){
				memcpy(&got, CMSG_DATA(h), sizeof got);
				if((c = accept(got, NULL, NULL)) >= 0)
					write(c, "yes", 3);
			}
			_exit(0);
		}
		close(sv2[1]);
		h = CMSG_FIRSTHDR(&mh);
		h->cmsg_level = SOL_SOCKET;
		h->cmsg_type = SCM_RIGHTS;
		h->cmsg_len = CMSG_LEN(sizeof(int));
		memcpy(CMSG_DATA(h), &s, sizeof(int));
		n = sendmsg(sv2[0], &mh, 0);
		c = socket(AF_INET, SOCK_STREAM, 0);
		connect(c, (struct sockaddr *)&b, sizeof b);
		p.fd = c;
		p.events = POLLIN;
		memset(t, 0, sizeof t);
		if(poll(&p, 1, 3000) == 1)
			read(c, t, 3);
		check("a tcp listener over SCM_RIGHTS", n == 1 && strcmp(t, "yes") == 0, "%d %s", n, t);
		if(t[0] == 0)
			kill(k, SIGKILL);
		waitpid(k, NULL, 0);
		close(c);
		close(s);
		close(sv2[0]);
	}
	{
		int r1, e1, r2, e2;

		n = open("/tmp/rmdir.file", O_CREAT|O_WRONLY, 0600);
		close(n);
		errno = 0;
		r1 = rmdir("/tmp/rmdir.file");
		e1 = errno;
		r2 = access("/tmp/rmdir.file", F_OK);
		check("rmdir leaves a file", r1 < 0 && e1 == ENOTDIR && r2 == 0, "%d errno %d there %d", r1, e1, r2);
		unlink("/tmp/rmdir.file");
		mkdir("/tmp/rmdir.dir", 0700);
		r1 = rmdir("/tmp/rmdir.dir");
		r2 = open("/tmp/rmdir.none/", O_CREAT|O_WRONLY, 0600);
		e2 = errno;
		check("rmdir; open of name/", r1 == 0 && r2 < 0 && e2 == EISDIR, "%d; %d errno %d", r1, r2, e2);
	}
	{	/* once a listener is closed nobody connects to it, and its port is free */
		struct sockaddr_in in;
		socklen_t len;
		int k, l, c, conn = 0, bound = 0;

		for(k = 0; k < 50; k++){
			memset(&in, 0, sizeof in);
			in.sin_family = AF_INET;
			in.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
			l = socket(AF_INET, SOCK_STREAM, 0);
			bind(l, (struct sockaddr*)&in, sizeof in);
			listen(l, 5);
			len = sizeof in;
			getsockname(l, (struct sockaddr*)&in, &len);
			close(l);
			c = socket(AF_INET, SOCK_STREAM, 0);
			if(connect(c, (struct sockaddr*)&in, sizeof in) < 0 && errno == ECONNREFUSED)
				conn++;
			close(c);
			l = socket(AF_INET, SOCK_STREAM, 0);
			if(bind(l, (struct sockaddr*)&in, sizeof in) == 0 && listen(l, 5) == 0)
				bound++;
			close(l);
		}
		check("closed listener: refused, port free", conn == 50 && bound == 50, "of 50: %d refused, %d bound again", conn, bound);
	}
	{	/* a process group has its leader's number */
		pid_t k, g;
		int e = 0, p2[2], got = 0, r1, r2;
		char t[8];

		pipe(p2);
		if((k = fork()) == 0){
			if(setsid() != getpid() || getpgrp() != getpid())
				_exit(1);
			fork();
			write(p2[1], "x", 1);
			for(;;)
				sleep(10);
		}
		close(p2[1]);
		while(got < 2 && read(p2[0], t, 1) == 1)
			got++;
		g = getpgid(k);
		r1 = killpg(k, SIGKILL);
		waitpid(k, &e, 0);
		r2 = read(p2[0], t, 1);		/* the end: its child is gone too */
		close(p2[0]);
		check("killpg", g == k && getpgid(0) == getpgrp() && r1 == 0 && WIFSIGNALED(e) && WTERMSIG(e) == SIGKILL && r2 == 0, "pid %d group %d, %d, status %#x, %d", k, g, r1, e, r2);
		/* the child closes its files before it leaves the group */
		for(e = 0; e < 200; e++){
			errno = 0;
			if((r1 = killpg(k, SIGTERM)) < 0)
				break;
			usleep(10000);
		}
		check("killpg: nobody", r1 < 0 && errno == ESRCH, "%d errno %d", r1, errno);
		if((k = fork()) == 0){
			setpgid(0, 0);
			kill(0, SIGTERM);
			sleep(2);
			_exit(0);
		}
		waitpid(k, &e, 0);
		check("kill(0) reaches its caller", WIFSIGNALED(e) && WTERMSIG(e) == SIGTERM, "status %#x", e);
	}
	{	/* descriptors come through whatever signals the receiver gets */
		int sv2[2], k, m, got, lost = 0;
		char cbuf[CMSG_SPACE(sizeof(int))], t[4];
		struct msghdr mh;
		struct iovec io = { t, 1 };
		struct cmsghdr *h;
		pid_t me = getpid(), killer;

		signal(SIGUSR1, noexit1);
		socketpair(AF_UNIX, SOCK_STREAM, 0, sv2);
		if((k = fork()) == 0){
			for(i = 0; i < 300; i++){
				memset(&mh, 0, sizeof mh);
				memset(cbuf, 0, sizeof cbuf);
				mh.msg_iov = &io;
				mh.msg_iovlen = 1;
				mh.msg_control = cbuf;
				mh.msg_controllen = sizeof cbuf;
				h = CMSG_FIRSTHDR(&mh);
				h->cmsg_level = SOL_SOCKET;
				h->cmsg_type = SCM_RIGHTS;
				h->cmsg_len = CMSG_LEN(sizeof(int));
				memcpy(CMSG_DATA(h), &sv2[1], sizeof(int));
				sendmsg(sv2[1], &mh, 0);
			}
			_exit(0);
		}
		if((killer = fork()) == 0)
			for(;;){
				kill(me, SIGUSR1);
				usleep(100);
			}
		for(m = 0; m < 300; ){
			memset(&mh, 0, sizeof mh);
			mh.msg_iov = &io;
			mh.msg_iovlen = 1;
			mh.msg_control = cbuf;
			mh.msg_controllen = sizeof cbuf;
			p.fd = sv2[0];
			p.events = POLLIN;
			n = poll(&p, 1, 3000);
			if(n < 0 && errno == EINTR)
				continue;
			if(n != 1)
				break;
			n = recvmsg(sv2[0], &mh, 0);
			if(n < 0 && errno == EINTR)
				continue;
			if(n != 1)
				break;
			m++;
			if((h = CMSG_FIRSTHDR(&mh)) == NULL || mh.msg_controllen == 0)
				lost++;
			else{
				memcpy(&got, CMSG_DATA(h), sizeof got);
				close(got);
			}
		}
		kill(killer, SIGKILL);
		while(waitpid(killer, NULL, 0) < 0 && errno == EINTR)
			;
		while(waitpid(k, NULL, 0) < 0 && errno == EINTR)
			;
		signal(SIGUSR1, SIG_DFL);
		check("descriptors under signals", m == 300 && lost == 0, "%d came, %d without", m, lost);
		close(sv2[0]);
		close(sv2[1]);
	}
	{	/* a server that ends without an accept: its clients see the end */
		struct sockaddr_un u3;
		int k, st;
		char t;

		memset(&u3, 0, sizeof u3);
		u3.sun_family = AF_UNIX;
		strcpy(u3.sun_path, "/tmp/apegnutest.exit");
		unlink(u3.sun_path);
		if((k = fork()) == 0){
			s = socket(AF_UNIX, SOCK_STREAM, 0);
			bind(s, (struct sockaddr *)&u3, sizeof u3);
			listen(s, 5);
			usleep(500000);
			_exit(0);
		}
		usleep(200000);
		c = socket(AF_UNIX, SOCK_STREAM, 0);
		st = connect(c, (struct sockaddr *)&u3, sizeof u3);
		p.fd = c;
		p.events = POLLIN;
		n = poll(&p, 1, 3000);
		check("unix: the server ends without accept", st == 0 && n == 1 && read(c, &t, 1) <= 0, "%d %d", st, n);
		close(c);
		waitpid(k, NULL, 0);
		unlink(u3.sun_path);
	}
	{	/* 60 calls before the first accept, none lost though it comes late */
		int cv[60], k, up, got;
		char t;

		memset(&b, 0, sizeof b);
		b.sin_family = AF_INET;
		b.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
		s = socket(AF_INET, SOCK_STREAM, 0);
		bind(s, (struct sockaddr *)&b, sizeof b);
		listen(s, 100);
		len = sizeof b;
		getsockname(s, (struct sockaddr *)&b, &len);
		for(k = up = 0; k < 60; k++){
			cv[k] = socket(AF_INET, SOCK_STREAM, 0);
			if(connect(cv[k], (struct sockaddr *)&b, sizeof b) == 0)
				up++;
		}
		sleep(4);	/* as long as the kernel keeps a call it has no room for */
		for(k = 0; k < 60; k++){
			p.fd = s;
			p.events = POLLIN;
			if(poll(&p, 1, 2000) != 1 || (c = accept(s, NULL, NULL)) < 0)
				break;
			write(c, "x", 1);
			close(c);
		}
		for(i = got = 0; i < 60; i++){
			p.fd = cv[i];
			p.events = POLLIN;
			if(k == 60 && poll(&p, 1, 2000) == 1 && read(cv[i], &t, 1) == 1 && t == 'x')
				got++;
			close(cv[i]);
		}
		close(s);
		check("60 tcp calls before accept", up == 60 && k == 60 && got == 60, "%d %d %d", up, k, got);
	}
	/* O_NONBLOCK set before listen: accept does not wait; a write after the other's close */
	s = socket(AF_INET, SOCK_STREAM, 0);
	fcntl(s, F_SETFL, O_NONBLOCK);
	b = loop(0);
	bind(s, &b, sizeof b);
	listen(s, 5);
	len = sizeof b;
	n = accept(s, &b, &len);
	check("accept: EAGAIN", n == -1 && errno == EAGAIN, "%d %d", n, errno);
	len = sizeof b;
	getsockname(s, &b, &len);
	fcntl(s, F_SETFL, 0);
	c = socket(AF_INET, SOCK_STREAM, 0);
	connect(c, &b, sizeof b);
	len = sizeof b;
	i = accept(s, &b, &len);
	close(i);
	usleep(20000);
	n = send(c, "x", 1, MSG_NOSIGNAL);
	i = send(c, "x", 1, MSG_NOSIGNAL);
	check("send after the other's close: one goes, then EPIPE", n == 1 && i == -1 && errno == EPIPE, "%d %d", n, i);
	close(c);
	close(s);
	/* the port is free again */
	for(i = 0; i < 50; i++){
		s = socket(AF_INET, SOCK_STREAM, 0);
		if((n = bind(s, &a, sizeof a)) == 0 && (n = listen(s, 5)) == 0)
			break;
		close(s);
		usleep(20000);
	}
	check("the port again after close", n == 0, "%s", strerror(errno));
	close(s);

	socketpair(AF_UNIX, SOCK_STREAM, 0, sv);
	memset(&m, 0, sizeof m);
	memset(big, 'b', sizeof big);
	v[0].iov_base = "head";
	v[0].iov_len = 4;
	v[1].iov_base = big;
	v[1].iov_len = 2000;
	m.msg_iov = v;
	m.msg_iovlen = 2;
	n = sendmsg(sv[0], &m, 0);
	check("sendmsg without descriptors", n == 2004, "%d", n);
	n = recv(sv[1], big, sizeof big, 0);
	check("its data by recv", n == 2004 && memcmp(big, "headb", 5) == 0, "%d", n);
	write(sv[0], big, 2004);
	v[0].iov_base = big;
	v[0].iov_len = sizeof big;
	m.msg_iovlen = 1;
	n = recvmsg(sv[1], &m, 0);
	check("recvmsg of written data", n == 2004, "%d", n);
	{	/* data, a message with a descriptor, data: kept apart (Wayland's clients) */
		char ctl[CMSG_SPACE(sizeof(int))];
		struct cmsghdr *h;
		int got;

		write(sv[0], "plain", 5);
		v[0].iov_base = "withfd";
		v[0].iov_len = 6;
		m.msg_control = ctl;
		m.msg_controllen = sizeof ctl;
		h = CMSG_FIRSTHDR(&m);
		h->cmsg_level = SOL_SOCKET;
		h->cmsg_type = SCM_RIGHTS;
		h->cmsg_len = CMSG_LEN(sizeof(int));
		memcpy(CMSG_DATA(h), &sv[0], sizeof(int));
		sendmsg(sv[0], &m, 0);
		write(sv[0], "tail", 4);
		p.fd = sv[1];
		p.events = POLLIN;
		poll(&p, 1, 1000);
		usleep(50000);
		v[0].iov_base = big;
		v[0].iov_len = sizeof big;
		m.msg_controllen = sizeof ctl;
		n = recvmsg(sv[1], &m, 0);
		check("data before a message with a descriptor", n == 5 && m.msg_controllen == 0, "%d %d", n, (int)m.msg_controllen);
		m.msg_controllen = sizeof ctl;
		n = recvmsg(sv[1], &m, 0);
		got = m.msg_controllen > 0;
		if(got){
			memcpy(&i, CMSG_DATA(CMSG_FIRSTHDR(&m)), sizeof(int));
			close(i);
		}
		check("the message", n == 6 && got && memcmp(big, "withfd", 6) == 0, "%d %d", n, got);
		m.msg_controllen = sizeof ctl;
		n = recvmsg(sv[1], &m, 0);
		check("data after it", n == 4 && memcmp(big, "tail", 4) == 0, "%d", n);
	}
	{	/* a child polls and leaves the data to the parent */
		int pv[2], pw[2];
		char t[8];

		pipe(pv);
		pipe(pw);
		if((n = fork()) == 0){
			p.fd = pv[0];
			p.events = POLLIN;
			poll(&p, 1, 1);
			write(pv[1], "one", 3);
			n = poll(&p, 1, 1000);
			write(pw[1], n == 1 ? "y" : "n", 1);
			poll(&p, 1, 0);
			usleep(50000);
			_exit(0);
		}
		read(pw[0], t, 1);
		waitpid(n, NULL, 0);
		p.fd = pv[0];
		p.events = POLLIN;
		n = poll(&p, 1, 1000);
		memset(t+1, 0, 4);
		if(n == 1)
			read(pv[0], t+1, 4);
		check("poll in a child leaves the parent's data", t[0] == 'y' && n == 1 && memcmp(t+1, "one", 3) == 0, "%c %d", t[0], n);
		n = poll(&p, 1, 20);
		check("poll: the pipe is empty again", n == 0, "%d", n);
		close(pv[0]); close(pv[1]); close(pw[0]); close(pw[1]);
	}
	{	/* the reader's descriptor closed after poll: the writer's error comes at once */
		int pv[2], k;

		for(k = n = 0; k < 20; k++){
			pipe(pv);
			p.fd = pv[0];
			p.events = POLLIN;
			poll(&p, 1, 1);
			close(pv[0]);
			if(send(pv[1], "x", 1, MSG_NOSIGNAL) == -1)
				n++;
			close(pv[1]);
		}
		check("a polled pipe closed: no reader any more", n == 20, "%d", n);
	}
	n = shutdown(sv[0], SHUT_WR);
	check("unix shutdown", n == 0 && read(sv[1], buf, 1) == 0, "%d %s", n, strerror(errno));
	n = write(sv[1], "yet", 3);
	check("unix: the other way still open", n == 3 && read(sv[0], buf, sizeof buf) == 3, "%d", n);
	close(sv[0]);
	close(sv[1]);
}

/* sleep, nanosleep and alarm: what is left */
static void
onalarm(int s)
{
}

static void
testsleep(void)
{
	struct timespec t, r;
	int n;

	signal(SIGALRM, onalarm);
	alarm(100);
	n = alarm(1);
	check("alarm: seconds left", n == 100 || n == 99, "%d", n);
	t.tv_sec = 30;
	t.tv_nsec = 0;
	r.tv_sec = 0;
	n = nanosleep(&t, &r);
	check("nanosleep interrupted", n == -1 && errno == EINTR && r.tv_sec >= 27 && r.tv_sec < 30, "%d %s %ld", n, strerror(errno), (long)r.tv_sec);
	alarm(1);
	n = sleep(30);
	check("sleep: seconds left", n >= 27 && n <= 30, "%d", n);
	alarm(0);
	{	/* a timerfd by itself */
		struct itimerspec it;
		struct pollfd p;
		uint64_t c1, c2;

		p.fd = timerfd_create(CLOCK_REALTIME, 0);
		p.events = POLLIN;
		memset(&it, 0, sizeof it);
		it.it_value.tv_nsec = it.it_interval.tv_nsec = 200000000;
		timerfd_settime(p.fd, 0, &it, NULL);
		c1 = c2 = 0;
		n = read(p.fd, &c1, sizeof c1);
		check("timerfd: read waits for it", n == 8 && c1 == 1, "%d", n);
		n = poll(&p, 1, 3000);
		check("timerfd: poll sees it", n == 1 && read(p.fd, &c2, sizeof c2) == 8 && c2 >= 1, "%d", n);
		close(p.fd);
	}
	n = getgroups(0, NULL);
	check("getgroups", n >= 1, "%d %s", n, strerror(errno));
	n = open("/tmp/setfl", O_WRONLY|O_CREAT|O_TRUNC, 0600);
	fcntl(n, F_SETFL, O_NONBLOCK);
	check("F_SETFL keeps the access mode", (fcntl(n, F_GETFL) & O_ACCMODE) == O_WRONLY, "%x", fcntl(n, F_GETFL));
	close(n);
	unlink("/tmp/setfl");
}

int
main(int argc, char **argv)
{
	pthread_t s;

	/* testmanyfds' child: is fd argv[2] open? */
	if(argc == 3 && strcmp(argv[1], "-fd") == 0)
		exit(fcntl(atoi(argv[2]), F_GETFL) < 0);
	/* testsocketfds' child: a server on the listener it got */
	if(argc == 3 && strcmp(argv[1], "-accept") == 0){
		int c;

		if((c = accept(atoi(argv[2]), NULL, NULL)) < 0)
			exit(1);
		write(c, "hello", 5);
		exit(0);
	}
	/* testshminherit's child: the object, mapped again after exec */
	if(argc == 2 && strcmp(argv[1], "-shm") == 0){
		char *p;
		int fd;

		fd = shm_open("/apegnutest.inherit", O_RDWR, 0);
		p = fd >= 0 ? mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
		if(p == MAP_FAILED || strcmp(p, "inherited") != 0)
			exit(1);
		strcpy(p, "child");
		exit(0);
	}
	/* run.rc: the user lookups with /adm hidden (no /adm/users) */
	if(argc == 2 && strcmp(argv[1], "-pw") == 0){
		testgetpw();
		printf("apegnutest -pw: %d ok, %d failed\n", nok, nfail);
		exit(nfail != 0);
	}
	teststdio();
	musl126();
	testalloc();
	testmmap();
	testmunmap();
	testshm();
	testshminherit(argv[0]);
	testmprotect();
	testseals();
	testentropy();
	testc11threads();
	testgetoptlong();
	testgnuext();
	testregex();
	testpty();
	testtrapcontext();
	testtrapthread();
	testmkdirrace();
	testsigchld();
	testsigchldearly();
	testnosignal();
	testscm();
	testunixnames();
	testposix();
	testthreads();
	testcleanup();
	testforktls();
	testkillpending();
	testaltstack();
	testlocals();
	testselect();
	testbuf();
	testdupfile();
	testmanyfds(argv[0]);
	testat();
	testfilelocks();
	testgetgr();
	testgetpw();
	testpython();
	testpid();
	testshmsize();
	testsockets();
	testfiles();
	testsleep();
	testnonblock();
	testmasks();
	testtime();
	/* exit goes with a thread and a copy proc still there (run.rc: ps) */
	pthread_create(&s, NULL, sleeper, NULL);
	printf("apegnutest: %d ok, %d failed\n", nok, nfail);
	exit(nfail != 0);
}
