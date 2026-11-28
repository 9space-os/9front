/*
 * APE (ANSI/POSIX environment) unit tests, built with the gcc port
 * toolchain like pcc builds (manifest key Ape) and run inside 9front
 * (sys/src/build/host/tests/guest/run.sh). They cover the amd64 parts of libap the port
 * rewrote: main9.s/_callmain (argv, environ), setjmp.s, the system call
 * stubs (gen-9syscall.sh --ape), the _NOTIFY/notecont trampolines
 * behind signal(), sigsetjmp/siglongjmp out of a handler, memcpy and
 * memmove (amd64: musl's, the machine's elsewhere) at every alignment.
 *
 * Output: one "ok name" or "FAIL name: detail" line per check, then
 * "apetest: N ok, M failed".
 */
#define _POSIX_SOURCE
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <setjmp.h>
#include <signal.h>
#include <unistd.h>
#include <fcntl.h>
#include <sys/types.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <errno.h>

/* $cputype of the system the test runs on (sys/src/build/host/tests/guest/run.sh: ARCH=$objtype) */
#if defined(__x86_64__)
#define CPUTYPE	"amd64"
#elif defined(__i386__)
#define CPUTYPE	"386"
#elif defined(__riscv)
#define CPUTYPE	"riscv64"
#else
#define CPUTYPE	"arm64"
#endif

static int nok, nfail;

static void
check(char *name, int ok, char *fmt, ...)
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

static void
testmain(int argc, char **argv, char **envp)
{
	check("argv[0]", argc >= 1 && argv[0] != NULL && strstr(argv[0], "apetest") != NULL,
		"argc %d argv[0] %s", argc, argc > 0 ? argv[0] : "nil");
	check("argv[argc] == NULL", argv[argc] == NULL, NULL);
	check("environ/getenv", envp != NULL && getenv("cputype") != NULL && strcmp(getenv("cputype"), CPUTYPE) == 0,
		"%s", getenv("cputype") ? getenv("cputype") : "nil");
}

static void
teststdio(void)
{
	char buf[64];
	FILE *f;
	double d;

	snprintf(buf, sizeof buf, "%d %ld %lld %x %5.2f %s", -5, -6L, -7LL, 255, 3.14159, "ab");
	check("snprintf", strcmp(buf, "-5 -6 -7 ff  3.14 ab") == 0, "%s", buf);
	d = strtod("2.5e3", NULL);
	check("strtod", d == 2500.0, "%g", d);
	f = fopen("/tmp/apetest", "w+");
	check("fopen", f != NULL, NULL);
	if(f == NULL)
		return;
	fprintf(f, "line %d\n", 42);
	rewind(f);
	buf[0] = 0;
	fgets(buf, sizeof buf, f);
	check("fprintf/rewind/fgets", strcmp(buf, "line 42\n") == 0, "%s", buf);
	fclose(f);
	{
		struct stat st;
		check("stat", stat("/tmp/apetest", &st) == 0 && st.st_size == 8, "size %lld", (long long)st.st_size);
	}
	unlink("/tmp/apetest");
}

static jmp_buf jb;

static void
deep(int n)
{
	if(n == 0)
		longjmp(jb, 0);	/* ansi: longjmp(0) returns 1 */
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
		deep(5);
	}
	check("setjmp/longjmp(0) => 1", r == 1 && v == 2, "r=%d v=%d", r, v);
}

static volatile int gotsig;
static sigjmp_buf sjb;

static void
onusr1(int sig)
{
	gotsig = sig;
}

static void
onalrm(int sig)
{
	siglongjmp(sjb, sig);
}

static void
testsignal(void)
{
	int r;

	signal(SIGUSR1, onusr1);
	gotsig = 0;
	kill(getpid(), SIGUSR1);
	sleep(1);
	check("signal handler runs and returns", gotsig == SIGUSR1, "gotsig %d", gotsig);

	signal(SIGALRM, onalrm);
	r = sigsetjmp(sjb, 1);
	if(r == 0){
		alarm(1);
		for(;;)
			sleep(10);
	}
	check("siglongjmp out of a handler", r == SIGALRM, "r=%d", r);
}

