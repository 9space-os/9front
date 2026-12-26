/* posix */
#include <sys/types.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <errno.h>

/* bsd extensions */
#include <sys/uio.h>
#include <sys/socket.h>

#include "priv.h"

/*
 * 9space: a connection's end for the peer (tcp(3)'s shutdown, a pipe's
 * dup(3) shutdown), 2: for reads here too (close). It closed the descriptor for
 * 2 and did nothing else. A socket that is not connected: ENOTCONN.
 */
int
shutdown(int fd, int how)
{
	extern int _fdctl(int, char*);
	Rock *r;
	char *cmd;
	int cfd, n;

	if(how < 0 || how > 2){
		errno = EINVAL;
		return -1;
	}
	if((r = _sock_findrock(fd, 0)) == 0){
		_sock_not(fd);
		return -1;
	}
	if(r->listening){	/* accept ends */
		if(how != 1)
			_fdctl(fd, "shutdown");
		return 0;
	}
	if(r->domain == PF_UNIX){
		if(how != 0)
			_fdctl(fd, "shutdown");	/* 9front's kernel has none */
		return 0;
	}
	if(r->raddr.sa_family == 0){
		errno = ENOTCONN;
		return -1;
	}
	if(how == 0)
		return 0;
	if(r->stype == SOCK_DGRAM){
		if(how == 1)
			return 0;
		cmd = "hangup";
	}else
		cmd = how == 1 ? "shutdown" : "close";
	if((cfd = open(r->ctl, O_RDWR)) < 0)
		return 0;
	n = write(cfd, cmd, strlen(cmd));
	close(cfd);
	if(n < 0 && how == 1)	/* 9front's kernel: no half close */
		return 0;
	return n < 0 ? -1 : 0;
}
