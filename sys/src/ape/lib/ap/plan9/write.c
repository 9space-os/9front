#define _LOCK_EXTENSION
#include <errno.h>
#include <lock.h>
#include <unistd.h>
#include "lib.h"
#include "sys9.h"

int _rawwrite(int, const void*, size_t);
extern int (*_sockwrite)(int, const void*, size_t);

ssize_t
write(int d, const void *buf, size_t nbytes)
{
	if(d >= 0 && d < OPEN_MAX && (_fdinfo[d].flags&FD_DGRAM) && _sockwrite != 0)
		return _sockwrite(d, buf, nbytes);
	return _rawwrite(d, buf, nbytes);
}

static Lock appendlock;

/* a fork's child: the lock may have been another thread's */
void
_appendforkchild(void)
{
	appendlock.val = 0;
}

/* 9space: write, of a socket too */
int
_rawwrite(int d, const void *buf, size_t nbytes)
{
	int n;

	if(d<0 || d>=OPEN_MAX || !(_fdinfo[d].flags&FD_ISOPEN)){
		errno = EBADF;
		return -1;
	}
	if(_fdinfo[d].oflags&O_APPEND){	/* 9space: two threads that append don't write in one place */
		lock(&appendlock);
		if(_SEEK(d, 0, 2) >= 0){
			if(nbytes > MAXIO)
				nbytes = MAXIO;
			n = _WRITE(d, buf, nbytes);
			if(n < 0)
				_syserrno();
			unlock(&appendlock);
			return n;
		}
		unlock(&appendlock);	/* a pipe */
	}
	if(_fdinfo[d].flags&FD_EVENTFD){	/* GCC port: Linux's eventfd: what is written is read here (gnu/epoll.c) */
		extern int __eventfdpeer(int);
		int p;

		if((p = __eventfdpeer(d)) >= 0)
			d = p;
	}
	if(nbytes > MAXIO)	/* 9space: the kernel's count is 32 bits */
		nbytes = MAXIO;
	n = _WRITE(d, buf, nbytes);
	if(n < 0){
		_syserrno();
		if(errno == ESHUTDOWN)	/* 9space: a pipe or connection its reader has closed: POSIX's name for it */
			errno = EPIPE;
	}
	return n;
}

/* GCC port: fd is an eventfd (gnu/epoll.c) */
void
__eventfdmark(int fd)
{
	if(fd >= 0 && fd < OPEN_MAX)
		_fdinfo[fd].flags |= FD_EVENTFD;
}
