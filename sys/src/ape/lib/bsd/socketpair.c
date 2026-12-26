/* posix */
#include <sys/types.h>
#include <unistd.h>
#include <stdlib.h>
#include <errno.h>
#include <fcntl.h>

/* bsd extensions */
#include <sys/uio.h>
#include <sys/socket.h>

#include "priv.h"

int
socketpair(int domain, int type, int protocol, int *sv)
{
	Rock *r;
	int i, flags;

	flags = type & (SOCK_CLOEXEC|SOCK_NONBLOCK);	/* 9space */
	type &= ~(SOCK_CLOEXEC|SOCK_NONBLOCK);
	switch(domain){
	case PF_UNIX:
		if(pipe(sv) < 0)
			return -1;
		/*
		 * 9space: rocks for both ends, as socket's: recvmsg keeps the
		 * rest of a message read in part there (r->rest); without one
		 * the rest was taken for the next message's header
		 */
		for(i = 0; i < 2; i++)
			if((r = _sock_newrock(sv[i])) != NULL){
				r->domain = domain;
				r->stype = type;
				r->protocol = protocol;
			}
		for(i = 0; i < 2; i++){
			if(flags & SOCK_CLOEXEC)
				fcntl(sv[i], F_SETFD, FD_CLOEXEC);
			if(flags & SOCK_NONBLOCK)
				fcntl(sv[i], F_SETFL, fcntl(sv[i], F_GETFL) | O_NONBLOCK);
		}
		return 0;
	default:
		errno = EOPNOTSUPP;
		return -1;
	}
}
