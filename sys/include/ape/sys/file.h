/*
 * 9space: BSD's flock for APE (ap/gnu/flock.c), by the kernel's file locks
 * (dup(3)): between the processes of this machine, held by the open file
 * (dups and forked processes share it), free at its last close.
 */
#ifndef _SYS_FILE_H
#define _SYS_FILE_H

#ifdef __cplusplus
extern "C" {
#endif

#define LOCK_SH	1
#define LOCK_EX	2
#define LOCK_NB	4
#define LOCK_UN	8

extern int flock(int, int);

#ifdef __cplusplus
}
#endif

#endif
