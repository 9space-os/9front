/*
 * 9space: datagram sockets (UDP) and the flags of recv and send.
 *
 * A UDP socket is connected in the kernel by connect: its data file has the
 * datagrams of one peer. Without connect it is announced with udp(3)'s
 * "headers" (at bind or the first sendto): each datagram has the addresses of
 * both sides before it, which sendto writes and recvfrom takes off;
 * read and write as well (libap calls _sockread and _sockwrite for descriptors
 * marked FD_DGRAM). connect after bind sets the peer here, others' datagrams are
 * dropped. poll's buffer keeps the datagrams apart (ap/gnu/buf.c).
 */
/* posix */
#include <sys/types.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/stat.h>

/* bsd extensions */
#include <sys/uio.h>
#include <sys/socket.h>
#include <netinet/in.h>

#include "lib.h"
#include "sys9.h"
#include "priv.h"

enum {
	Uhdr = 52,	/* remote, local, interface address, remote, local port */
	Umax = 65536,
};

extern int _rawread(int, void*, size_t, int);	/* libap's read.c */
extern int _rawwrite(int, const void*, size_t);
extern int (*_sockread)(int, void*, size_t);
extern int (*_sockwrite)(int, const void*, size_t);

static unsigned char v4pre[12] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff};

static void
sa2hdr(struct sockaddr *sa, unsigned char *ip, unsigned char *port)
{
	if(sa->sa_family == AF_INET6)
		memmove(ip, _sock_inip(sa), 16);
	else{
		memmove(ip, v4pre, 12);
		memmove(ip+12, _sock_inip(sa), 4);
	}
	port[0] = _sock_inport(sa)>>8;
	port[1] = _sock_inport(sa);
}

/* the sender's address as the socket's family has it; -1: it has none for it */
static int
hdr2sa(int domain, unsigned char *ip, unsigned char *port, struct sockaddr *sa)
{
	memset(sa, 0, sizeof *sa);
	sa->sa_family = domain;
	if(domain == AF_INET6){
		memmove(&((struct sockaddr_in6*)sa)->sin6_addr, ip, 16);
		memmove(&((struct sockaddr_in6*)sa)->sin6_port, port, 2);
		return sizeof(struct sockaddr_in6);
	}
	if(memcmp(ip, v4pre, 12) != 0)
		return -1;
	memmove(&((struct sockaddr_in*)sa)->sin_addr, ip+12, 4);
	memmove(&((struct sockaddr_in*)sa)->sin_port, port, 2);
	return sizeof(struct sockaddr_in);
}

/* a UDP socket that takes datagrams from anywhere, at r->addr */
int
_sock_udpopen(Rock *r)
{
	char msg[128];
	int cfd, n;

	if(r->hdr)
		return 0;
	if((cfd = open(r->ctl, O_RDWR)) < 0){
		errno = EBADF;
		return -1;
	}
	if(r->addr.sa_family == 0)
		r->addr.sa_family = r->domain;
	strcpy(msg, "announce ");
	_sock_inaddr2string(r, msg+9, sizeof msg-9);
	n = write(cfd, "headers", 7);
	if(n >= 0)
		n = write(cfd, msg, strlen(msg));
	if(n < 0 && errno == EPLAN9)
		errno = EADDRNOTAVAIL;
	n = n < 0 ? errno : 0;
	close(cfd);
	if(n != 0){
		errno = n;
		return -1;
	}
	r->hdr = 1;
	return 0;
}

static int
dgsend(Rock *r, int fd, const void *a, size_t n, struct sockaddr *to)
{
	unsigned char *b;
	int m;

	if(r->hdr == 0 && r->raddr.sa_family != 0){	/* connected in the kernel */
		if(to != 0){
			errno = EISCONN;
			return -1;
		}
		return _rawwrite(fd, a, n);
	}
	if(to == 0){
		if(r->raddr.sa_family == 0){
			errno = EDESTADDRREQ;
			return -1;
		}
		to = &r->raddr;
	}
	if(to->sa_family != r->domain){
		errno = EAFNOSUPPORT;
		return -1;
	}
	if(n > Umax-Uhdr){
		errno = EMSGSIZE;
		return -1;
	}
	if(_sock_udpopen(r) < 0)
		return -1;
	if((b = malloc(Uhdr+n)) == 0){
		errno = ENOBUFS;
		return -1;
	}
	memset(b, 0, Uhdr);
	sa2hdr(to, b, b+48);
	if(!_sock_inisany(r->domain, _sock_inip(&r->addr)))
		sa2hdr(&r->addr, b+16, b+50);
	memmove(b+Uhdr, a, n);
	m = _rawwrite(fd, b, Uhdr+n);
	free(b);
	return m < 0 ? -1 : m < Uhdr ? 0 : m-Uhdr;
}

