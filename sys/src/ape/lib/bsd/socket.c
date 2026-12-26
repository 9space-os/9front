/* posix */
#include <sys/types.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <errno.h>
#include <string.h>
#include <fcntl.h>
#include <sys/stat.h>

/* bsd extensions */
#include <sys/uio.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <sys/un.h>

#include "lib.h"
#include "sys9.h"
#include "priv.h"

#include <lock.h>

static Lock _sock_lock;
static Rock *_sock_rock;

/*
 * 9space: a program that execs another passes on what it knows of the sockets that stay
 * open (listen and accept in the child of a server, as POSIX): $_sockinfo, a
 * line of hexadecimal digits per Rock; libap's execve calls sockexec.
 */
extern void (*_sockexec)(void);
extern int (*_sockclose)(int);	/* libap's close.c */
extern void (*_sockclosed)(int);
extern int __fdissocket(int);
extern int _fdctl(int, char*);	/* libap's execve.c */
static int sockclose(int);
static void sockclosed(int);
static void sockexit(void);
extern void (*_sockexit)(void);	/* libap's _exit.c */
extern int _rawread(int, void*, size_t, int);	/* libap's read.c */
extern int __issocket(int);	/* libap: open, a socket, not closed at the exec */

static void
sockexec(void)
{
	static char hex[] = "0123456789abcdef";
	char buf[2*sizeof(Rock)+1];
	unsigned char *p;
	Rock *r;
	int f, i, fd;

	f = -1;
	for(fd = 0; fd < OPEN_MAX; fd++){
		if(!__issocket(fd) || (r = _sock_findrock(fd, 0)) == 0)
			continue;
		if(f < 0 && (f = _CREATE("/env/_sockinfo", OWRITE|OCEXEC, 0666)) < 0)
			return;
		if(r->srvfd >= 0)	/* the entry in /srv stays with the listener */
			_fdctl(r->srvfd, "nocloexec");
		p = (unsigned char*)r;
		for(i = 0; i < sizeof(Rock); i++){
			buf[2*i] = hex[p[i]>>4];
			buf[2*i+1] = hex[p[i]&15];
		}
		buf[2*sizeof(Rock)] = '\n';
		_WRITE(f, buf, sizeof buf);
	}
	if(f >= 0)
		_CLOSE(f);
	else
		_REMOVE("/env/_sockinfo");
}

static int
hexval(int c)
{
	return c >= 'a' ? c-'a'+10 : c-'0';
}

/* with _sock_lock: the sockets this program was started with, once */
static void
sockinherit(void)
{
	static int done;
	char buf[2*sizeof(Rock)+1];
	unsigned char *p;
	Rock *r;
	int f, i;

	if(done)
		return;
	done = 1;
	if((f = _OPEN("/env/_sockinfo", OREAD|OCEXEC)) < 0)
		return;
	/* another program's Rock (its size) ends no line here */
	while(_READ(f, buf, sizeof buf) == sizeof buf && buf[sizeof buf-1] == '\n'){
		if((r = malloc(sizeof(Rock))) == 0)
			break;
		p = (unsigned char*)r;
		for(i = 0; i < sizeof(Rock); i++)
			p[i] = hexval(buf[2*i])<<4 | hexval(buf[2*i+1]);
		if(r->srvfd >= 0)	/* ours too now (sockexec) */
			_fdctl(r->srvfd, "cloexec");
		r->conn[0] = 0;
		r->next = _sock_rock;
		_sock_rock = r;
		if(r->stype == SOCK_DGRAM && r->domain != PF_UNIX)
			_sock_dgram(-1);
	}
	_CLOSE(f);
	_sockexec = sockexec;
	_sockclose = sockclose;
	_sockclosed = sockclosed;
	_sockexit = sockexit;
}

/*
 * 9space: fd, a socket, for another process (sendmsg); 0: not a socket
 */
