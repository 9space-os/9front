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

#include <lock.h>
#include "priv.h"

extern int _procpid(void);	/* libap's getpid.c */

int
connect(int fd, void *a, int alen)
{
	Rock *r;
	int n, cfd, nfd, e;
	char msg[8+256+1], file[8+256+1];
	struct sockaddr *sa;
	struct sockaddr_un *runix;
	static int vers;
	static Lock verslock;

	r = _sock_findrock(fd, 0);
	if(r == 0){
		_sock_not(fd);
		return -1;
	}
	sa = (struct sockaddr*)a;
	if(sa->sa_family == AF_UNSPEC && r->hdr){	/* 9space: no peer any more */
		memset(&r->raddr, 0, sizeof r->raddr);
		return 0;
	}
	if(r->raddr.sa_family != 0 && !r->hdr){
		errno = EISCONN;
		return -1;
	}
	if(sa->sa_family != r->domain){
		errno = EAFNOSUPPORT;
		return -1;
	}
	if(alen > sizeof(r->raddr)){
		errno = ENAMETOOLONG;
		return -1;
	}
	memmove(&r->raddr, a, alen);

	switch(r->domain){
	case PF_INET:
	case PF_INET6:
		if(r->hdr)	/* 9space: bound UDP: its peer from now on (dgram.c) */
			return 0;
		/* set up a tcp or udp connection */
		cfd = open(r->ctl, O_RDWR);
		if(cfd < 0){
			r->raddr.sa_family = 0;
			return -1;
		}
		if(_sock_inport(&r->addr) > 0) {
			snprintf(msg, sizeof msg, "connect %s!%d%s %d",
				inet_ntop(sa->sa_family, _sock_inip(sa), file, sizeof(file)),
				_sock_inport(sa),
				r->reserved ? "!r" : "",
				_sock_inport(&r->addr));
		} else {
			snprintf(msg, sizeof msg, "connect %s!%d%s",
				inet_ntop(sa->sa_family, _sock_inip(sa), file, sizeof(file)),
				_sock_inport(sa),
				r->reserved ? "!r" : "");
		}
		n = write(cfd, msg, strlen(msg));
		e = errno;
		close(cfd);
		errno = e;
		if(n < 0)
			r->raddr.sa_family = 0;	/* 9space: not connected */
		return (n < 0) ? -1 : 0;
	case PF_UNIX:
		/* null terminate the address */
		if(alen == sizeof(r->raddr))
			alen--;
		*(((char*)&r->raddr)+alen) = 0;

		if(r->other < 0){
			errno = EGREG;
			goto Fail;
		}

		/* put far end of our pipe in /srv */
		memset(msg, 0, Connname);
		lock(&verslock);
		n = vers++;
		unlock(&verslock);
		snprintf(msg, Connname, "UD.%d.%d", _procpid(), n);
		_sock_srvtmp(file, msg);
		if(_sock_srv(file, r->other, NULL) < 0){
			r->other = -1;
			goto Fail;
		}
		r->other = -1;

		/*
		 * tell server the /srv file to open. 9space: that is all, as elsewhere: a
		 * connection waits in the listener's queue (here its pipe) and takes
		 * data meanwhile. Before, connect waited for the server's answer: one
		 * that is its own server never got it, nor did one with O_NONBLOCK.
		 * accept removes the entry.
		 */
		runix = (struct sockaddr_un*)&r->raddr;
		_sock_srvname(file, runix->sun_path);
		nfd = _sock_open(file, O_RDWR);
		if(nfd < 0){
			if(errno == ENOENT && access(runix->sun_path, F_OK) == 0)
				errno = ECONNREFUSED;	/* a socket without its listener */
			e = errno;
			_sock_unconn(msg);
			errno = e;
			goto Fail;
		}
		while((n = write(nfd, msg, Connname)) < 0 && errno == EINTR)
			;
		if(n < 0){
			close(nfd);
			_sock_unconn(msg);
			errno = ECONNREFUSED;
			goto Fail;
		}
		close(nfd);
		strcpy(r->conn, msg);
		return 0;
	default:
		errno = EAFNOSUPPORT;
		return -1;
	}

Fail:	/* 9space: not connected */
	r->raddr.sa_family = 0;
	return -1;
}
