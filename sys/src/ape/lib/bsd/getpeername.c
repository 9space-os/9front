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
getpeername(int fd, void *addr, int *alen)	/* GCC port: types as in the prototype, kencc ignored the difference */
{
	Rock *r;
	int olen, len;
	struct sockaddr_un *runix;

	r = _sock_findrock(fd, 0);
	if(r == 0){
		_sock_not(fd);
		return -1;
	}

	if(r->raddr.sa_family == 0 && (r->domain != PF_UNIX || r->other >= 0 || r->listening)){	/* 9space */
		errno = ENOTCONN;
		return -1;
	}

	switch(r->domain){
	case PF_INET:
		len = sizeof(struct sockaddr_in);
		break;
	case PF_INET6:
		len = sizeof(struct sockaddr_in6);
		break;
	case PF_UNIX:
		r->raddr.sa_family = PF_UNIX;	/* 9space: socketpair's has no name */
		runix = (struct sockaddr_un*)&r->raddr;
		len = &runix->sun_path[strlen(runix->sun_path)] - (char*)runix;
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
		memmove(addr, &r->raddr, len);

	return 0;
}
