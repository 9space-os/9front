#include <errno.h>
#include <stdarg.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include "lib.h"
#include <sys/stat.h>
#include "sys9.h"

/*
 * O_NOCTTY has no effect
 */
/* GCC port: POSIX.1-2008's O_CLOEXEC (fcntl.h's, under _APE_GNU): the descriptor closes on exec */
#ifndef O_CLOEXEC
#define O_CLOEXEC	0x8000
#endif
/* GCC port: POSIX.1-2008's O_DIRECTORY: ENOTDIR unless path is a directory */
#ifndef O_DIRECTORY
#define O_DIRECTORY	0x10000
#endif
int
open(const char *path, int flags, ...)
{
	int n;
	long f;
	int mode;
	Fdinfo *fi;
	va_list va;

	_dotfix();
	f = flags&O_ACCMODE;
	if(flags&O_CREAT){
		if(access(path, 0) >= 0){
			if(flags&O_EXCL){
				errno = EEXIST;
				return -1;
			}else{
				if((flags&O_TRUNC)&&(flags&(O_RDWR|O_WRONLY)))
					f |= 16;
				n = _OPEN(path, f);
			}
		}else{
			va_start(va, flags);
			mode = va_arg(va, int);
			va_end(va);
			n = _CREATE(path, f, mode&0777);
		}
		if(n < 0)
			_syserrno();
	}else{
		if((flags&O_TRUNC)&&(flags&(O_RDWR|O_WRONLY)))
			f |= 16;
		n = _OPEN(path, f);
		if(n < 0)
			_syserrno();
	}
	if(n < 0 && (flags&O_ACCMODE) != O_RDONLY && (errno == EPERM || errno == EACCES)){	/* 9space: POSIX's error for writing to a directory */
		struct stat st;
		int e;

		e = errno;
		errno = stat(path, &st) == 0 && S_ISDIR(st.st_mode) ? EISDIR : e;
	}
	if(n >= OPEN_MAX){
		_CLOSE(n);
		errno = ENFILE;
		return -1;
	}
	if(n >= 0){
		fi = &_fdinfo[n];
		fi->flags = FD_ISOPEN;
		if(flags&O_CLOEXEC)	/* GCC port */
			fi->flags |= FD_CLOEXEC;
		fi->oflags = flags&(O_ACCMODE|O_NONBLOCK|O_APPEND);
		fi->uid = -2;
		fi->gid = -2;
		fi->name = malloc(strlen(path)+1);
		if(fi->name)
			strcpy(fi->name, path);
		if(fi->oflags&O_APPEND)
			_SEEK(n, 0, 2);
		if(flags&O_DIRECTORY){	/* GCC port */
			struct stat st;

			if(fstat(n, &st) < 0 || !S_ISDIR(st.st_mode)){
				close(n);
				errno = ENOTDIR;
				return -1;
			}
		}
	}
	return n;
}
