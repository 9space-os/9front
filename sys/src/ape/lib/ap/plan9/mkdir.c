#include "lib.h"
#include <sys/stat.h>
#include <errno.h>
#include "sys9.h"

/*
 * 9space: created with OEXCL, so that an existing name is an error (EEXIST)
 * however it came there.  The stat before it left a window: a directory
 * another proc made in between turned the create into an open with OTRUNC
 * (the kernel's namec), and a directory opened so is "permission denied",
 * EPERM: SQLite's dotfile locks (a lock is a mkdir) took two connections
 * locking at once for SQLITE_PERM instead of SQLITE_BUSY (Servo's
 * IndexedDB, app.element.io).
 */
int
mkdir(const char *name, mode_t mode)
{
	int n;
	struct stat st;

	if(stat(name, &st)==0) {
		errno = EEXIST;
		return -1;
	}
	n = _CREATE(name, OEXCL, 0x80000000|(mode&0777));
	if(n < 0)
		_syserrno();
	else{
		_CLOSE(n);
		n = 0;
	}
	return n;
}
