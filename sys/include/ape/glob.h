/*
 * 9space: POSIX's <glob.h> (libap: ap/gnu/glob.c); layout and values of musl's (MIT,
 * /sys/src/ape/lib/musl/COPYRIGHT)
 */
#ifndef __APE_GLOB_H
#define __APE_GLOB_H

#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct {
	size_t	gl_pathc;	/* the paths found */
	char	**gl_pathv;
	size_t	gl_offs;	/* GLOB_DOOFFS: empty places before them */
	int	__dummy1;
	void	*__dummy2[5];
} glob_t;

#define GLOB_ERR	0x01
#define GLOB_MARK	0x02
#define GLOB_NOSORT	0x04
#define GLOB_DOOFFS	0x08
#define GLOB_NOCHECK	0x10
#define GLOB_APPEND	0x20
#define GLOB_NOESCAPE	0x40
#define GLOB_PERIOD	0x80
#define GLOB_TILDE	0x1000
#define GLOB_TILDE_CHECK	0x4000

#define GLOB_NOSPACE	1
#define GLOB_ABORTED	2
#define GLOB_NOMATCH	3
#define GLOB_NOSYS	4

extern int	glob(const char *, int, int (*)(const char *, int), glob_t *);
extern void	globfree(glob_t *);

#ifdef __cplusplus
}
#endif
#endif
