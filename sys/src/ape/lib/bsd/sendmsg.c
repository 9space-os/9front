/*
 * 9front-ng (../9front-ui PLAN §12): sendmsg and recvmsg, with descriptors
 * passed as SCM_RIGHTS (Wayland's shared memory, its keymaps).  A PF_UNIX
 * socket is a pipe (connect.c), and a pipe keeps the boundaries of writes:
 * sendmsg writes its message in one write, a header first
 *
 *	magic[8] length[4] nfd[4] socks[4] name[32]... Rockmsg...
 *
 * (a Rockmsg for each descriptor whose bit is set in socks: a socket)
 * then the data.  Each descriptor goes into /srv under a name of its own
 * (Plan 9's way to hand an open file to another process); recvmsg opens
 * it there and removes it.  recvmsg reads the header alone, then no more
 * of the data than the caller takes: the rest stays in the pipe (counted
 * in the socket's rock), so select and poll still see it.  Data written
 * with write is read as it is (no header).  MSG_DONTWAIT: EAGAIN when no
 * message is there (through APE's read buffer).  MSG_NOSIGNAL: a gone
 * reader is EPIPE, no SIGPIPE (ap/gnu/nosigpipe.c).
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

/* socket extensions */
#include <sys/uio.h>
#include <sys/socket.h>

#include "lib.h"
#include "priv.h"

enum {
	Hdr = 20,
	Name = 32,
	Maxfd = 28,	/* as Linux's SCM_MAX_FD, about */
	Max = 32768,	/* what a pipe writes at once */
};

static const char magic[8] = "APEmsg\0\2";

extern int _rawread(int, void*, size_t, int);	/* libap (read.c) */
static int nsent;
extern int __nosigpipe_begin(void);	/* MSG_NOSIGNAL (ap/gnu/nosigpipe.c) */
extern long __nosigpipe_end(int, long);

static void
put4(unsigned char *p, unsigned long v)
{
	p[0] = v;
	p[1] = v>>8;
	p[2] = v>>16;
	p[3] = v>>24;
}

static unsigned long
get4(unsigned char *p)
{
	return p[0] | p[1]<<8 | (unsigned long)p[2]<<16 | (unsigned long)p[3]<<24;
}

/* fd into /srv as name; the descriptor stays the caller's */
static int
post(char *name, int fd)
{
	char path[64], num[16];
	int sfd, n;

	snprintf(path, sizeof path, "/srv/%s", name);
	while((sfd = creat(path, 0600)) < 0 && errno == EINTR)
		;
	if(sfd < 0)
		return -1;
	snprintf(num, sizeof num, "%d", fd);
	while((n = write(sfd, num, strlen(num))) < 0 && errno == EINTR)
		;
	if(n < 0){
		close(sfd);
		unlink(path);
		return -1;
	}
	close(sfd);
	return 0;
}

