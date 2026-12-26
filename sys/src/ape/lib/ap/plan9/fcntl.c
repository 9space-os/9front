#include "lib.h"
#include <unistd.h>
#include <errno.h>
#include <stdarg.h>
#include "sys9.h"

#define OFL (O_ACCMODE|O_NONBLOCK|O_APPEND)

extern int _dupbuf(int, int);

int
fcntl(int fd, int cmd, ...)
{
	int arg, i, ans, err;
	Fdinfo *fi, *fans;
	struct flock *lk;
	va_list va;
	unsigned long oflags;

	err = 0;
	ans = 0;
	extern int __shmseals(int, int, int);
	extern int _fdctl(int, char*);

	va_start(va, cmd);
	arg = va_arg(va, int);
	va_end(va);
	fi = &_fdinfo[fd];
	if(fd<0 || fd>=OPEN_MAX || !(fi->flags&FD_ISOPEN))
		err = EBADF;
	else switch(cmd){
		case F_DUPFD_CLOEXEC:	/* 9front-ng: below, then FD_CLOEXEC */
		case F_DUPFD:
			if(fi->flags&FD_BUFFEREDX){
				err = EGREG;	/* dup of buffered fd not implemented (kencc's _buf.c) */
				break;
			}
			oflags = fi->oflags;
			/*
			 * 9front-ng: a number free in the kernel too: dup(fd, i)
			 * replaces what i is, and descriptors APE did not open
			 * (a native program's: Rust's std in one with APE's C)
			 * are not in _fdinfo; Mesa's dup took a Rust program's
			 * /srv file. Without a minimum the kernel chooses.
			 */
			if(arg <= 0){
				i = _DUP(fd, -1);
				if(i >= OPEN_MAX){
					_CLOSE(i);
					i = OPEN_MAX;
				}
			}else{
				char buf[2];

				for(i = arg; i<OPEN_MAX; i++)
					if(!(_fdinfo[i].flags&FD_ISOPEN) && _FD2PATH(i, buf, sizeof buf) < 0)
						break;
			}
			if(i == OPEN_MAX)
				err = EMFILE;
			else if(i < 0){
				_syserrno();
				err = errno;
			}else {
				ans = arg <= 0 ? i : _DUP(fd, i);
				if(ans != i){
					if(ans < 0){
						_syserrno();
						err = errno;
					}else
						err = EBADF;
				}else{
					fans = &_fdinfo[ans];
					fans->flags = fi->flags&~(FD_CLOEXEC|FD_BUFFERED);
					fans->buf = 0;
					if(cmd == F_DUPFD_CLOEXEC)
						fans->flags |= FD_CLOEXEC;
					/* 9front-ng: a dup is in its original's group, a buffered one's reads through the same buffer (gnu/buf.c) */
					if(_dupbuf(fd, ans) < 0 && (fi->flags&FD_BUFFERED)){
						_CLOSE(ans);
						fans->flags = 0;
						err = EGREG;	/* dup of buffered fd not implemented (kencc's _buf.c) */
					}
					fans->oflags = oflags;
					fans->uid = fi->uid;
					fans->gid = fi->gid;
				}
			}
			break;
		case F_GETFD:
			ans = fi->flags&FD_CLOEXEC;
			break;
		case F_SETFD:
			fi->flags = (fi->flags&~FD_CLOEXEC)|(arg&FD_CLOEXEC);
			break;
		case F_GETFL:
			ans = fi->oflags&OFL;
			break;
		case F_SETFL:
			if((fi->oflags^arg) & O_NONBLOCK)	/* 9space: for writes; read(2)'s is APE's */
				_fdctl(fd, arg&O_NONBLOCK ? "nonblock" : "block");
			/* 9space: the access mode stays (POSIX; a lock after F_SETFL O_NONBLOCK was EBADF) */
			fi->oflags = (fi->oflags&~(OFL&~O_ACCMODE))|(arg&OFL&~O_ACCMODE);
			break;
		case F_GETLK:
		case F_SETLK:
		case F_SETLKW:
			va_start(va, cmd);
			lk = va_arg(va, struct flock*);
			va_end(va);
			if(_fcntllock(fd, cmd, lk) < 0)	/* 9space: filelock.c */
				err = errno;
			break;
		case F_ADD_SEALS:	/* 9front-ng: a memfd's (gnu/mman.c) */
		case F_GET_SEALS:
			if((ans = __shmseals(fd, cmd, arg)) < 0){
				err = errno;
				ans = -1;
			}
			break;
		default:
			/* 9front-ng: an unknown command is an error (POSIX); it returned 0 (Mesa's F_DUPFD_CLOEXEC, before there was one: stdin as the new descriptor) */
			err = EINVAL;
			break;
		}
	if(err){
		errno = err;
		ans = -1;
	}
	return ans;
}
