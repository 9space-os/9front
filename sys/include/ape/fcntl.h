#ifndef __FCNTL_H
#define __FCNTL_H
#ifndef _POSIX_SOURCE
   This header file is not defined in pure ANSI
#endif
#pragma lib "/$M/lib/ape/libap.a"

#include	<sys/types.h>

#define	O_RDONLY 0
#define	O_WRONLY 1
#define	O_RDWR	 2
#define O_ACCMODE	0x003
#define O_NONBLOCK	0x004
#define O_APPEND	0x008
#define O_CREAT		0x100
#define O_TRUNC		0x200
#define O_EXCL		0x400
#define O_NOCTTY	0x800
#define O_DSYNC		0x1000
#define	O_RSYNC		0x2000
#define O_SYNC		0x4000

#define	F_DUPFD		0	/* Duplicate fildes */
#define	F_GETFD		1	/* Get fildes flags */
#define	F_SETFD		2	/* Set fildes flags */
#define	F_GETFL		3	/* Get file flags */
#define	F_SETFL		4	/* Set file flags */
#define	F_GETLK		5	/* Get file lock */
#define	F_SETLK		6	/* Set file lock */
#define	F_SETLKW	7	/* Set file lock and wait */
#define	F_DUPFD_CLOEXEC	1030	/* 9front-ng: F_DUPFD, the new one closed on exec (POSIX.1-2008) */
/* 9front-ng: a memfd's seals (Linux's; gnu/mman.c: kept within the process) */
#define	F_ADD_SEALS	1033
#define	F_GET_SEALS	1034
#define	F_SEAL_SEAL	0x0001
#define	F_SEAL_SHRINK	0x0002
#define	F_SEAL_GROW	0x0004
#define	F_SEAL_WRITE	0x0008
#define	F_SEAL_FUTURE_WRITE	0x0010

#define FD_CLOEXEC	1

struct flock {
	short	l_type;
	short	l_whence;
	off_t	l_start;
	off_t	l_len;
	pid_t	l_pid;
};

#define F_RDLCK		1	/* shared or read lock */
#define F_UNLCK		2	/* unlock */
#define F_WRLCK		3	/* exclusive or write lock */

#ifdef __cplusplus
extern "C" {
#endif

extern int fcntl(int, int, ...);
extern int open(const char *, int, ...);
extern int creat(const char *, mode_t);

#ifdef __cplusplus
}
#endif

#if defined(__GNUC__) || defined(_APE_GNU)
/* GCC port: POSIX.1-2008's *at functions (ap/gnu/at.c: openat; fstatat and
 * fchmodat in <sys/stat.h>, unlinkat and fchownat in <unistd.h>),
 * posix_fallocate (ap/gnu/posix.c); O_CLOEXEC: open marks the descriptor
 * FD_CLOEXEC, O_DIRECTORY fails with ENOTDIR on what is not a directory
 * (plan9/open.c). AT_SYMLINK_NOFOLLOW and O_NOFOLLOW change nothing (no
 * symbolic links) */
#define AT_FDCWD	(-100)
#define AT_SYMLINK_NOFOLLOW	0x100
#define AT_REMOVEDIR	0x200
#ifndef O_CLOEXEC
#define O_CLOEXEC	0x8000
#endif
#ifndef O_DIRECTORY
#define O_DIRECTORY	0x10000
#endif
#ifndef O_NOFOLLOW
#define O_NOFOLLOW	0
#endif
#ifdef __cplusplus
extern "C" {
#endif
extern int	openat(int, const char *, int, ...);
extern int	posix_fallocate(int, off_t, off_t);
#ifdef __cplusplus
}
#endif
#endif
#endif
