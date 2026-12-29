/*
 * What C libraries (libgit2, sqlite, curl, LLVM) want of POSIX beyond APE: over
 * APE's own. fsync and getsockopt under link names of their own (<unistd.h>,
 * <sys/socket.h>): APE's stay as they are for the tree's programs.
 */
#include <sys/limits.h>
#include <sys/types.h>
#include <sys/time.h>
#include <unistd.h>
#include <stdio.h>
#include <stdlib.h>
#include <utime.h>
#include <pwd.h>
#include <grp.h>
#include <string.h>
#include <errno.h>
#include <fcntl.h>
#include <sys/stat.h>

/* a write is done when the file server answers it (APE's fsync: EINVAL) */
int
__apecompat_fsync(int fd)
{
	return fcntl(fd, F_GETFD) < 0 ? -1 : 0;	/* 9space: EBADF */
}

int
fdatasync(int fd)
{
	return fcntl(fd, F_GETFD) < 0 ? -1 : 0;
}

/* note groups, not sessions */
pid_t
getsid(pid_t pid)
{
	return getpgid(pid);
}

pid_t
getpgid(pid_t pid)
{
	char buf[32];
	int fd, n;

	if(pid == 0)
		return getpgrp();
	snprintf(buf, sizeof buf, "/proc/%d/noteid", pid);
	if((fd = open(buf, O_RDONLY|O_CLOEXEC)) < 0){
		errno = ESRCH;
		return -1;
	}
	n = read(fd, buf, sizeof buf - 1);
	close(fd);
	if(n <= 0){
		errno = ESRCH;
		return -1;
	}
	buf[n] = 0;
	return atoi(buf);
}

/* seconds: stat(5) has no more */
int
utimes(const char *path, const struct timeval *tv)
{
	struct utimbuf u, *up;

	up = NULL;
	if(tv != NULL){
		u.actime = tv[0].tv_sec;
		u.modtime = tv[1].tv_sec;
		up = &u;
	}
	return utime(path, up);
}

static int
pwcopy(struct passwd *p, struct passwd *pw, char *buf, size_t n, struct passwd **res)
{
	char *f[4], **d[4];
	size_t l;
	int i;

	*res = NULL;
	if(p == NULL)
		return errno ? errno : ENOENT;
	*pw = *p;
	f[0] = p->pw_name; d[0] = &pw->pw_name;
	f[1] = p->pw_dir; d[1] = &pw->pw_dir;
	f[2] = p->pw_shell; d[2] = &pw->pw_shell;
	f[3] = NULL;
	for(i = 0; f[i] != NULL; i++){
		l = strlen(f[i]) + 1;
		if(l > n)
			return ERANGE;
		memcpy(buf, f[i], l);
		*d[i] = buf;
		buf += l;
		n -= l;
	}
	*res = pw;
	return 0;
}

int
getpwuid_r(uid_t uid, struct passwd *pw, char *buf, size_t n, struct passwd **res)
{
	return pwcopy(getpwuid(uid), pw, buf, n, res);
}

int
getpwnam_r(const char *name, struct passwd *pw, char *buf, size_t n, struct passwd **res)
{
	return pwcopy(getpwnam(name), pw, buf, n, res);
}

/* g into gr, the member list and the strings into buf */
static int
grcopy(struct group *g, struct group *gr, char *buf, size_t n, struct group **res)
{
	char *e, **m;
	size_t i, k, l;

	*res = NULL;
	if(g == NULL)
		return 0;
	for(k = 0; g->gr_mem != NULL && g->gr_mem[k] != NULL; k++)
		;
	e = buf + n;
	/* the pointers first, aligned */
	i = -(size_t)buf % sizeof(char *);
	if(n < i || (n-i)/sizeof(char *) < k+1)
		return ERANGE;
	m = (char **)(buf + i);
	buf = (char *)(m + k + 1);
	*gr = *g;
	gr->gr_mem = m;
	for(i = 0; i < k+2; i++){
		char *s = i < k ? g->gr_mem[i] : i == k ? g->gr_name : g->gr_passwd;

		l = strlen(s) + 1;
		if((size_t)(e - buf) < l)
			return ERANGE;
		memcpy(buf, s, l);
		if(i < k)
			m[i] = buf;
		else if(i == k)
			gr->gr_name = buf;
		else
			gr->gr_passwd = buf;
		buf += l;
	}
	m[k] = NULL;
	*res = gr;
	return 0;
}

int
getgrgid_r(gid_t gid, struct group *gr, char *buf, size_t n, struct group **res)
{
	return grcopy(getgrgid(gid), gr, buf, n, res);
}

int
getgrnam_r(const char *name, struct group *gr, char *buf, size_t n, struct group **res)
{
	return grcopy(getgrnam(name), gr, buf, n, res);
}

/* the file at least off+len long: no blocks to reserve on Plan 9's file servers */
int
posix_fallocate(int fd, off_t off, off_t len)
{
	struct stat st;

	if(fstat(fd, &st) < 0)
		return errno;
	if(st.st_size < off + len && ftruncate(fd, off + len) < 0)
		return errno;
	return 0;
}

/*
 * APE's getsockopt fails without an errno (libbsd's socket.c): curl asks SO_ERROR
 * after connect, whose connect(2) is done or failed already.
 */
