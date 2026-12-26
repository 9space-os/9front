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

extern pid_t	_forknowait(void);
extern int	_muxsid;
extern void	_killmuxsid(void);

/*
 * replace the fd with a pipe and start a process to
 * accept calls in.  this is all to make select work.
 */
static int
listenproc(Rock *r, int fd)
{
	char listen[Ctlsize], name[Ctlsize], *net, *p;
	int cfd, nfd, dfd, pfd[2], ack[2], i, n, lpid, fl, cloexec;
	struct stat d;
	Rock *nr;
	void *v;
	static int registered;

	switch(r->stype){
	case SOCK_DGRAM:
		net = "udp";
		break;
	case SOCK_STREAM:
		net = "tcp";
		break;
	case SOCK_RDM:
		net = "il";
		break;
	default:
		errno = EOPNOTSUPP;
		return -1;
	}

	strcpy(listen, r->ctl);
	p = strrchr(listen, '/');
	if(p == 0)
		return -1;
	strcpy(p+1, "listen");

	if(pipe(pfd) < 0)
		return -1;

	/* replace fd with a pipe */
	fl = fcntl(fd, F_GETFL);
	cloexec = fcntl(fd, F_GETFD);
	nfd = dup(fd);
	dup2(pfd[0], fd);
	close(pfd[0]);
	fcntl(fd, F_SETFL, fl);	/* 9space: O_NONBLOCK stays: accept waited */
	fcntl(fd, F_SETFD, cloexec);
	fstat(fd, &d);
	r->inode = d.st_ino;
	r->dev = d.st_dev;
	r->listening = 1;
	__fdsocket(fd);

	/* start listening process */
	r->lowner = getpid();
	switch(lpid = _forknowait()){	/* 9space: wait gave the program this proc for a child of its own */
	case -1:
		close(pfd[1]);
		close(nfd);
		return -1;
	case 0:
		if(_muxsid == -1) {
			_RFORK(RFNOTEG);
			_muxsid = getpgrp();
		} else
			setpgid(_procpid(), _muxsid);
		while(_RENDEZVOUS(r, (void*)_muxsid) == (void*)~0)
			;
		break;
	default:
		while((v = _RENDEZVOUS(r, 0)) == (void*)~0)
			;
		_muxsid = (int)v;
		/* 9space: once: each listen took one of atexit's places, till none was left */
		if(!registered){
			registered = 1;
			atexit(_killmuxsid);
		}
		close(pfd[1]);
		close(nfd);
		r->lpid = lpid;
		return 0;
	}

	/*
	 * 9space: not the program's other descriptors (their peers would never see the
	 * end). When the program closes the socket this proc goes too and
	 * the port is free: a proc of its own reads the pipe, to see its end while
	 * this one waits in listen, and passes on accept's answers.
	 */
	for(i = 0; i < OPEN_MAX; i++)
		if(i != nfd && i != pfd[1])
			close(i);
	if(pipe(ack) < 0)
		_exit(1);
	lpid = _procpid();
	switch(_RFORK(RFPROC|RFFDG|RFNOWAIT)){
	case -1:
		_exit(1);
	case 0:
		close(nfd);
		close(ack[0]);
		while((n = _READ(pfd[1], name, sizeof(name))) > 0)
			if(_WRITE(ack[1], name, n) < 0)
				break;
		snprintf(name, sizeof name, "/proc/%d/ctl", lpid);
		if((cfd = _OPEN(name, 1)) >= 0)
			_WRITE(cfd, "kill", 4);
		_EXITS(0);
	}
	close(ack[1]);

	for(;;){
		cfd = open(listen, O_RDWR);
		if(cfd < 0)
			break;

		dfd = _sock_data(cfd, net, r->domain, r->stype, r->protocol, &nr);
		if(dfd < 0)
			break;

		if(write(pfd[1], nr->ctl, strlen(nr->ctl)) < 0)
			break;
		if(read(ack[0], name, sizeof(name)) <= 0)
			break;

		close(dfd);
	}
	_exit(0);
	return 0;
}

int
listen(int fd, int backlog)
{
	Rock *r;
	int n, cfd;
	char msg[128];
	struct sockaddr_un *lunix;

	r = _sock_findrock(fd, 0);
	if(r == 0){
		_sock_not(fd);
		return -1;
	}

	if(r->listening)	/* 9space: again: the backlog alone */
		return 0;
	if(r->raddr.sa_family != 0){
		errno = EINVAL;
		return -1;
	}

	switch(r->domain){
	case PF_INET:
	case PF_INET6:
		if(r->stype == SOCK_DGRAM){
			errno = EOPNOTSUPP;
			return -1;
		}
		cfd = open(r->ctl, O_RDWR);
		if(cfd < 0){
			errno = EBADF;
			return -1;
		}
		if(r->addr.sa_family == 0)	/* 9space: not bound: any address and port */
			r->addr.sa_family = r->domain;
		strcpy(msg, "announce ");
		_sock_inaddr2string(r, msg + 9, sizeof msg - 9);
		n = write(cfd, msg, strlen(msg));
		if(n < 0){
			_syserrno();
			if(errno == EPLAN9)
				errno = EOPNOTSUPP;
			close(cfd);
			return -1;
		}
		close(cfd);

		return listenproc(r, fd);
	case PF_UNIX:
		if(r->other < 0){
			errno = EGREG;
			return -1;
		}
		lunix = (struct sockaddr_un*)&r->addr;
		/* 9space: named by bind, as a relative path is meant */
		if(r->srv[0] == 0)
			_sock_srvname(r->srv, lunix->sun_path);
		if(_sock_srv(r->srv, r->other, &r->srvfd) < 0){
			r->other = -1;
			return -1;
		}
		r->other = -1;
		r->listening = 1;
		return 0;
	default:
		errno = EAFNOSUPPORT;
		return -1;
	}
}
