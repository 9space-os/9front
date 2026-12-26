/* posix */
#include <sys/types.h>
#include <unistd.h>
#include <fcntl.h>
#include <string.h>
#include <errno.h>

#define HAVE_SOCK_OPTS	/* the names of the options */
/* bsd extensions */
#include <sys/uio.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netinet/tcp.h>

#include "priv.h"

/*
 * 9space: the options are kept with the socket, so that getsockopt says what setsockopt
 * set (it failed without an errno, and setsockopt took anything). SO_KEEPALIVE
 * goes to the connection; for the others Plan 9 has nothing: its addresses are
 * free again at once (SO_REUSEADDR), broadcasts are allowed; a listener on
 * any IPv6 address takes IPv4's connections too, whatever IPV6_V6ONLY says.
 */
static int
known(int level, int opt)
{
	switch(level){
	case SOL_SOCKET:
		switch(opt){
		case SO_DEBUG:
		case SO_REUSEADDR:
		case SO_KEEPALIVE:
		case SO_DONTROUTE:
		case SO_BROADCAST:
		case SO_USELOOPBACK:
		case SO_LINGER:
		case SO_OOBINLINE:
		case SO_SNDBUF:
		case SO_RCVBUF:
		case SO_SNDLOWAT:
		case SO_RCVLOWAT:
		case SO_SNDTIMEO:
		case SO_RCVTIMEO:
			return 1;
		}
		return 0;
	case IPPROTO_IP:
		return opt == IP_TOS || opt == IP_TTL;
	case IPPROTO_TCP:
		return opt == TCP_NODELAY;
	case IPPROTO_IPV6:
		return opt == IPV6_V6ONLY;
	}
	return 0;
}

int
setsockopt(int fd, int level, int opt, const void *val, int len)
{
	Rock *r;
	int i, cfd;

	if((r = _sock_findrock(fd, 0)) == 0){
		_sock_not(fd);
		return -1;
	}
	if(!known(level, opt))
		return level == SOL_SOCKET ? 0 : (errno = ENOPROTOOPT, -1);
	if(val == 0 || len < (int)sizeof(int)){
		errno = val == 0 ? EFAULT : EINVAL;
		return -1;
	}
	for(i = 0; i < nelem(r->opts); i++)
		if(r->opts[i].set == 0 || (r->opts[i].level == level && r->opts[i].opt == opt))
			break;
	if(i == nelem(r->opts)){
		errno = ENOBUFS;
		return -1;
	}
	memset(&r->opts[i], 0, sizeof r->opts[i]);
	r->opts[i].set = 1;
	r->opts[i].level = level;
	r->opts[i].opt = opt;
	r->opts[i].len = len < sizeof r->opts[i].val ? len : sizeof r->opts[i].val;
	memmove(r->opts[i].val, val, r->opts[i].len);
	if(level == SOL_SOCKET && opt == SO_KEEPALIVE && *(int*)val != 0
	&& r->stype == SOCK_STREAM && r->domain != PF_UNIX && r->raddr.sa_family != 0)
		if((cfd = open(r->ctl, O_RDWR)) >= 0){
			write(cfd, "keepalive", 9);
			close(cfd);
		}
	return 0;
}

/* for getsockopt: -1: not an option of this library's; the size of its value */
int
_sock_getopt(int fd, int level, int opt, void *val, int len)
{
	Rock *r;
	int i, n;

	if((r = _sock_findrock(fd, 0)) == 0){
		_sock_not(fd);
		return -1;
	}
	if(level == SOL_SOCKET && opt == SO_ACCEPTCONN){
		*(int*)val = r->listening;
		return sizeof(int);
	}
	if(!known(level, opt)){
		errno = ENOPROTOOPT;
		return -1;
	}
	for(i = 0; i < nelem(r->opts); i++)
		if(r->opts[i].set && r->opts[i].level == level && r->opts[i].opt == opt){
			n = r->opts[i].len < len ? r->opts[i].len : len;
			memmove(val, r->opts[i].val, n);
			return n;
		}
	n = opt == SO_LINGER && level == SOL_SOCKET ? sizeof(struct linger) :
		(opt == SO_SNDTIMEO || opt == SO_RCVTIMEO) && level == SOL_SOCKET ? 2*sizeof(long) : sizeof(int);
	if(n > len)
		n = len;
	memset(val, 0, n);
	if(level == SOL_SOCKET && (opt == SO_SNDBUF || opt == SO_RCVBUF))
		*(int*)val = 65536;
	if(level == IPPROTO_IP && opt == IP_TTL)
		*(int*)val = 255;
	return n;
}

#ifndef __GNUC_MINOR__
int
getsockopt(int fd, int level, int opt, void *val, int *len)
{
	int n;

	if((n = _sock_getopt(fd, level, opt, val, *len)) < 0)
		return -1;
	*len = n;
	return 0;
}
#endif
