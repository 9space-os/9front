#ifndef __PTY_H
#define __PTY_H
#pragma lib "/$M/lib/ape/libap.a"

/* 9space: openpty and forkpty (ap/gnu/openpty.c) */
#include <sys/types.h>
#include <sys/ioctl.h>
#include <termios.h>

#ifdef __cplusplus
extern "C" {
#endif

extern int	openpty(int *, int *, char *, const struct termios *, const struct winsize *);
extern pid_t	forkpty(int *, char *, const struct termios *, const struct winsize *);

#ifdef __cplusplus
}
#endif

#endif