static void
testfork(void)
{
	int p[2], n, st;
	char buf[32];
	pid_t pid;

	pipe(p);
	pid = fork();
	if(pid == 0){
		close(p[0]);
		dup2(p[1], 1);
		execl("/bin/echo", "echo", "ape", "exec", NULL);
		_exit(1);
	}
	close(p[1]);
	n = read(p[0], buf, sizeof buf - 1);
	buf[n > 0 ? n : 0] = 0;
	close(p[0]);
	check("fork/execl/pipe/waitpid", waitpid(pid, &st, 0) == pid && strcmp(buf, "ape exec\n") == 0,
		"%s", buf);
}

/*
 * memcpy and memmove against a byte at a time: every alignment of source
 * and destination, lengths 0 to 64 and a long one, memmove overlapping
 * both ways; the bytes around the destination stay
 */
static void
testmemmove(void)
{
	static unsigned char a[4096], b[4096], want[4096];
	int so, d, n, i, bad, k, which;
	unsigned char *src, *dst;
	static int lens[] = {0, 1, 2, 3, 7, 8, 9, 15, 16, 17, 31, 32, 33, 63, 64, 1000, 2047};
	char *what;

	bad = 0;
	what = "";
	for(which = 0; which < 4 && !bad; which++)
	for(so = 0; so < 8 && !bad; so++)
	for(d = 0; d < 8 && !bad; d++)
	for(k = 0; k < (int)(sizeof lens/sizeof lens[0]) && !bad; k++){
		n = lens[k];
		for(i = 0; i < (int)sizeof a; i++)
			a[i] = i*7 + 3, b[i] = i*13 + 5;
		switch(which){
		case 0:	/* memcpy, separate buffers */
			what = "memcpy";
			memcpy(want, b, sizeof b);
			for(i = 0; i < n; i++)
				want[64+d+i] = a[64+so+i];
			memcpy(b+64+d, a+64+so, n);
			break;
		case 1:	/* memmove, separate buffers */
			what = "memmove";
			memcpy(want, b, sizeof b);
			for(i = 0; i < n; i++)
				want[64+d+i] = a[64+so+i];
			memmove(b+64+d, a+64+so, n);
			break;
		case 2:	/* memmove within one buffer, destination after the source */
		case 3:	/* and before it */
			what = which == 2 ? "memmove up" : "memmove down";
			memcpy(b, a, sizeof a);
			src = b + 64 + so + (which == 3 ? 16 : 0);
			dst = b + 64 + d + (which == 2 ? 16 : 0);
			memcpy(want, a, sizeof a);
			for(i = 0; i < n; i++)
				want[dst-b+i] = a[src-b+i];
			if(memmove(dst, src, n) != dst)
				bad = 1;
			break;
		}
		for(i = 0; i < (int)sizeof b; i++)
			if(b[i] != want[i]){
				bad = 1;
				break;
			}
		if(bad)
			check("memcpy, memmove at every alignment", 0, "%s: source +%d destination +%d length %d: byte %d",
				what, so, d, n, i);
	}
	if(!bad)
		check("memcpy, memmove at every alignment", 1, NULL);
}

/* access(R_OK|X_OK) of a file that may be read and run but not written:
 * APE opened it ORDWR and said no (clang on the CD found no ld.lld) */
static void
testaccess(void)
{
	char *f = "/tmp/apetest.access";
	int fd;

	remove(f);
	fd = open(f, O_WRONLY|O_CREAT|O_TRUNC, 0755);
	if(fd < 0){
		check("access: make a test file", 0, "%s", strerror(errno));
		return;
	}
	write(fd, "#!/bin/rc\n", 10);
	close(fd);
	chmod(f, 0555);
	check("access(R_OK|X_OK) of a file without write permission", access(f, R_OK|X_OK) == 0, "%s", strerror(errno));
	check("access(X_OK) of it", access(f, X_OK) == 0, "%s", strerror(errno));
	check("access(W_OK) of it fails", access(f, W_OK) != 0, NULL);
	chmod(f, 0644);
	remove(f);
}

int
main(int argc, char **argv, char **envp)
{
	testmain(argc, argv, envp);
	teststdio();
	testjmp();
	testsignal();
	testfork();
	testmemmove();
	testaccess();
	printf("apetest: %d ok, %d failed\n", nok, nfail);
	return nfail != 0;
}
