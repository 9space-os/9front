/*
 * 9space: flock (sys/file.h) and lockf (unistd.h), by the kernel's file
 * locks (plan9/filelock.c, dup(3)).
 */
/* as APE's own (sys/src/ape/lib/ap/plan9/mkfile) */
#define _PLAN9_SOURCE
#include "../plan9/lib.h"
#include <errno.h>
#include <string.h>
#include <unistd.h>
#include <sys/file.h>

int
flock(int fd, int op)
{
	char cmd[16];

	if(fd < 0 || fd >= OPEN_MAX || !(_fdinfo[fd].flags & FD_ISOPEN)){
		errno = EBADF;
		return -1;
	}
	strcpy(cmd, "flock ");
	switch(op & ~LOCK_NB){
	case LOCK_SH:
		strcat(cmd, "sh");
		break;
	case LOCK_EX:
		strcat(cmd, "ex");
		break;
	case LOCK_UN:
		strcat(cmd, "un");
		break;
	default:
		errno = EINVAL;
		return -1;
	}
	if(op & LOCK_NB)
		strcat(cmd, " nb");
	return _filelock(fd, cmd, 0, 0);
}

int
lockf(int fd, int op, off_t len)
{
	struct flock lk;

	memset(&lk, 0, sizeof lk);
	lk.l_type = F_WRLCK;
	lk.l_whence = SEEK_CUR;
	lk.l_len = len;
	switch(op){
	case F_ULOCK:
		lk.l_type = F_UNLCK;
		/* fall through */
	case F_TLOCK:
		return fcntl(fd, F_SETLK, &lk);
	case F_LOCK:
		return fcntl(fd, F_SETLKW, &lk);
	case F_TEST:
		if(fcntl(fd, F_GETLK, &lk) < 0)
			return -1;
		if(lk.l_type == F_UNLCK)
			return 0;
		errno = EAGAIN;
		return -1;
	}
	errno = EINVAL;
	return -1;
}
