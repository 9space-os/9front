#include "apetest.h"

CASE(posix, "POSIX additions")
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

/* 9front-ng: getentropy (POSIX.1-2024): random bytes from /dev/random, at most 256 */
CASE(entropy, "getentropy, getrandom")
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

CASE(getoptlong, "getopt_long")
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

CASE(gnuext, "GNU and BSD additions")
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
	check("its /proc/n/args: name [args]", strcmp(buf, "t_posix [apegnu-name]") == 0, "%s", buf);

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

CASE(regex, "regcomp, regexec (TRE)")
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

/* 9space, for CPython and OpenSSL: addresses of 32 bits, getrusage, the user list, nl_langinfo, timegm */
CASE(nofile, "getrlimit and sysconf agree on the open files")
{
	struct rlimit l;

	check("getrlimit", getrlimit(RLIMIT_NOFILE, &l) == 0 && l.rlim_cur != RLIM_INFINITY
		&& (long)l.rlim_cur == sysconf(_SC_OPEN_MAX), "%ld, %ld", (long)l.rlim_cur, sysconf(_SC_OPEN_MAX));
}

/* the output of a program that posix_spawn starts, its exit status in *st */
static int
spawned(char *cmd, posix_spawnattr_t *t, posix_spawn_file_actions_t *more, char **env, char *buf, int n, int *st)
{
	char *av[] = {"sh", "-c", cmd, NULL};
	posix_spawn_file_actions_t fa, *a;
	int p[2], r, m, i;
	pid_t pid;

	a = more != NULL ? more : &fa;
	if(more == NULL)
		posix_spawn_file_actions_init(a);
	pipe(p);
	for(i = 0; i < 2; i++){	/* above the descriptors the actions in more take */
		m = fcntl(p[i], F_DUPFD, 40);
		close(p[i]);
		p[i] = m;
	}
	posix_spawn_file_actions_adddup2(a, p[1], 1);
	posix_spawn_file_actions_addclose(a, p[0]);
	posix_spawn_file_actions_addclose(a, p[1]);
	r = posix_spawn(&pid, "/bin/ape/sh", a, t, av, env);
	posix_spawn_file_actions_destroy(a);
	close(p[1]);
	for(m = 0; m < n-1 && (i = read(p[0], buf+m, n-1-m)) > 0; m += i)
		;
	buf[m] = 0;
	close(p[0]);
	*st = -1;
	if(r == 0)
		waitpid(pid, st, 0);
	return r;
}

