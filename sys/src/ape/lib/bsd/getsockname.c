/* posix */
#include <sys/types.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <fcntl.h>
#include <string.h>
#include <errno.h>

/* bsd extensions */
#include <sys/uio.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/un.h>

#include "priv.h"

int
getsockname(int fd, void *addr, int *alen)	/* GCC port: types as in the prototype, kencc ignored the difference */
{
	Rock *r;
	int len, olen;
	struct sockaddr_un *lunix;

	r = _sock_findrock(fd, 0);
	if(r == 0){
		_sock_not(fd);
		return -1;
	}

	len = 0;
	switch(r->domain){
	case PF_INET:
	case PF_INET6:
		len = _sock_inlocal(r);
		break;
	case PF_UNIX:
		r->addr.sa_family = PF_UNIX;	/* 9space: before bind too */
		lunix = (struct sockaddr_un*)&r->addr;
		len = &lunix->sun_path[strlen(lunix->sun_path)] - (char*)lunix;
		break;
	default:
		errno = EAFNOSUPPORT;
		return -1;
	}

	if(alen != 0){
		olen = *alen;
		*alen = len;
		if(olen < len)
			len = olen;
	}
	if(addr != 0 && len > 0)
		memmove(addr, &r->addr, len);

	return 0;
}
