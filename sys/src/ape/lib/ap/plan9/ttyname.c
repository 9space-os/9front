#include <unistd.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>

extern int _ptynum(int, int*);	/* tcgetattr.c */

/* 9space: a pty's slave by its name (ptsname's), the console else; before, /fd/n whatever fd was */
int
ttyname_r(int fd, char *buf, size_t len)
{
	char s[32];
	int n;

	if((n = _ptynum(fd, 0)) >= 0)
		snprintf(s, sizeof s, "/dev/ptty%d", n);
	else if(isatty(fd))
		strcpy(s, "/dev/cons");
	else
		return errno;
	if(strlen(s) >= len)
		return ERANGE;
	strcpy(buf, s);
	return 0;
}

char *
ttyname(int fd)
{
	static char buf[32];
	int e;

	if((e = ttyname_r(fd, buf, sizeof buf)) != 0){
		errno = e;
		return 0;
	}
	return buf;
}
