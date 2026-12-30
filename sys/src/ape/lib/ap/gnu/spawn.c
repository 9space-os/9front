/*
 * posix_spawn (POSIX), over fork and exec. The child writes the error of an
 * action or of the exec into a pipe that the exec closes: the caller gets it
 * as posix_spawn's result, and no process is left to wait for.
 */
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <spawn.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

extern char **environ;

enum { Aclose, Adup2, Aopen, Achdir, Afchdir };

typedef struct Action Action;
struct Action {
	Action	*next;
	int	op;
	int	fd;
	int	from;	/* Adup2 */
	int	oflag;
	mode_t	mode;
	char	path[];
};

#define Flags	(POSIX_SPAWN_RESETIDS|POSIX_SPAWN_SETPGROUP|POSIX_SPAWN_SETSIGDEF|\
	POSIX_SPAWN_SETSIGMASK|POSIX_SPAWN_USEVFORK|POSIX_SPAWN_SETSID)

/* one action in the child; *ep, the pipe, makes room for a descriptor it has */
static int
act(Action *a, int *ep)
{
	int f, n;

	if(a->op == Adup2 && a->from == *ep){
		errno = EBADF;	/* the caller cannot mean ours */
		return -1;
	}
	if(a->op != Achdir && a->op != Afchdir && a->fd == *ep){
		n = fcntl(*ep, F_DUPFD, *ep+1);
		if(n < 0 || fcntl(n, F_SETFD, FD_CLOEXEC) < 0)
			return -1;
		close(*ep);
		*ep = n;
	}
	switch(a->op){
	case Aclose:
		close(a->fd);	/* a closed one is no error */
		return 0;
	case Adup2:
		if(a->from == a->fd){	/* the program gets it (POSIX.1-2024) */
			f = fcntl(a->fd, F_GETFD);
			return f < 0 ? -1 : fcntl(a->fd, F_SETFD, f & ~FD_CLOEXEC);
		}
		return dup2(a->from, a->fd) < 0 ? -1 : 0;
	case Aopen:
		close(a->fd);
		f = open(a->path, a->oflag, a->mode);
		if(f < 0)
			return -1;
		if(f != a->fd){
			if(dup2(f, a->fd) < 0)
				return -1;
			close(f);
			if(a->oflag & O_CLOEXEC)
				return fcntl(a->fd, F_SETFD, FD_CLOEXEC);
		}
		return 0;
	case Achdir:
		return chdir(a->path);
	case Afchdir:
		return fchdir(a->fd);
	}
	errno = EINVAL;
	return -1;
}

static int
attributes(const posix_spawnattr_t *t)
{
	struct sigaction sa;
	sigset_t mask;
	int i;

	if(t->__flags & POSIX_SPAWN_SETSIGDEF)
		for(i = 1; i <= SIGWINCH; i++)	/* the last */
			if(sigismember(&t->__def, i) == 1){
				memset(&sa, 0, sizeof sa);
				sa.sa_handler = SIG_DFL;
				sigaction(i, &sa, NULL);	/* not for SIGKILL, SIGSTOP */
			}
	if((t->__flags & POSIX_SPAWN_SETSID) && setsid() < 0)
		return -1;
	if((t->__flags & POSIX_SPAWN_SETPGROUP) && setpgid(0, t->__pgrp) < 0)
		return -1;
	if((t->__flags & POSIX_SPAWN_RESETIDS) && (setgid(getgid()) < 0 || setuid(getuid()) < 0))
		return -1;
	if(t->__flags & POSIX_SPAWN_SETSIGMASK){
		mask = t->__mask;
		return sigprocmask(SIG_SETMASK, &mask, NULL);
	}
	return 0;
}

static int
spawn(pid_t *pidp, const char *name, const posix_spawn_file_actions_t *fa,
	const posix_spawnattr_t *t, char *const argv[], char *const envp[], int search)
{
	int p[2], e, n, st, olderrno;
	Action *a;
	pid_t pid;

	olderrno = errno;
	if(pipe(p) < 0){
		e = errno;
		errno = olderrno;
		return e;
	}
	fcntl(p[0], F_SETFD, FD_CLOEXEC);
	fcntl(p[1], F_SETFD, FD_CLOEXEC);
	pid = fork();
	if(pid < 0){
		e = errno;
		close(p[0]);
		close(p[1]);
		errno = olderrno;
		return e;
	}
	if(pid == 0){
		close(p[0]);
		if(t != NULL && attributes(t) < 0)
			goto Err;
		for(a = fa != NULL ? fa->__first : NULL; a != NULL; a = a->next)
			if(act(a, &p[1]) < 0)
				goto Err;
		if(envp == NULL)
			envp = environ;
		if(search){
			environ = (char**)envp;
			execvp(name, (const char**)argv);
		}else
			execve(name, (const char**)argv, (const char**)envp);
	Err:
		e = errno != 0 ? errno : EINVAL;
		write(p[1], &e, sizeof e);
		_exit(127);
	}
	close(p[1]);
	while((n = read(p[0], &e, sizeof e)) < 0 && errno == EINTR)
		;
	close(p[0]);
	if(n == sizeof e){
		while(waitpid(pid, &st, 0) < 0 && errno == EINTR)
			;
	}else{
		e = 0;
		if(pidp != NULL)
			*pidp = pid;
	}
	errno = olderrno;
	return e;
}

