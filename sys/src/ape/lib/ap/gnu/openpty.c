/*
 * 9space: openpty, login_tty and forkpty (4.3BSD's; glibc's <pty.h> and
 * <utmp.h>) on ptyfs: gnuext.c's posix_openpt, libbsd's ptsname and ioctl
 */
#define _POSIX_SOURCE
#define _BSD_EXTENSION
#include <sys/types.h>
#include <sys/ioctl.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <termios.h>
#include <pty.h>
#include <utmp.h>

int
openpty(int *master, int *slave, char *name, const struct termios *t, const struct winsize *w)
{
	char *p;
	int m, s, e;

	if((m = posix_openpt(O_RDWR)) < 0)
		return -1;
	if((p = ptsname(m)) == NULL || (s = open(p, O_RDWR)) < 0){
		e = errno;
		close(m);
		errno = e;
		return -1;
	}
	if(name != NULL)
		strcpy(name, p);
	if(t != NULL)
		tcsetattr(s, TCSANOW, t);
	if(w != NULL)
		ioctl(s, TIOCSWINSZ, w);
	*master = m;
	*slave = s;
	return 0;
}

/* the slave becomes the session's terminal */
int
login_tty(int fd)
{
	int i;

	setsid();
	if(ioctl(fd, TIOCSCTTY, 0) < 0)
		return -1;
	for(i = 0; i < 3; i++)
		if(fd != i)
			dup2(fd, i);
	if(fd > 2)
		close(fd);
	return 0;
}

pid_t
forkpty(int *master, char *name, const struct termios *t, const struct winsize *w)
{
	int m, s;
	pid_t pid;

	if(openpty(&m, &s, name, t, w) < 0)
		return -1;
	switch(pid = fork()){
	case -1:
		close(m);
		close(s);
		return -1;
	case 0:
		close(m);
		if(login_tty(s) < 0)
			_exit(1);
		return 0;
	}
	close(s);
	*master = m;
	return pid;
}
