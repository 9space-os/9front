#include "lib.h"
#include <sys/stat.h>
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include "sys9.h"

typedef long long vlong;
typedef unsigned int ulong;	/* GCC port: was unsigned long, 32 bits with kencc */
typedef unsigned long long uvlong;
#include "../../../../../include/tos.h"	/* GCC port: was "/sys/include/tos.h", a Plan 9 absolute path */

/* 9space: the first thread's proc, once there are others (gnu/pthread.c) */
int _leaderpid;

/* 9space: the calling thread's own proc: for /proc, and to send it a note */
int
_procpid(void)
{
	return _tos->pid;
}

/* 9space: the program's: the same in all its threads, as POSIX has it (what fork gave the parent) */
pid_t
getpid(void)
{
	return _leaderpid != 0 ? _leaderpid : _tos->pid;
}
