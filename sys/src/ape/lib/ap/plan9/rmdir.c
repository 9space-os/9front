#include "lib.h"
#include <errno.h>
#include <unistd.h>
#include <stdlib.h>
#include "sys9.h"
#include "dir.h"

extern void _searcherrno(const char*);	/* unlink.c */

int
rmdir(const char *path)
{
	Dir *d;
	int n;

	n = 0;
	/* 9space: a directory alone (remove(2) took a file too) */
	if((d = _dirstat(path)) != nil){
		n = (d->mode & DMDIR) == 0;
		free(d);
		if(n){
			errno = ENOTDIR;
			return -1;
		}
	}
	_dotfix();
	if(_REMOVE(path) < 0) {
		_syserrno();
		_searcherrno(path);
		n = -1;
	}
	return n;
}