long
sendmsg(int fd, const struct msghdr *msg, int flags)
{
	unsigned char *buf, *p;
	struct cmsghdr *c;
	int fds[Maxfd], nfd, i, j, n, len, head, nsock;
	unsigned long socks;
	char names[Maxfd][Name];
	Rock *r;
	Rockmsg rm;

	if(flags & MSG_OOB){
		errno = EOPNOTSUPP;
		return -1;
	}
	nfd = 0;
	for(c = CMSG_FIRSTHDR(msg); c != NULL; c = CMSG_NXTHDR(msg, c)){
		if(c->cmsg_level != SOL_SOCKET || c->cmsg_type != SCM_RIGHTS)
			continue;
		n = (c->cmsg_len - CMSG_LEN(0)) / sizeof(int);
		for(i = 0; i < n; i++){
			if(nfd == Maxfd){
				errno = EINVAL;
				return -1;
			}
			memcpy(&fds[nfd++], CMSG_DATA(c) + i*sizeof(int), sizeof(int));
		}
	}
	len = 0;
	for(i = 0; i < msg->msg_iovlen; i++)
		len += msg->msg_iov[i].iov_len;
	/* 9space: without descriptors, or over the network, the data alone: its reader need not call recvmsg */
	r = _sock_findrock(fd, 0);
	if(nfd == 0 || (r != NULL && r->domain != PF_UNIX)){
		if(nfd != 0){
			errno = EINVAL;
			return -1;
		}
		if((buf = malloc(len > 0 ? len : 1)) == NULL){
			errno = ENOBUFS;
			return -1;
		}
		for(i = 0, j = 0; i < msg->msg_iovlen; j += msg->msg_iov[i++].iov_len)
			memcpy(buf + j, msg->msg_iov[i].iov_base, msg->msg_iov[i].iov_len);
		n = _sock_send(fd, buf, len, flags, msg->msg_namelen > 0 ? msg->msg_name : 0);
		free(buf);
		return n;
	}
	socks = 0;
	nsock = 0;
	for(i = 0; i < nfd; i++)
		if(_sock_export(fds[i], &rm)){
			socks |= 1UL<<i;
			nsock++;
		}
	head = Hdr + nfd*Name + nsock*sizeof(Rockmsg);
	if(head > Max){
		errno = EMSGSIZE;
		return -1;
	}
	if(head + len > Max){
		/* a message the pipe writes at once: the rest for the next call */
		len = Max - head;
	}
	if((buf = malloc(head + len)) == NULL){
		errno = ENOBUFS;
		return -1;
	}
	for(i = 0; i < nfd; i++){
		snprintf(names[i], Name, "APEfd.%d.%d", _procpid(), nsent++);
		if(post(names[i], fds[i]) < 0){
			while(--i >= 0){
				snprintf((char *)buf, Name+8, "/srv/%s", names[i]);
				unlink((char *)buf);
			}
			free(buf);
			return -1;
		}
	}
	memcpy(buf, magic, 8);
	put4(buf+8, len);
	put4(buf+12, nfd);
	put4(buf+16, socks);
	p = buf + Hdr;
	for(i = 0; i < nfd; i++, p += Name){
		memset(p, 0, Name);
		strncpy((char *)p, names[i], Name-1);
	}
	for(i = 0; i < nfd; i++)
		if(socks & 1UL<<i){
			_sock_export(fds[i], &rm);
			memcpy(p, &rm, sizeof rm);
			p += sizeof rm;
		}
	for(i = 0, j = 0; i < msg->msg_iovlen && j < len; i++){
		n = msg->msg_iov[i].iov_len;
		if(n > len - j)
			n = len - j;
		memcpy(p + j, msg->msg_iov[i].iov_base, n);
		j += n;
	}
	if(flags & MSG_NOSIGNAL){	/* no SIGPIPE, EPIPE */
		i = __nosigpipe_begin();
		n = __nosigpipe_end(i, write(fd, buf, head + len));
	}else
		n = write(fd, buf, head + len);
	free(buf);
	if(n < 0){
		for(i = 0; i < nfd; i++){
			char path[Name+8];

			snprintf(path, sizeof path, "/srv/%s", names[i]);
			unlink(path);
		}
		return -1;
	}
	return len;
}

/* n bytes of the pipe into the caller's buffers; began: of a message whose header is read */
static int
scatter(int fd, struct msghdr *msg, int n, int began)
{
	char *buf;
	int i, m, j;

	if((buf = malloc(n > 0 ? n : 1)) == NULL){
		errno = ENOBUFS;
		return -1;
	}
	m = n;
	while((n = read(fd, buf, m)) < 0 && errno == EINTR && began)
		;
	for(i = 0, j = 0; n > 0 && i < msg->msg_iovlen && j < n; i++){
		m = msg->msg_iov[i].iov_len;
		if(m > n - j)
			m = n - j;
		memcpy(msg->msg_iov[i].iov_base, buf + j, m);
		j += m;
	}
	free(buf);
	return n;
}

/*
 * 9space: of the want bytes to read of data written with write (or sendmsg without
 * descriptors), those before the next message with a header, which may
 * be there already
 */
