/* posix */
#include <sys/types.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

/* bsd extensions */
#include <sys/uio.h>
#include <sys/socket.h>

#include "priv.h"

/* 9space: with the address (dgram.c); it was send's connected socket only, and recvfrom gave the socket's own */
int
sendto(int fd, void *a, int n, int flags,
	void *to, int tolen)
{
	return _sock_send(fd, a, n, flags, tolen > 0 ? to : 0);
}

int
recvfrom(int fd, void *a, int n, int flags,
	void *from, int *fromlen)
{
	struct sockaddr sa;
	int t;

	n = _sock_recv(fd, a, n, flags, &sa, &t);
	if(n >= 0)
		_sock_addrout(&sa, from, fromlen);
	return n;
}
