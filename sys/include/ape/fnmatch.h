/*
 * 9space: POSIX's <fnmatch.h> (libap: musl's src/regex/fnmatch.c, UTF-8; MIT,
 * /sys/src/ape/lib/musl/COPYRIGHT); its values
 */
#ifndef __APE_FNMATCH_H
#define __APE_FNMATCH_H

#ifdef __cplusplus
extern "C" {
#endif

#define FNM_PATHNAME	0x1
#define FNM_NOESCAPE	0x2
#define FNM_PERIOD	0x4
#define FNM_LEADING_DIR	0x8	/* GNU's */
#define FNM_CASEFOLD	0x10	/* GNU's */
#define FNM_FILE_NAME	FNM_PATHNAME
#define FNM_NOMATCH	1
#define FNM_NOSYS	(-1)

extern int	fnmatch(const char *, const char *, int);

#ifdef __cplusplus
}
#endif
#endif