int
_sock_export(int fd, Rockmsg *m)
{
	Rock *r;

	if(!__fdissocket(fd) || (r = _sock_findrock(fd, 0)) == 0)
		return 0;
	memset(m, 0, sizeof *m);
	m->domain = r->domain;
	m->stype = r->stype;
	m->protocol = r->protocol;
	m->reserved = r->reserved;
	m->hdr = r->hdr;
	m->listening = r->listening;
	m->rest = r->rest;
	m->addr = r->addr;
	m->raddr = r->raddr;
	strcpy(m->ctl, r->ctl);
	strcpy(m->srv, r->srv);
	return 1;
}

/* fd came with m: the peer's word, so its file names only where a socket has them */
void
_sock_import(int fd, Rockmsg *m)
{
	Rock *r;

	m->ctl[Ctlsize-1] = 0;
	m->srv[Srvname-1] = 0;
	if(m->domain != PF_UNIX && m->domain != PF_INET && m->domain != PF_INET6)
		return;
	if(strstr(m->ctl, "..") != NULL || (m->ctl[0] != 0 && strncmp(m->ctl, "/net/", 5) != 0))
		return;
	if(m->srv[0] != 0 && (strncmp(m->srv, "/srv/UD.", 8) != 0 || strchr(m->srv+5, '/') != NULL))
		return;
	if((r = _sock_newrock(fd)) == 0)
		return;
	r->domain = m->domain;
	r->stype = m->stype;
	r->protocol = m->protocol;
	r->reserved = m->reserved;
	r->hdr = m->hdr;
	r->listening = m->listening;
	r->rest = m->rest > 0 ? m->rest : 0;
	r->addr = m->addr;
	r->raddr = m->raddr;
	strcpy(r->ctl, m->ctl);
	strcpy(r->srv, m->srv);
	if(r->stype == SOCK_DGRAM && r->domain != PF_UNIX)
		_sock_dgram(fd);
}

/*
 * 9space: the program ends (_exit): its sockets as if closed; clients in a
 * listener's queue waited for an answer for ever. Not while another
 * thread, gone by now, had the lock.
 */
static void
sockexit(void)
{
	Rock *r;
	int fd;

	if(_sock_lock.val != 0)
		return;
	/* those from before an exec, not used yet: known now */
	for(fd = 0; fd < OPEN_MAX && _sock_rock == 0; fd++)
		if(__fdissocket(fd)){
			_sock_findrock(fd, 0);
			break;
		}
	for(r = _sock_rock; r; r = r->next)
		if(r->srvfd >= 0 || r->conn[0])
			break;
	if(r == 0)
		return;
	for(fd = 0; fd < OPEN_MAX; fd++)
		if(__fdissocket(fd)){
			sockclose(fd);
			_fdinfo[fd].flags = 0;
		}
}

/*
 * listenproc ends when nobody has the listener open: only then its port is free and
 * connections are refused, so close(2) waits for it, not long (another process may
 * still listen)
 */
static void
sockclosed(int pid)
{
	char name[32];
	int i, e;

	e = errno;
	snprintf(name, sizeof name, "/proc/%d/status", pid);
	for(i = 0; i < 24 && access(name, F_OK) == 0; i++)
		_SLEEP(i < 20 ? 0 : 10);
	errno = e;
}

/*
 * 9space: a socket's descriptor is about to be closed (close): with its last one the entry
 * in /srv goes, not only with the process
 */
