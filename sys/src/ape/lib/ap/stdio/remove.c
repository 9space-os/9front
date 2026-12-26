/*
 * pANS stdio -- remove
 */
#include "iolib.h"
#include <errno.h>
#include <unistd.h>
int remove(const char *f){
	if(unlink((char *)f) == 0)
		return 0;
	return errno == EISDIR ? rmdir(f) : -1;	/* 9space: a directory, as POSIX */
}
