#include "apetest.h"

/*
 * 9front-ng: a dup of a file (a mounted one: not a stream) polled, the
 * original read, as libwayland does with its fd sources: both read through
 * one buffer, in order; another open of the file has its own offset
 */
CASE(dupfile, "a dup polled, the original read")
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

CASE(mkdirrace, "mkdir of one name by many threads")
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

CASE(manyfds, "more than 96 descriptors, more than FOPEN_MAX streams")
{
	char *argv0 = helper(tc);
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

/* openat, fstatat, unlinkat, fchdir, dirfd relative to a directory's descriptor (gnu/at.c) */
CASE(at, "openat and its kin")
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

PTYCASE(files, "files: append, truncate, holes, dup2")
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

ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, dupfile);
	ATF_TP_ADD_TC(tp, mkdirrace);
	ATF_TP_ADD_TC(tp, manyfds);
	ATF_TP_ADD_TC(tp, at);
	ATF_TP_ADD_TC(tp, files);
	return atf_no_error();
}