int
posix_spawn(pid_t *pidp, const char *name, const posix_spawn_file_actions_t *fa,
	const posix_spawnattr_t *t, char *const argv[], char *const envp[])
{
	return spawn(pidp, name, fa, t, argv, envp, 0);
}

int
posix_spawnp(pid_t *pidp, const char *name, const posix_spawn_file_actions_t *fa,
	const posix_spawnattr_t *t, char *const argv[], char *const envp[])
{
	return spawn(pidp, name, fa, t, argv, envp, 1);	/* execvp's search */
}

int
posix_spawnattr_init(posix_spawnattr_t *t)
{
	memset(t, 0, sizeof *t);
	return 0;
}

int
posix_spawnattr_destroy(posix_spawnattr_t *t)
{
	(void)t;
	return 0;
}

int
posix_spawnattr_setflags(posix_spawnattr_t *t, short f)
{
	if(f & ~Flags)
		return EINVAL;
	t->__flags = f;
	return 0;
}

int
posix_spawnattr_getflags(const posix_spawnattr_t *t, short *f)
{
	*f = t->__flags;
	return 0;
}

int
posix_spawnattr_setpgroup(posix_spawnattr_t *t, pid_t g)
{
	t->__pgrp = g;
	return 0;
}

int
posix_spawnattr_getpgroup(const posix_spawnattr_t *t, pid_t *g)
{
	*g = t->__pgrp;
	return 0;
}

int
posix_spawnattr_setsigmask(posix_spawnattr_t *t, const sigset_t *s)
{
	t->__mask = *s;
	return 0;
}

int
posix_spawnattr_getsigmask(const posix_spawnattr_t *t, sigset_t *s)
{
	*s = t->__mask;
	return 0;
}

int
posix_spawnattr_setsigdefault(posix_spawnattr_t *t, const sigset_t *s)
{
	t->__def = *s;
	return 0;
}

int
posix_spawnattr_getsigdefault(const posix_spawnattr_t *t, sigset_t *s)
{
	*s = t->__def;
	return 0;
}

int
posix_spawn_file_actions_init(posix_spawn_file_actions_t *fa)
{
	memset(fa, 0, sizeof *fa);
	return 0;
}

int
posix_spawn_file_actions_destroy(posix_spawn_file_actions_t *fa)
{
	Action *a, *next;

	for(a = fa->__first; a != NULL; a = next){
		next = a->next;
		free(a);
	}
	fa->__first = fa->__last = NULL;
	return 0;
}

static int
add(posix_spawn_file_actions_t *fa, int op, int fd, int from, const char *path, int oflag, mode_t mode)
{
	Action *a;

	if(fd < 0 || from < 0)
		return EBADF;
	a = malloc(sizeof *a + strlen(path)+1);
	if(a == NULL)
		return ENOMEM;
	a->next = NULL;
	a->op = op;
	a->fd = fd;
	a->from = from;
	a->oflag = oflag;
	a->mode = mode;
	strcpy(a->path, path);
	if(fa->__last != NULL)
		((Action*)fa->__last)->next = a;
	else
		fa->__first = a;
	fa->__last = a;
	return 0;
}

int
posix_spawn_file_actions_addopen(posix_spawn_file_actions_t *fa, int fd, const char *path, int oflag, mode_t mode)
{
	return add(fa, Aopen, fd, 0, path, oflag, mode);
}

int
posix_spawn_file_actions_addclose(posix_spawn_file_actions_t *fa, int fd)
{
	return add(fa, Aclose, fd, 0, "", 0, 0);
}

int
posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t *fa, int from, int fd)
{
	return add(fa, Adup2, fd, from, "", 0, 0);
}

int
posix_spawn_file_actions_addchdir(posix_spawn_file_actions_t *fa, const char *path)
{
	return add(fa, Achdir, 0, 0, path, 0, 0);
}

int
posix_spawn_file_actions_addfchdir(posix_spawn_file_actions_t *fa, int fd)
{
	return add(fa, Afchdir, fd, 0, "", 0, 0);
}

int
posix_spawn_file_actions_addchdir_np(posix_spawn_file_actions_t *fa, const char *path)
{
	return posix_spawn_file_actions_addchdir(fa, path);
}

int
posix_spawn_file_actions_addfchdir_np(posix_spawn_file_actions_t *fa, int fd)
{
	return posix_spawn_file_actions_addfchdir(fa, fd);
}
