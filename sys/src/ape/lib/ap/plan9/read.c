#include <errno.h>
#include <unistd.h>
#include <string.h>
#include "lib.h"
#include "sys9.h"
#include <stdlib.h>
#include "dir.h"

#include <stdio.h>

int _rawread(int, void*, size_t, int);
extern int (*_sockread)(int, void*, size_t);

ssize_t
read(int d, void *buf, size_t nbytes)
{
	if(d >= 0 && d < OPEN_MAX && (_fdinfo[d].flags&FD_DGRAM) && _sockread != 0)
		return _sockread(d, buf, nbytes);
	return _rawread(d, buf, nbytes, 0);
}

/* 9space: a pipe or a connection: the kernel says "hungup" after a few reads of the end */
static int
isstream(int fd)
{
	Dir *d;
	int r;

	if((d = _dirfstat(fd)) == nil)
		return 0;
	r = d->type == '|' || d->type == 'I';
	free(d);
	return r;
}

/* 9space: read, of a socket too; flags: recv's peek and don't wait */
int
_rawread(int d, void *buf, size_t nbytes, int flags)
{
	int n, noblock, isbuf;
	Fdinfo *f;

	if(d<0 || d>=OPEN_MAX || !(_fdinfo[d].flags & FD_ISOPEN)){
		errno = EBADF;
		return -1;
	}
	if(nbytes <= 0)
		return 0;
	if(nbytes > MAXIO)	/* 9space: the kernel's count is 32 bits */
		nbytes = MAXIO;
	if((_fdinfo[d].flags&FD_TIMERFD) && nbytes < 8){	/* GCC port: as Linux */
		errno = EINVAL;
		return -1;
	}
	if(buf == 0){
		errno = EFAULT;
		return -1;
	}
	f = &_fdinfo[d];
	noblock = (f->oflags&O_NONBLOCK) || (flags&RAWNOWAIT);
	isbuf = f->flags&(FD_BUFFERED|FD_BUFFEREDX);
#ifdef __GNUC_MINOR__
	if(f->flags&FD_TIMERFD){	/* 9space: its time comes while a read waits, too */
		extern int __timerfdwait(int);
		extern long long __timerfdnext(int);

		if(noblock)
			__timerfdnext(d);
		else if(__timerfdwait(d) < 0)
			return -1;
	}
#endif
#ifdef __GNUC_MINOR__
	if((noblock || (flags&RAWPEEK)) && _isdirect(d))	/* 9space: the kernel does it */
		n = _directread(d, buf, nbytes, noblock, flags&RAWPEEK);
	else if(isbuf && _isdirect(d)){
		n = _READ(d, buf, nbytes);
		if(n < 0)
			_syserrno();
	}else
#endif
	if(noblock || isbuf || (flags&RAWPEEK)){
		if(f->flags&FD_BUFFEREDX) {
			errno = EIO;
			return -1;
		}
		if(!isbuf) {
			if(_startbuf(d) != 0) {
				errno = EIO;
				return -1;
			}
		}
#ifdef __GNUC_MINOR__
		if(flags&RAWPEEK){
			extern int _peekbuf(int, void*, int, int);

			n = _peekbuf(d, buf, nbytes, noblock);
			return n < 0 && errno == ESHUTDOWN && isstream(d) ? 0 : n;
		}
#endif
		n = _readbuf(d, buf, nbytes, noblock);
	}else{
		n = _READ(d, buf, nbytes);
		if(n < 0)
			_syserrno();
	}
	if(n < 0 && errno == ESHUTDOWN && isstream(d))	/* 9space: the end, however often it is read */
		n = 0;
#ifdef __GNUC_MINOR__
	if(n == 8 && (f->flags&FD_EVENTFD)){
		extern void __eventfdtake(int, unsigned long long*);

		__eventfdtake(d, buf);	/* 9space: one record of maybe more */
	}
#endif
	if(n == 8 && (f->flags&FD_TIMERFD)){
		extern void __timerfdtake(int, unsigned long long*);

		__timerfdtake(d, buf);	/* the record: the count of expirations */
	}
	return n;
}

/* GCC port: fd is a timerfd (gnu/epoll.c) */
void
__timerfdmark(int fd)
{
	if(fd >= 0 && fd < OPEN_MAX)
		_fdinfo[fd].flags |= FD_TIMERFD;
}

/*
 * GCC port: n bytes of d that are there or coming, blocking even on a
 * descriptor with O_NONBLOCK (gnu/epoll.c: a timerfd's record)
 */
int
__readblock(int d, void *buf, int n)
{
	Fdinfo *f;

	f = &_fdinfo[d];
#ifdef __GNUC_MINOR__
	if((f->flags&FD_BUFFERED) && !_isdirect(d))
#else
	if(f->flags&FD_BUFFERED)
#endif
		return _readbuf(d, buf, n, 0);
	n = _READ(d, buf, n);
	if(n < 0)
		_syserrno();
	return n;
}
