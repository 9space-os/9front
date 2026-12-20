#ifndef __STAT_H
#define __STAT_H

#ifndef __TYPES_H
#include <sys/types.h>
#endif

#pragma lib "/$M/lib/ape/libap.a"

/*
 * stat structure, used by stat(2) and fstat(2)
 */
struct	stat {
	dev_t	st_dev;
	ino_t	st_ino;
	mode_t 	st_mode;
	nlink_t	st_nlink;
	uid_t 	st_uid;
	gid_t 	st_gid;
	dev_t	st_rdev;
	off_t	st_size;
	time_t	st_atime;
	time_t	st_mtime;
	time_t	st_ctime;
};

#define	S__MASK		     0170000
#ifdef _RESEARCH_SOURCE
#define S_ISLNK(m)	(((m)&S__MASK) == 0120000)
#endif
#define S_ISREG(m)	(((m)&S__MASK) == 0100000)
#define S_ISDIR(m)	(((m)&S__MASK) == 0040000)
#define S_ISCHR(m)	(((m)&S__MASK) == 0020000)
#define S_ISBLK(m)	(((m)&S__MASK) == 0060000)
#define S_ISFIFO(m)	(((m)&S__MASK) == 0010000)

#define	S_ISUID	04000		/* set user id on execution */
#define	S_ISGID	02000		/* set group id on execution */
#define	S_IRWXU	00700		/* read, write, execute: owner */
#define	S_IRUSR	00400		/* read permission: owner */
#define	S_IWUSR	00200		/* write permission: owner */
#define	S_IXUSR	00100		/* execute permission: owner */
#define	S_IRWXG	00070		/* read, write, execute: group */
#define	S_IRGRP	00040		/* read permission: group */
#define	S_IWGRP	00020		/* write permission: group */
#define	S_IXGRP	00010		/* execute permission: group */
#define	S_IRWXO	00007		/* read, write, execute: other */
#define	S_IROTH	00004		/* read permission: other */
#define	S_IWOTH	00002		/* write permission: other */
#define	S_IXOTH	00001		/* execute permission: other */

#ifdef _BSD_EXTENSION
#define S_IFMT S__MASK
#define S_IFDIR 0040000
#define S_IFCHR 0020000
#define S_IFBLK 0060000
#define S_IFREG 0100000
#define S_IFIFO 0010000
#define S_IFLNK 0120000
#define S_IFSOCK 0140000	/* 9space: a socket's own (was S_IFIFO's: fstat tells them apart) */
#endif

#ifdef __cplusplus
extern "C" {
#endif

extern mode_t umask(mode_t);
extern int mkdir(const char *, mode_t);
extern int mkfifo(const char *, mode_t);
extern int stat(const char *, struct stat *);
extern int fstat(int, struct stat *);
extern int chmod(const char *, mode_t);

#ifdef _POSIX_SOURCE
#pragma lib "/$M/lib/ape/libbsd.a"
extern int	lstat(const char *, struct stat *);	/* POSIX; libbsd */
#endif

#ifdef __cplusplus
}
#endif

#if defined(__GNUC__) || defined(_APE_GNU)
/* GCC port: <sys/stat.h> as POSIX has it: fchmod (libap), the
 * S_IF* file types APE has only with _BSD_EXTENSION (the same values), S_ISLNK
 * (only _RESEARCH_SOURCE; 9front has no symbolic links), S_ISSOCK (9space:
 * fstat of a socket's descriptor, libbsd's, says S_IFSOCK; none in the file
 * system), mkfifoat, fstatat and fchmodat (ap/gnu/at.c) */
#ifdef __cplusplus
extern "C" {
#endif
extern int	fchmod(int, mode_t);
extern int	mkfifoat(int, const char *, mode_t);
extern int	fstatat(int, const char *, struct stat *, int);
extern int	fchmodat(int, const char *, mode_t, int);
#ifdef __cplusplus
}
#endif
#ifndef S_IFMT
#define S_IFMT	S__MASK
#define S_IFDIR	0040000
#define S_IFCHR	0020000
#define S_IFBLK	0060000
#define S_IFREG	0100000
#define S_IFIFO	0010000
#define S_IFLNK	0120000
#define S_IFSOCK 0140000
#endif
#ifndef S_ISLNK
#define S_ISLNK(m)	(((m)&S__MASK) == 0120000)
#endif
#ifndef S_ISSOCK
#define S_ISSOCK(m)	(((m)&S__MASK) == 0140000)
#endif
#endif
#endif
