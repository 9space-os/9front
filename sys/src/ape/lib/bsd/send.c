/* posix */
#include <sys/types.h>
#include <unistd.h>
#include <errno.h>

/* bsd extensions */
#include <sys/uio.h>
#include <sys/socket.h>

#include "priv.h"

/* 9space: the flags, datagrams: dgram.c */
int
send(int fd, void *a, int n, int flags)	/* GCC port: types as in the prototype, kencc ignored the difference */
{
	return _sock_send(fd, a, n, flags, 0);
}

int
recv(int fd, void *a, int n, int flags)	/* GCC port: types as in the prototype, kencc ignored the difference */
{
	int t;

	return _sock_recv(fd, a, n, flags, 0, &t);
}