/* from: the sender, sa_family 0 if there is none; *trunc: the datagram was longer */
static int
dgrecv(Rock *r, int fd, void *a, size_t n, int flags, struct sockaddr *from, int *trunc)
{
	struct sockaddr sa;
	unsigned char *b;
	int m, h;

	if(n > Umax)
		n = Umax;
	h = r->hdr ? Uhdr : 0;
	if((b = malloc(h+n+1)) == 0){
		errno = ENOBUFS;
		return -1;
	}
	for(;;){
		m = _rawread(fd, b, h+n+1, flags);
		if(m < h || m <= 0){
			free(b);
			return m < 0 ? -1 : 0;	/* the end */
		}
		if(h == 0)
			sa = r->raddr;
		else if(hdr2sa(r->domain, b, b+48, &sa) < 0
		|| (r->raddr.sa_family != 0 && (_sock_inport(&sa) != _sock_inport(&r->raddr)
			|| memcmp(_sock_inip(&sa), _sock_inip(&r->raddr), r->domain == AF_INET6 ? 16 : 4) != 0))){
			if(flags & RAWPEEK)
				_rawread(fd, b, h, flags & ~RAWPEEK);
			continue;	/* not for this socket */
		}
		break;
	}
	m -= h;
	*trunc = m > n;
	if(m > n)
		m = n;
	memmove(a, b+h, m);
	free(b);
	if(from != 0)
		*from = sa;
	return m;
}

static int
sockread(int fd, void *a, size_t n)
{
	Rock *r;
	int t;

	if((r = _sock_findrock(fd, 0)) == 0)
		return _rawread(fd, a, n, 0);
	return dgrecv(r, fd, a, n, 0, 0, &t);
}

static int
sockwrite(int fd, const void *a, size_t n)
{
	Rock *r;

	if((r = _sock_findrock(fd, 0)) == 0)
		return _rawwrite(fd, a, n);
	return dgsend(r, fd, a, n, 0);
}

void
_sock_dgram(int fd)
{
	extern void __fddgram(int);

	_sockread = sockread;
	_sockwrite = sockwrite;
	__fddgram(fd);
}

/* recvfrom and recvmsg; from may be 0 */
int
_sock_recv(int fd, void *a, size_t n, int flags, struct sockaddr *from, int *trunc)
{
	Rock *r;
	int raw, m, k;

	*trunc = 0;
	if(from != 0)
		from->sa_family = 0;
	if(flags & MSG_OOB){
		errno = EOPNOTSUPP;
		return -1;
	}
	r = _sock_findrock(fd, 0);	/* none: a pipe, taken as before */
	raw = 0;
	if(flags & MSG_PEEK)
		raw |= RAWPEEK;
	if(flags & MSG_DONTWAIT)
		raw |= RAWNOWAIT;
	if(r != 0 && r->stype == SOCK_DGRAM && r->domain != PF_UNIX)
		return dgrecv(r, fd, a, n, raw, from, trunc);
	if(r != 0 && r->domain != PF_UNIX && r->raddr.sa_family == 0){	/* a listener's pipe has accept's names */
		errno = ENOTCONN;
		return -1;
	}
	if((flags & (MSG_WAITALL|MSG_PEEK|MSG_DONTWAIT)) != MSG_WAITALL)
		return _rawread(fd, a, n, raw);
	for(m = 0; m < n; m += k)
		if((k = _rawread(fd, (char*)a+m, n-m, 0)) <= 0)
			return m > 0 ? m : k;
	return m;
}

int
_sock_send(int fd, const void *a, size_t n, int flags, struct sockaddr *to)
{
	extern int __nosigpipe_begin(void);	/* GCC port: MSG_NOSIGNAL (ap/gnu/nosigpipe.c) */
	extern long __nosigpipe_end(int, long);
	extern int _fdctl(int, char*);
	Rock *r;
	int m, slot, nowait;

	if(flags & MSG_OOB){
		errno = EOPNOTSUPP;
		return -1;
	}
	r = _sock_findrock(fd, 0);	/* none: a pipe, taken as before */
	if(r != 0 && r->stype == SOCK_DGRAM && r->domain != PF_UNIX)
		return dgsend(r, fd, a, n, to);
	if(r != 0 && r->domain != PF_UNIX && r->raddr.sa_family == 0){	/* its data file is the ctl file, or accept's pipe */
		errno = ENOTCONN;
		return -1;
	}
	if(n == 0 && r != 0)	/* a write of nothing is something to a Plan 9 stream's reader */
		return 0;
	nowait = (flags & MSG_DONTWAIT) && !(fcntl(fd, F_GETFL) & O_NONBLOCK) && _fdctl(fd, "nonblock") == 0;
	slot = 0;
	if(flags & MSG_NOSIGNAL)
		slot = __nosigpipe_begin();
	m = _rawwrite(fd, a, n);
	if(flags & MSG_NOSIGNAL)
		m = __nosigpipe_end(slot, m);
	if(nowait){
		slot = errno;
		_fdctl(fd, "block");
		errno = slot;
	}
	return m;
}

/* the address into the caller's a, *alen its size before and after */
void
_sock_addrout(struct sockaddr *sa, void *a, int *alen)
{
	int n;

	if(a == 0 || alen == 0)
		return;
	n = sa->sa_family == AF_INET ? sizeof(struct sockaddr_in) :
		sa->sa_family == AF_INET6 ? sizeof(struct sockaddr_in6) : 0;
	memmove(a, sa, n < *alen ? n : *alen);
	*alen = n;
}
