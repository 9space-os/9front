#ifndef __WAIT_H
#define __WAIT_H

#ifndef __TYPES_H
#include <sys/types.h>
#endif

#pragma lib "/$M/lib/ape/libap.a"

/* flag bits for third argument of waitpid */
#define WNOHANG		0x1
#define WUNTRACED	0x2
/* 9space: waitid's */
#define WSTOPPED	0x2
#define WEXITED		0x4
#define WCONTINUED	0x8
#define WNOWAIT		0x1000000
#define CLD_EXITED	1
#define CLD_KILLED	2
#define CLD_DUMPED	3

typedef enum { P_ALL, P_PID, P_PGID } idtype_t;

/* macros for examining status returned */
#ifndef WIFEXITED
#define WIFEXITED(s)	(((s) & 0xFF) == 0)
#define WEXITSTATUS(s)	((s>>8)&0xFF)
#define WIFSIGNALED(s)	(((s) & 0xFF) != 0)
#define WTERMSIG(s)	((s) & 0xFF)
#define WIFSTOPPED(s)	(0)
#define WSTOPSIG(s)	(0)
#endif

#ifdef __cplusplus
extern "C" {
#endif

pid_t wait(int *);
pid_t waitpid(pid_t, int *, int);
struct __siginfo;	/* siginfo_t, <signal.h> */
int waitid(idtype_t, id_t, struct __siginfo *, int);
#ifdef _BSD_EXTENSION
struct rusage;
pid_t wait3(int *, int, struct rusage *);
pid_t wait4(pid_t, int *, int, struct rusage *);
#endif

#ifdef __cplusplus
}
#endif

#if defined(__GNUC__) || defined(_APE_GNU)
/* GCC port: wait3 and wait4 (libap has them) with a complete struct rusage,
 * which APE declares only with _BSD_EXTENSION */
#include <sys/time.h>
#include <sys/resource.h>
#ifndef _BSD_EXTENSION
#ifdef __cplusplus
extern "C" {
#endif
pid_t	wait3(int *, int, struct rusage *);
pid_t	wait4(pid_t, int *, int, struct rusage *);
#ifdef __cplusplus
}
#endif
#endif
#endif
#endif
