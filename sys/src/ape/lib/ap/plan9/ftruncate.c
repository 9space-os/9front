#include "lib.h"
#include <stdlib.h>
#include <sys/types.h>
#include <unistd.h>
#include <errno.h>
#include "dir.h"

extern int __shmtruncate(int, off_t);

int
ftruncate(int fd, off_t length)
{
	Dir d, *f;
	int r;

	if(length < 0){
		errno = EINVAL;
		return -1;
	}
	/* 9front-ng: a shared memory object (gnu/mman.c): a segment, sized once */
	if((r = __shmtruncate(fd, length)) != -2)
		return r;
	/* 9space: a pipe or connection has no length (its wstat took it without a word) */
	if((f = _dirfstat(fd)) != nil){
		r = f->type;
		free(f);
		if(r == '|' || r == 'I'){
			errno = EINVAL;
			return -1;
		}
	}
	_nulldir(&d);
	d.length = length;
	if(_dirfwstat(fd, &d) < 0){
		_syserrno();
		return -1;
	}
	return 0;
}