static int
sockclose(int fd)
{
	Rock *r;
	struct stat d, o;
	char name[Srvname];
	int i;

	if((r = _sock_findrock(fd, &d)) == 0 || (r->srvfd < 0 && r->conn[0] == 0 && r->lpid == 0))
		return 0;
	for(i = 0; i < OPEN_MAX; i++)
		if(i != fd && __fdissocket(i) && fstat(i, &o) == 0 && o.st_ino == d.st_ino && o.st_dev == d.st_dev)
			return 0;
	if(r->lpid != 0){
		i = r->lpid;
		r->lpid = 0;
		return r->lowner == getpid() ? i : 0;
	}
	if(r->conn[0]){
		/* not accepted yet, and nobody is left who will */
		_sock_srvname(name, ((struct sockaddr_un*)&r->raddr)->sun_path);
		if(access(name, F_OK) < 0)
			_sock_unconn(r->conn);
		r->conn[0] = 0;
		return 0;
	}
	_sock_srvdone(r);
	if(access(r->srv, F_OK) < 0)	/* no other process listens on: those that wait are refused */
		while(_rawread(fd, name, Connname, RAWNOWAIT) == Connname)
			_sock_unconn(name);
	return 0;
}

Rock*
_sock_findrock(int fd, struct stat *dp)
{
	Rock *r;
	struct stat d;

	if(dp == 0)
		dp = &d;
	if(fstat(fd, dp) < 0)
		return 0;
	lock(&_sock_lock);
	for(r = _sock_rock; r; r = r->next){
		if(r->inode == dp->st_ino
		&& r->dev == dp->st_dev)
			break;
	}
	if(r == 0 && __fdissocket(fd)){	/* 9space: a dup too, that an exec would close */
		sockinherit();
		for(r = _sock_rock; r; r = r->next)
			if(r->inode == dp->st_ino && r->dev == dp->st_dev)
				break;
	}
	unlock(&_sock_lock);
	return r;
}

/* 9space: the errno for a descriptor without a Rock */
void
_sock_not(int fd)
{
	if(fcntl(fd, F_GETFD) >= 0)	/* EBADF */
		errno = ENOTSOCK;
}

Rock*
_sock_newrock(int fd)
{
	Rock *r;
	struct stat d;

	if(fstat(fd, &d) < 0)
		return 0;
	lock(&_sock_lock);
	for(r = _sock_rock; r; r = r->next){
		if(r->inode == d.st_ino
		&& r->dev == d.st_dev)
			break;
	}
	if(r == 0){
		r = malloc(sizeof(Rock));
		if(r == 0){
			unlock(&_sock_lock);
			return 0;
		}
		r->dev = d.st_dev;
		r->inode = d.st_ino;
		r->next = _sock_rock;
		_sock_rock = r;
	}
	unlock(&_sock_lock);
	_sockexec = sockexec;
	_sockclose = sockclose;
	_sockclosed = sockclosed;
	_sockexit = sockexit;
	__fdsocket(fd);	/* 9space: fstat says S_IFSOCK (libap's _fdinfo.c) */
	r->rest = 0;
	memset(&r->raddr, 0, sizeof(r->raddr));
	memset(&r->addr, 0, sizeof(r->addr));
	r->srv[0] = 0;
	r->reserved = 0;
	r->other = -1;
	r->hdr = 0;
	r->listening = 0;
	r->srvfd = -1;
	r->lpid = 0;
	r->conn[0] = 0;
	memset(r->opts, 0, sizeof(r->opts));
	return r;
}

int
_sock_data(int cfd, char *net, int domain, int stype, int protocol, Rock **rp)
{
	int n, fd;
	Rock *r;
	char name[Ctlsize];

	/* get the data file name */
	n = read(cfd, name, sizeof(name)-1);
	if(n < 0){
		close(cfd);
		errno = ENOBUFS;
		return -1;
	}
	name[n] = 0;
	n = strtoul(name, 0, 0);
	snprintf(name, sizeof name, "/net/%s/%d/data", net, n);

	/* open data file */
	fd = open(name, O_RDWR);
	close(cfd);
	if(fd < 0){
		errno = ENOBUFS;
		return -1;
	}

	/* hide stuff under the rock */
	snprintf(name, sizeof name, "/net/%s/%d/ctl", net, n);
	r = _sock_newrock(fd);
	if(r == 0){
		close(fd);
		errno = ENOBUFS;
		return -1;
	}
	r->domain = domain;
	r->stype = stype;
	r->protocol = protocol;
	strcpy(r->ctl, name);
	if(stype == SOCK_DGRAM)
		_sock_dgram(fd);	/* 9space */
	if(rp)
		*rp = r;
	return fd;
}

