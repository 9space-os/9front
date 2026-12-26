#include "lib.h"
#include "sys9.h"
#include <sys/types.h>
#include <sys/stat.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>
#include "dir.h"

/*
 * 9space: the owner and group of d to be set; an id of -1, or the one st
 * has already, is no change. 0: none at all, -1: an error
 */
static int
owners(struct stat *st, uid_t owner, gid_t group, Dir *d)
{
	int num, n;

	_nulldir(d);
	n = 0;
	if(owner != (uid_t)-1 && owner != st->st_uid){
		d->uid = nil;
		num = owner;
		if(!_getpw(&num, &d->uid, 0)){
			errno = EINVAL;
			return -1;
		}
		n = 1;
	}
	if(group != (gid_t)-1 && group != st->st_gid){
		d->gid = nil;
		num = group;
		if(!_getpw(&num, &d->gid, 0)){
			errno = EINVAL;
			return -1;
		}
		n = 1;
	}
	return n;
}

int
chown(const char *path, uid_t owner, gid_t group)
{
	struct stat st;
	Dir d;
	int n;

	if(stat(path, &st) < 0)
		return -1;
	if((n = owners(&st, owner, group, &d)) <= 0)
		return n;
	if(_dirwstat(path, &d) < 0){
		_syserrno();
		return -1;
	}
	return 0;
}

int
fchown(int fd, uid_t owner, gid_t group)
{
	struct stat st;
	Dir d;
	int n;

	if(fstat(fd, &st) < 0)
		return -1;
	if((n = owners(&st, owner, group, &d)) <= 0)
		return n;
	if(_dirfwstat(fd, &d) < 0){
		_syserrno();
		return -1;
	}
	return 0;
}