#define _BSD_EXTENSION
#include <sys/socket.h>

extern int __apecompat_sockinfo(int, int *, int *);	/* bsd/socket.c */

extern int _sock_getopt(int, int, int, void *, int);	/* 9space: bsd/sockopt.c */

static int
sockopt(int fd, int level, int opt, void *val, int *len)
{
	int n;

	if((n = _sock_getopt(fd, level, opt, val, *len)) < 0)
		return -1;
	*len = n;
	return 0;
}

int
__apecompat_getsockopt(int fd, int level, int opt, void *val, int *len)
{
	int domain, stype;

	if(val == NULL || len == NULL || *len < (int)sizeof(int)){
		errno = EINVAL;
		return -1;
	}
	if(level != SOL_SOCKET)
		return sockopt(fd, level, opt, val, len);
	switch(opt){
	case SO_ERROR:
		*(int *)val = 0;
		break;
	case SO_DOMAIN:	/* 9front-ng: what socket made it */
	case SO_TYPE:
		if(__apecompat_sockinfo(fd, &domain, &stype) < 0){
			errno = ENOTSOCK;
			return -1;
		}
		*(int *)val = opt == SO_DOMAIN ? domain : stype;
		break;
	case SO_PEERCRED:
		/* 9front-ng: a PF_UNIX peer: the same machine and user; its pid not known */
		if(*len < (int)sizeof(struct ucred)){
			errno = EINVAL;
			return -1;
		}
		((struct ucred *)val)->pid = 0;
		((struct ucred *)val)->uid = getuid();
		((struct ucred *)val)->gid = getgid();
		*len = sizeof(struct ucred);
		return 0;
	default:
		return sockopt(fd, level, opt, val, len);
	}
	*len = sizeof(int);
	return 0;
}

/*
 * Resource limits: Plan 9 has none to ask for. The stack: a Rust program's are
 * stack slots of std's (64 MB, std's __plan9_thread_spawn is there), a C
 * program's the kernel's stack segment or ap/gnu/pthread.c's (16 MB).
 */
#include <sys/resource.h>

extern void *__plan9_thread_spawn(size_t, void (*)(void *), void *) __attribute__((weak));

int
getrlimit(int r, struct rlimit *l)
{
	rlim_t stack;

	stack = __plan9_thread_spawn != NULL ? 64ULL << 20 : 16ULL << 20;
	l->rlim_cur = l->rlim_max = r == RLIMIT_STACK ? stack :
		r == RLIMIT_NOFILE ? OPEN_MAX : RLIM_INFINITY;	/* as sysconf(_SC_OPEN_MAX) */
	return 0;
}

int
setrlimit(int r, const struct rlimit *l)
{
	(void)r; (void)l;
	return 0;
}

/* Plan 9's file servers tell no space: as much as there is room to count */
#include <sys/statvfs.h>

static void
fakevfs(struct statvfs *s)
{
	memset(s, 0, sizeof *s);
	s->f_bsize = s->f_frsize = 8192;
	s->f_blocks = s->f_bfree = s->f_bavail = 1ULL << 32;
	s->f_files = s->f_ffree = s->f_favail = 1ULL << 32;
	s->f_namemax = 255;
}

int
statvfs(const char *path, struct statvfs *s)
{
	struct stat st;

	if(stat(path, &st) < 0)
		return -1;
	fakevfs(s);
	return 0;
}

int
fstatvfs(int fd, struct statvfs *s)
{
	struct stat st;

	if(fstat(fd, &st) < 0)
		return -1;
	fakevfs(s);
	return 0;
}

#include <signal.h>
#include <stdio.h>

char *
strsignal(int sig)
{
	/* 9space: the names every system gives them */
	static char *name[] = {
		[SIGHUP] = "Hangup", [SIGINT] = "Interrupt", [SIGQUIT] = "Quit",
		[SIGILL] = "Illegal instruction", [SIGABRT] = "Aborted",
		[SIGFPE] = "Floating point exception", [SIGKILL] = "Killed",
		[SIGSEGV] = "Segmentation fault", [SIGPIPE] = "Broken pipe",
		[SIGALRM] = "Alarm clock", [SIGTERM] = "Terminated",
		[SIGUSR1] = "User defined signal 1", [SIGUSR2] = "User defined signal 2",
		[SIGBUS] = "Bus error", [SIGCHLD] = "Child exited", [SIGCONT] = "Continued",
		[SIGSTOP] = "Stopped (signal)", [SIGTSTP] = "Stopped",
		[SIGTTIN] = "Stopped (tty input)", [SIGTTOU] = "Stopped (tty output)",
		[SIGVTALRM] = "Virtual timer expired", [SIGPROF] = "Profiling timer expired",
		[SIGSYS] = "Bad system call", [SIGTRAP] = "Trace/breakpoint trap",
		[SIGWINCH] = "Window changed",
	};
	static char buf[32];

	if(sig > 0 && sig < (int)(sizeof name / sizeof name[0]) && name[sig] != NULL)
		return name[sig];
	snprintf(buf, sizeof buf, "Unknown signal %d", sig);
	return buf;
}

/* 9space: vfork is fork on plan9 (fork copies the address space; safe
 * for spawn+exec, which is all vfork is used for). */
pid_t
vfork(void)
{
	return fork();
}