static int
socket1(int domain, int stype, int protocol)
{
	Rock *r;
	int cfd, fd, n;
	int pfd[2];
	char *net;

	switch(domain){
	case PF_INET:
	case PF_INET6:
		/* get a free network directory */
		switch(stype){
		case SOCK_DGRAM:
			net = "udp";
			cfd = open("/net/udp/clone", O_RDWR);
			break;
		case SOCK_STREAM:
			net = "tcp";
			cfd = open("/net/tcp/clone", O_RDWR);
			break;
		case SOCK_RDM:
			net = "il";
			cfd = open("/net/il/clone", O_RDWR);
			break;
		default:
			errno = EPROTONOSUPPORT;
			return -1;
		}
		if(cfd < 0)
			return -1;
		return _sock_data(cfd, net, domain, stype, protocol, 0);
	case PF_UNIX:
		if(pipe(pfd) < 0)
			return -1;
		r = _sock_newrock(pfd[0]);
		if(r == 0){
			close(pfd[0]);
			close(pfd[1]);
			errno = ENOBUFS;
			return -1;
		}
		r->domain = domain;
		r->stype = stype;
		r->protocol = protocol;
		r->other = pfd[1];
		return pfd[0];
	default:
		errno = EPROTONOSUPPORT;
		return -1;
	}
}

/*
 * 9front-ng: Linux's SOCK_CLOEXEC and SOCK_NONBLOCK in the type (libwayland's
 * sockets); no wait is taken but not done (a pipe's read waits)
 */
int
socket(int domain, int stype, int protocol)
{
	int fd;

	fd = socket1(domain, stype & ~(SOCK_CLOEXEC|SOCK_NONBLOCK), protocol);
	if(fd >= 0 && (stype & SOCK_CLOEXEC))
		fcntl(fd, F_SETFD, FD_CLOEXEC);
	if(fd >= 0 && (stype & SOCK_NONBLOCK))	/* 9space: it was left out */
		fcntl(fd, F_SETFL, fcntl(fd, F_GETFL) | O_NONBLOCK);
	return fd;
}

/* 9front-ng: what getsockopt asks of a socket (ap/gnu/posix.c): its domain and type; -1 if fd is none */
int
__apecompat_sockinfo(int fd, int *domain, int *stype)
{
	Rock *r;

	if((r = _sock_findrock(fd, 0)) == 0)
		return -1;
	*domain = r->domain;
	*stype = r->stype;
	return 0;
}

/* 9front-ng: Linux's accept4: accept, the new descriptor with SOCK_CLOEXEC, SOCK_NONBLOCK */
int
accept4(int fd, void *a, int *alen, int flags)
{
	int nfd;

	if((flags & ~(SOCK_CLOEXEC|SOCK_NONBLOCK)) != 0){
		errno = EINVAL;
		return -1;
	}
	if((nfd = accept(fd, a, alen)) < 0)
		return -1;
	if(flags & SOCK_CLOEXEC)
		fcntl(nfd, F_SETFD, FD_CLOEXEC);
	if(flags & SOCK_NONBLOCK)
		fcntl(nfd, F_SETFL, fcntl(nfd, F_GETFL) | O_NONBLOCK);
	return nfd;
}

int
issocket(int fd)
{
	Rock *r;

	r = _sock_findrock(fd, 0);
	return (r != 0);
}

#ifdef __GNUC_MINOR__
/* 9space: a program that got sockets over exec passes them on, and closes them, though it calls nothing here itself */
__attribute__((constructor)) static void
sockhooks(void)
{
	_sockexec = sockexec;
	_sockclose = sockclose;
	_sockclosed = sockclosed;
	_sockexit = sockexit;
}
#endif