static int
plain(int fd, int want)
{
	char *buf;
	int i, n;

	if(want < sizeof magic || (buf = malloc(want)) == NULL)
		return want < sizeof magic ? want : sizeof magic;
	n = _rawread(fd, buf, want, RAWPEEK|RAWNOWAIT);
	for(i = 1; i < n; i++)
		if(buf[i] == magic[0] && memcmp(buf+i, magic, n-i < sizeof magic ? n-i : sizeof magic) == 0){
			want = i;
			break;
		}
	if(want > n && n > 0)
		want = n;	/* more may have come since */
	free(buf);
	return want;
}

long
recvmsg(int fd, struct msghdr *msg, int flags)
{
	unsigned char hdr[Hdr], names[Maxfd*Name];
	char path[Name+8];
	struct cmsghdr *c;
	struct stat st;
	Rock *r;
	int i, j, n, want, nfd, len, got, nf, cloexec, room;
	int fds[Maxfd];
	unsigned long socks;
	Rockmsg rm;

	if(flags & MSG_OOB){
		errno = EOPNOTSUPP;
		return -1;
	}
	msg->msg_flags = 0;
	want = 0;
	for(i = 0; i < msg->msg_iovlen; i++)
		want += msg->msg_iov[i].iov_len;
	r = _sock_findrock(fd, &st);
	if(r != NULL && r->domain != PF_UNIX){	/* 9space: the network */
		struct sockaddr sa;
		char *buf;
		int trunc;

		if((buf = malloc(want > 0 ? want : 1)) == NULL){
			errno = ENOBUFS;
			return -1;
		}
		n = _sock_recv(fd, buf, want, flags, &sa, &trunc);
		if(n >= 0){
			for(i = 0, got = 0; i < msg->msg_iovlen && got < n; got += len, i++){
				len = msg->msg_iov[i].iov_len < n - got ? msg->msg_iov[i].iov_len : n - got;
				memcpy(msg->msg_iov[i].iov_base, buf + got, len);
			}
			if(trunc)
				msg->msg_flags |= MSG_TRUNC;
			if(msg->msg_name != NULL)
				_sock_addrout(&sa, msg->msg_name, &msg->msg_namelen);
			msg->msg_controllen = 0;
		}
		free(buf);
		return n;
	}
	msg->msg_namelen = 0;
	if(flags & MSG_PEEK){	/* 9space: the data that is there, its descriptors not */
		unsigned char *buf, *p;

		if((buf = malloc(Hdr + Maxfd*(Name+sizeof(Rockmsg)) + want)) == NULL){
			errno = ENOBUFS;
			return -1;
		}
		n = _rawread(fd, buf, Hdr + Maxfd*(Name+sizeof(Rockmsg)) + want, RAWPEEK|(flags&MSG_DONTWAIT ? RAWNOWAIT : 0));
		if(n >= 0){
			p = buf;
			if((r == NULL || r->rest == 0) && n >= Hdr && memcmp(buf, magic, 8) == 0){
				got = Hdr + get4(buf+12)*Name;
				for(socks = get4(buf+16); socks != 0; socks &= socks-1)
					got += sizeof(Rockmsg);
				p += got;
				n -= got;
				if(n > get4(buf+8))
					n = get4(buf+8);
			}
			if(n < 0)
				n = 0;
			if(n > want)
				n = want;
			for(i = 0, got = 0; i < msg->msg_iovlen && got < n; got += len, i++){
				len = msg->msg_iov[i].iov_len < n - got ? msg->msg_iov[i].iov_len : n - got;
				memcpy(msg->msg_iov[i].iov_base, p + got, len);
			}
		}
		msg->msg_controllen = 0;
		free(buf);
		return n;
	}
	nf = 0;
	if(r == NULL || r->rest == 0){
		/* a new message: its header, or plain data */
		/*
		 * the header looked at first (through APE's read buffer, poll's: it has
		 * a whole write, and knows whether data is there: libwayland reads until
		 * EAGAIN)
		 */
		n = _rawread(fd, hdr, Hdr, RAWPEEK|(flags&MSG_DONTWAIT ? RAWNOWAIT : 0));
		if(n <= 0){
			msg->msg_controllen = 0;
			return n;
		}
		if(n < Hdr || memcmp(hdr, magic, 8) != 0){
			/* written with write: what came is data */
			n = scatter(fd, msg, plain(fd, want), 0);
			msg->msg_controllen = 0;
			return n;
		}
		if(_sock_read(fd, hdr, Hdr) != Hdr){
			errno = EIO;
			return -1;
		}
		len = get4(hdr+8);
		nfd = get4(hdr+12);
		socks = get4(hdr+16);
		if(nfd > Maxfd || _sock_read(fd, names, nfd*Name) != nfd*Name){
			errno = EIO;
			return -1;
		}
		cloexec = (flags & MSG_CMSG_CLOEXEC) != 0;
		for(i = 0; i < nfd; i++){
			char *nm;

			names[i*Name + Name-1] = 0;
			nm = (char *)names + i*Name;
			/*
			 * 9space: only sendmsg's own names (APEfd.pid.n): the peer's
			 * "../x" was opened and unlinked; a write-only descriptor too
			 * (devsrv gives it in its mode only); one that does not come
			 * is MSG_CTRUNC, not left out silently
			 */
			if(strncmp(nm, "APEfd.", 6) != 0 || strchr(nm, '/') != NULL){
				msg->msg_flags |= MSG_CTRUNC;
				nm[0] = 0;
				continue;
			}
			snprintf(path, sizeof path, "/srv/%s", nm);
			fds[nf] = _sock_open(path, O_RDWR);
			if(fds[nf] < 0)
				fds[nf] = _sock_open(path, O_RDONLY);
			if(fds[nf] < 0)
				fds[nf] = _sock_open(path, O_WRONLY);
			unlink(path);
			if(fds[nf] >= 0){
				if(cloexec)
					fcntl(fds[nf], F_SETFD, FD_CLOEXEC);
				nf++;
			}else{
				msg->msg_flags |= MSG_CTRUNC;
				nm[0] = 0;
			}
		}
		/* the sockets' Rockmsgs, in the order of their names; one whose descriptor did not come is left out */
		for(i = 0, j = 0; i < nfd; i++){
			char *nm;
			int came;

			nm = (char *)names + i*Name;
			came = nm[0] != 0;
			if(socks & 1UL<<i){
				if(_sock_read(fd, &rm, sizeof rm) != sizeof rm){
					while(nf > 0)
						close(fds[--nf]);
					errno = EIO;
					return -1;
				}
				if(came)
					_sock_import(fds[j], &rm);
			}
			j += came;
		}
		if(r != NULL)
			r->rest = len;
	}else
		len = r->rest;

	/* the descriptors into the caller's control buffer, what fits */
	if(nf > 0){
		room = msg->msg_control != NULL && msg->msg_controllen >= CMSG_LEN(sizeof(int)) ?
			(msg->msg_controllen - CMSG_LEN(0)) / sizeof(int) : 0;
		if(room > nf)
			room = nf;
		if(room > 0){
			c = CMSG_FIRSTHDR(msg);
			c->cmsg_level = SOL_SOCKET;
			c->cmsg_type = SCM_RIGHTS;
			c->cmsg_len = CMSG_LEN(room*sizeof(int));
			memcpy(CMSG_DATA(c), fds, room*sizeof(int));
			msg->msg_controllen = CMSG_SPACE(room*sizeof(int));
		}else
			msg->msg_controllen = 0;
		for(i = room; i < nf; i++)
			close(fds[i]);
		if(room < nf)
			msg->msg_flags |= MSG_CTRUNC;
	}else
		msg->msg_controllen = 0;

	if(len == 0)
		return 0;
	n = scatter(fd, msg, want < len ? want : len, nf > 0);
	if(n > 0 && r != NULL)
		r->rest = len - n;
	return n;
}
