#ifndef __TYPES_H
#define __TYPES_H

#pragma lib "/$M/lib/ape/libap.a"
/* 9space: the whole of a file's identity (9front's APE: 16 bits each, so
 * files' numbers collided: qid.path cut to 16 bits); ino_t is qid.path,
 * dev_t is (type<<16)|dev (dirtostat.c) */
typedef	unsigned long long	ino_t;
typedef	unsigned int	dev_t;
typedef	long long		off_t;
typedef unsigned short	mode_t;
typedef short		uid_t;
typedef short		gid_t;
typedef short		nlink_t;
typedef int		pid_t;
typedef int		id_t;	/* 9space: waitid's */

#ifndef _SIZE_T
#define _SIZE_T
typedef unsigned long size_t;
#endif
#ifndef _SSIZE_T
#define _SSIZE_T
typedef long ssize_t;
#endif

#ifndef _TIME_T
#define _TIME_T
typedef long time_t;
#endif

#ifdef _BSD_EXTENSION
#ifndef _CADDR_T
#define _CADDR_T
typedef char * caddr_t;
#endif
#ifndef _FD_SET_T
#define _FD_SET_T
/* also cf <select.h> */
typedef struct fd_set {
	long fds_bits[3];
} fd_set;
#define FD_SET(n,p)	((p)->fds_bits[(n)>>5] |= (1 << ((n) &0x1f)))
#define FD_CLR(n,p)	((p)->fds_bits[(n)>>5] &= ~(1 << ((n) &0x1f)))
#define FD_ISSET(n,p)	((p)->fds_bits[(n)>>5] & (1 << ((n) &0x1f)))
#define FD_ZERO(p)	((p)->fds_bits[0] =0, (p)->fds_bits[1] =0, (p)->fds_bits[2] =0)
#ifndef FD_SETSIZE
#define FD_SETSIZE	96
#endif
#endif
#endif

#if defined(__GNUC__) || defined(_APE_GNU)
/* GCC port: the types of POSIX APE has not had: clockid_t (clock_gettime,
 * ap/gnu/c99time.c) and useconds_t (usleep); 9space: suseconds_t, the
 * type of struct timeval's tv_usec (long, as <sys/time.h> has it) */
typedef int clockid_t;
typedef unsigned int useconds_t;
typedef long suseconds_t;
#endif
#endif /* __TYPES_H */