CASE(spawn, "posix_spawn")
{
	static char *env[] = {"SPAWNED=yes", "PATH=/bin/ape:/bin", NULL};
	char *av[] = {"echo", "x", NULL}, buf[200], d[] = "/tmp/spawnXXXXXX", p[100];
	posix_spawn_file_actions_t fa;
	posix_spawnattr_t t;
	sigset_t set;
	pid_t pid;
	short f;
	int r, st, i, fd, before, after;

	r = spawned("echo $SPAWNED; exit 3", NULL, NULL, env, buf, sizeof buf, &st);
	check("output, environment, status", r == 0 && strcmp(buf, "yes\n") == 0 && WIFEXITED(st) && WEXITSTATUS(st) == 3, "%d: %s, %#x", r, buf, st);

	before = dup(0);
	close(before);
	errno = 0;
	for(i = 0; i < 20; i++){
		r = posix_spawn(&pid, "/bin/no/such", NULL, NULL, av, env);
		if(r != ENOENT)
			break;
	}
	check("a program that is not there: ENOENT", r == ENOENT && errno == 0, "%d, errno %d", r, errno);
	check("and no child left", waitpid(-1, &st, WNOHANG) == -1 && errno == ECHILD, "%s", strerror(errno));
	after = dup(0);
	close(after);
	check("nor a descriptor", before == after, "%d, %d", before, after);

	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_addopen(&fa, 0, "/tmp/no/such", O_RDONLY, 0);
	r = posix_spawnp(&pid, "echo", &fa, NULL, av, NULL);
	check("an action that fails is the result", r == ENOENT, "%d", r);
	posix_spawn_file_actions_destroy(&fa);
	check("a bad descriptor", posix_spawn_file_actions_addclose(&fa, -1) == EBADF, NULL);

	/* every descriptor the pipe of the errors may have is used by an action */
	mktemp(d);
	mkdir(d, 0700);
	snprintf(p, sizeof p, "%s/out", d);
	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_addchdir(&fa, d);
	for(i = 3; i < 12; i++)
		posix_spawn_file_actions_addopen(&fa, i, "out", O_WRONLY|O_CREAT|O_TRUNC, 0600);
	r = spawned("pwd; echo to nine >&9", NULL, &fa, env, buf, sizeof buf, &st);
	check("chdir, open onto many descriptors", r == 0 && strncmp(buf, d, strlen(d)) == 0 && st == 0, "%d: %s, %#x", r, buf, st);
	fd = open(p, O_RDONLY);
	r = fd < 0 ? 0 : read(fd, buf, sizeof buf-1);
	buf[r > 0 ? r : 0] = 0;
	check("what it wrote there", strcmp(buf, "to nine\n") == 0, "%s", buf);
	fcntl(fd, F_SETFD, FD_CLOEXEC);
	lseek(fd, 0, SEEK_SET);
	posix_spawn_file_actions_init(&fa);
	posix_spawn_file_actions_adddup2(&fa, fd, fd);
	snprintf(buf, sizeof buf, "cat <&%d", fd);
	r = spawned(buf, NULL, &fa, env, buf, sizeof buf, &st);
	check("dup2 onto itself clears close-on-exec", r == 0 && strcmp(buf, "to nine\n") == 0, "%d: %s", r, buf);
	close(fd);
	unlink(p);
	rmdir(d);

	posix_spawnattr_init(&t);
	check("flags", posix_spawnattr_setflags(&t, 0x4000) == EINVAL
		&& posix_spawnattr_setflags(&t, POSIX_SPAWN_SETPGROUP|POSIX_SPAWN_SETSIGDEF|POSIX_SPAWN_SETSIGMASK) == 0
		&& posix_spawnattr_getflags(&t, &f) == 0 && f == (POSIX_SPAWN_SETPGROUP|POSIX_SPAWN_SETSIGDEF|POSIX_SPAWN_SETSIGMASK), "%#x", f);
	signal(SIGTERM, SIG_IGN);
	sigemptyset(&set);
	posix_spawnattr_setsigmask(&t, &set);
	r = spawned("kill -TERM $$; echo alive", NULL, NULL, env, buf, sizeof buf, &st);
	check("an ignored signal stays ignored", r == 0 && strcmp(buf, "alive\n") == 0, "%d: %s", r, buf);
	sigaddset(&set, SIGTERM);
	posix_spawnattr_setsigdefault(&t, &set);
	r = spawned("kill -TERM $$; sleep 1; echo alive", &t, NULL, env, buf, sizeof buf, &st);
	check("SETSIGDEF: not here", r == 0 && buf[0] == 0 && st != 0, "%d: %s, %#x", r, buf, st);
	signal(SIGTERM, SIG_DFL);
	posix_spawnattr_destroy(&t);
}

