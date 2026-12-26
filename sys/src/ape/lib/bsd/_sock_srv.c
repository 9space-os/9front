/* posix */
#include <sys/types.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <errno.h>

/* socket extensions */
#include <sys/uio.h>
#include <sys/socket.h>

#include "priv.h"
#include "lib.h"
#include "sys9.h"

/* a one-time entry's file in /srv: connect's, whose name accept reads */
void
_sock_srvtmp(char *file, char *name)
{
	snprintf(file, Srvname, "/srv/%s", name);
}

/*
 * 9space: the file in /srv of the socket path (file has Srvname bytes): its
 * last element, and before it a hash of the whole path, absolute and clean.
 * With the last element alone the sockets of all programs that name theirs
 * alike were one (dune's _build/.rpc/dune in each directory): the second
 * took the first one's entry away.
 */
void
_sock_srvname(char *file, char *path)
{
	char buf[1024], *p, *q, *e;
	unsigned long long h;

	buf[0] = 0;
	if(path[0] != '/' && getcwd(buf, sizeof buf - 1) == NULL)
		buf[0] = 0;
	p = buf + strlen(buf);
	while(*path){
		while(*path == '/')
			path++;
		e = path;
		while(*e && *e != '/')
			e++;
		if(e-path == 2 && path[0] == '.' && path[1] == '.'){
			while(p > buf && *--p != '/')
				;
		}else if(e > path && !(e-path == 1 && path[0] == '.')){
			if(p + 1 + (e-path) >= buf + sizeof buf)
				break;
			*p++ = '/';
			memmove(p, path, e-path);
			p += e-path;
		}
		path = e;
	}
	*p = 0;

	h = 0xcbf29ce484222325ULL;	/* FNV-1a */
	for(q = buf; *q; q++)
		h = (h ^ (unsigned char)*q) * 0x100000001b3ULL;
	q = strrchr(buf, '/');
	snprintf(file, Srvname, "/srv/UD.%016llx.%.64s", h, q != NULL ? q+1 : "");
}

/* 9space: the entry of a connection nobody accepts */
void
_sock_unconn(char *name)
{
	char file[Srvname];

	_sock_srvtmp(file, name);
	_REMOVE(file);
}

/* 9space: the listener's entry in /srv goes (ORCLOSE; another process may have it too: with the last) */
void
_sock_srvdone(Rock *r)
{
	int fd;

	if((fd = r->srvfd) < 0)
		return;
	r->srvfd = -1;
	_CLOSE(fd);
}

/* fd as file, a name in /srv */
int
_sock_srv(char *file, int fd, int *sfdp)
{
	int sfd;
	char msg[16];

	/* remove any previous instance */
	unlink(file);

	/*
	 * put the fd in /srv; 9front-ng: the entry stays while this process
	 * does (ORCLOSE on a descriptor kept open; the programs it
	 * execs have it if they get the listener: sockexec), as a listening socket's file names a live listener
	 * (a Wayland server's was left after it exited)
	 */
	sfd = _CREATE(file, OWRITE|OCEXEC|(sfdp != NULL ? ORCLOSE : 0), 0666);
	if(sfd < 0){
		_syserrno();
		if(errno == EINTR)	/* 9space */
			return _sock_srv(file, fd, sfdp);
		close(fd);
		return -1;
	}
	snprintf(msg, sizeof msg, "%d", fd);
	if(_WRITE(sfd, msg, strlen(msg)) < 0){
		_syserrno();
		_CLOSE(sfd);
		close(fd);
		return -1;
	}
	close(fd);
	/*
	 * 9space: the listener keeps it (Rock.srvfd) till it is closed. A connection's
	 * (sfdp nil) stays till accept removes it, or the listener that goes
	 * (sockclose): the client may have written and gone by then
	 */
	if(sfdp != NULL)
		*sfdp = sfd;
	else
		_CLOSE(sfd);
	return 0;
}

/* 9space: priv.h */
int
_sock_open(char *file, int mode)
{
	int fd;

	while((fd = open(file, mode)) < 0 && errno == EINTR)
		;
	return fd;
}

int
_sock_read(int fd, void *v, int n)
{
	char *p;
	int m, r;

	p = v;
	for(m = 0; m < n; m += r)
		if((r = read(fd, p+m, n-m)) < 0){
			if(errno != EINTR)
				return -1;
			r = 0;
		}else if(r == 0)
			break;
	return m;
}
