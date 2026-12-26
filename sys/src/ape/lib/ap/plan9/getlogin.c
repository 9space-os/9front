#include "lib.h"
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include "sys9.h"
#include "dir.h"

char *
getlogin_r(char *user, int len)
{
	char name[32];
	Dir *dir;

	snprintf(name, sizeof(name), "/proc/%d/status", _procpid());
	if((dir = _dirstat(name)) == nil){
		_syserrno();
		return NULL;
	}
	snprintf(user, len, "%s", dir->uid);
	free(dir);
	return user;
}

/*
 * 9space: POSIX's form, <unistd.h>'s getlogin_r for gcc and clang: 0,
 * ERANGE if the name does not fit, or the error of reading the proc's
 * status
 */
int
__posix_getlogin_r(char *buf, size_t len)
{
	char name[64];
	size_t n;

	if(getlogin_r(name, sizeof name) == NULL)
		return errno;
	n = strlen(name);
	if(n >= len)
		return ERANGE;
	memcpy(buf, name, n+1);
	return 0;
}

char *
getlogin(void)
{
	static char buf[NAME_MAX+1];

	return getlogin_r(buf, sizeof buf);
}
