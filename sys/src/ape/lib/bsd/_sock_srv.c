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
	 * does (ORCLOSE on a descriptor kept open, not the programs it
	 * execs: OCEXEC), as a listening socket's file names a live listener
	 * (a Wayland server's was left after it exited)
	 */
	sfd = _CREATE(file, OWRITE|ORCLOSE|OCEXEC, 0666);
	if(sfd < 0){
		_syserrno();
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
	 * a listener keeps it (the entry goes with the process); connect's
	 * one-time entry the caller closes once the server opened it (one
	 * descriptor leaked at each connect, APE's close cannot see it)
	 */
	if(sfdp != NULL)
		*sfdp = sfd;
	return 0;
}