CASE(glob, "fnmatch and glob")
{
	static struct { char *p, *s; int f, r; } v[] = {
		{"*.c", "a.c", 0, 0}, {"*.c", "a.h", 0, 1}, {"?", "\303\244", 0, 0}, {"[a-c]x", "bx", 0, 0},
		{"[!a-c]x", "bx", 0, 1}, {"a*b", "a/b", FNM_PATHNAME, 1}, {"a*b", "a/b", 0, 0},
		{"*", ".x", FNM_PERIOD, 1}, {"\\*", "*", 0, 0}, {"\\*", "x", 0, 1}, {"[[:digit:]]", "7", 0, 0},
		{"ABC", "abc", FNM_CASEFOLD, 0}, {"a[\303\266\303\244]", "a\303\244", 0, 0},
	};
	static char *names[] = {"b.c", "a.c", "c.h", ".hid.c", "d1", "d2"};
	glob_t g;
	char d[] = "/tmp/globXXXXXX", p[200], all[600];
	int i, r;

	for(i = 0; i < sizeof v/sizeof v[0]; i++){
		r = fnmatch(v[i].p, v[i].s, v[i].f);
		check("fnmatch", (r != 0) == v[i].r, "%s, %s, %d: %d", v[i].p, v[i].s, v[i].f, r);
	}
	if(mktemp(d)[0] == 0 || mkdir(d, 0700) < 0){
		check("the directory", 0, "%s", strerror(errno));
		return;
	}
	for(i = 0; i < 6; i++){
		snprintf(p, sizeof p, "%s/%s", d, names[i]);
		if(i < 4)
			close(creat(p, 0666));
		else{
			mkdir(p, 0777);
			strcat(p, "/x.c");
			close(creat(p, 0666));
		}
	}
	snprintf(p, sizeof p, "%s/*.c", d);
	r = glob(p, 0, NULL, &g);
	check("*.c, sorted, no dot file", r == 0 && g.gl_pathc == 2 && strcmp(g.gl_pathv[0]+strlen(d), "/a.c") == 0
		&& strcmp(g.gl_pathv[1]+strlen(d), "/b.c") == 0 && g.gl_pathv[2] == NULL, "%d, %d", r, (int)g.gl_pathc);
	snprintf(p, sizeof p, "%s/*/?.c", d);
	r = glob(p, GLOB_APPEND, NULL, &g);
	check("appended, through directories", r == 0 && g.gl_pathc == 4 && strcmp(g.gl_pathv[3]+strlen(d), "/d2/x.c") == 0, "%d, %d", r, (int)g.gl_pathc);
	globfree(&g);
	snprintf(p, sizeof p, "%s/[cd]*", d);
	r = glob(p, GLOB_MARK, NULL, &g);
	all[0] = 0;
	for(i = 0; r == 0 && i < g.gl_pathc; i++)
		strcat(strcat(all, g.gl_pathv[i]+strlen(d)), " ");
	check("directories marked", strcmp(all, "/c.h /d1/ /d2/ ") == 0, "%d: %s", r, all);
	if(r == 0)
		globfree(&g);
	snprintf(p, sizeof p, "%s/none*", d);
	check("no match", glob(p, 0, NULL, &g) == GLOB_NOMATCH, "found");
	r = glob(p, GLOB_NOCHECK, NULL, &g);
	check("no match: the pattern", r == 0 && g.gl_pathc == 1 && strcmp(g.gl_pathv[0], p) == 0, "%d", r);
	if(r == 0)
		globfree(&g);
	snprintf(p, sizeof p, "rm -r %s", d);
	system(p);
}

NETCASE(python, "what CPython needs")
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
		{
			static struct { char *a; int un, lo, mapped, compat; } v[] = {
				{"::", 1, 0, 0, 0}, {"::1", 0, 1, 0, 0}, {"::2", 0, 0, 0, 1},
				{"::1.2.3.0", 0, 0, 0, 1}, {"::ffff:1.2.3.4", 0, 0, 1, 0},
				{"::fffe:1.2.3.4", 0, 0, 0, 0}, {"1::", 0, 0, 0, 0}, {"fe80::1", 0, 0, 0, 0},
			};
			int k;

			for(k = 0; k < sizeof v/sizeof v[0]; k++)
				check("IN6_IS_ADDR", inet_pton(AF_INET6, v[k].a, &b) == 1 && !IN6_IS_ADDR_UNSPECIFIED(&b) == !v[k].un
					&& !IN6_IS_ADDR_LOOPBACK(&b) == !v[k].lo && !IN6_IS_ADDR_V4MAPPED(&b) == !v[k].mapped
					&& !IN6_IS_ADDR_V4COMPAT(&b) == !v[k].compat, "%s", v[k].a);
		}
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

ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, posix);
	ATF_TP_ADD_TC(tp, entropy);
	ATF_TP_ADD_TC(tp, getoptlong);
	ATF_TP_ADD_TC(tp, gnuext);
	ATF_TP_ADD_TC(tp, regex);
	ATF_TP_ADD_TC(tp, nofile);
	ATF_TP_ADD_TC(tp, glob);
	ATF_TP_ADD_TC(tp, spawn);
	ATF_TP_ADD_TC(tp, python);
	return atf_no_error();
}
