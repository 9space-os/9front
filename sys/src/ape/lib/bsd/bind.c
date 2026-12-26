/* posix */
#include <sys/types.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <fcntl.h>
#include <string.h>
#include <errno.h>
#include <sys/stat.h>
#include <signal.h>

/* socket extensions */
#include <sys/uio.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/un.h>

/* plan 9 */
#include "lib.h"
#include "sys9.h"

#include "priv.h"

/*
 * 9space: the socket's name as a file, empty, as programs expect after bind
 * (chmod, stat, unlink); the socket itself is srv, in /srv. A name whose
 * socket has a listener is in use; one left by a program that is gone is not, so
 * that a program starts again without removing it, as before there was a file.
 * Where no file can be made the socket works without one.
 */
static int
sockfile(char *path, char *srv)
{
	int fd;

	if(path[0] == 0 || strncmp(path, "/srv/", 5) == 0)
		return 0;
	fd = open(path, O_WRONLY|O_CREAT|O_EXCL, 0777);
	if(fd >= 0){
		close(fd);
		return 0;
	}
	if(errno == EEXIST && access(srv, F_OK) == 0){
		errno = EADDRINUSE;
		return -1;
	}
	return 0;
}

int
bind(int fd, void *a, int alen)
{
	int n, len, cfd;
	struct sockaddr *sa;
	Rock *r;
	char msg[128];

	/* assign the address */
	r = _sock_findrock(fd, 0);
	if(r == 0){
		_sock_not(fd);
		return -1;
	}
	sa = (struct sockaddr*)a;
	if(sa->sa_family != r->domain){
		errno = EAFNOSUPPORT;
		return -1;
	}
	if(alen > sizeof(r->addr)){
		errno = ENAMETOOLONG;
		return -1;
	}
	memmove(&r->addr, a, alen);

	/* the rest is IP sepecific */
	if (r->domain != PF_INET && r->domain != PF_INET6){
		if(r->domain == PF_UNIX){
			if(((struct sockaddr_un*)&r->addr)->sun_path[0] == 0){	/* 9space: no name: Plan 9 has no abstract ones */
				errno = EINVAL;
				return -1;
			}
			_sock_srvname(r->srv, ((struct sockaddr_un*)&r->addr)->sun_path);
			if(sockfile(((struct sockaddr_un*)&r->addr)->sun_path, r->srv) < 0){
				r->srv[0] = 0;
				return -1;
			}
		}
		return 0;
	}

	if(r->stype == SOCK_DGRAM){	/* 9space: datagrams come from now on */
		if(r->hdr || r->raddr.sa_family != 0){
			errno = EINVAL;
			return -1;
		}
		if(_sock_udpopen(r) < 0)
			return -1;
		_sock_inlocal(r);
		return 0;
	}

	cfd = open(r->ctl, O_RDWR);
	if(cfd < 0){
		errno = EBADF;
		return -1;
	}

	strcpy(msg, "bind ");
	_sock_inaddr2string(r, msg + 5, sizeof msg - 5);

	n = write(cfd, msg, strlen(msg));
	if(n < 0){
		_syserrno();
		if(errno == EPLAN9)
			errno = EOPNOTSUPP;
		close(cfd);
		return -1;
	}

	close(cfd);

	_sock_inlocal(r);
	return 0;
}


