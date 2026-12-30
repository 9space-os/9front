/*
 * 9space: POSIX's <spawn.h> (libap: ap/gnu/spawn.c), with POSIX.1-2024's addchdir and
 * addfchdir. Not there: the scheduling parameters (9front has other priorities).
 */
#ifndef __APE_SPAWN_H
#define __APE_SPAWN_H

#include <sys/types.h>
#include <signal.h>

#ifdef __cplusplus
extern "C" {
#endif

#define POSIX_SPAWN_RESETIDS	0x01
#define POSIX_SPAWN_SETPGROUP	0x02
#define POSIX_SPAWN_SETSIGDEF	0x04
#define POSIX_SPAWN_SETSIGMASK	0x08
#define POSIX_SPAWN_USEVFORK	0x40	/* GNU's; no difference here */
#define POSIX_SPAWN_SETSID	0x80

typedef struct {
	int	__flags;
	pid_t	__pgrp;
	sigset_t	__def;
	sigset_t	__mask;
	void	*__pad[8];
} posix_spawnattr_t;

typedef struct {
	void	*__first;
	void	*__last;
	void	*__pad[8];
} posix_spawn_file_actions_t;

extern int	posix_spawn(pid_t *, const char *, const posix_spawn_file_actions_t *,
		const posix_spawnattr_t *, char *const [], char *const []);
extern int	posix_spawnp(pid_t *, const char *, const posix_spawn_file_actions_t *,
		const posix_spawnattr_t *, char *const [], char *const []);

extern int	posix_spawnattr_init(posix_spawnattr_t *);
extern int	posix_spawnattr_destroy(posix_spawnattr_t *);
extern int	posix_spawnattr_setflags(posix_spawnattr_t *, short);
extern int	posix_spawnattr_getflags(const posix_spawnattr_t *, short *);
extern int	posix_spawnattr_setpgroup(posix_spawnattr_t *, pid_t);
extern int	posix_spawnattr_getpgroup(const posix_spawnattr_t *, pid_t *);
extern int	posix_spawnattr_setsigmask(posix_spawnattr_t *, const sigset_t *);
extern int	posix_spawnattr_getsigmask(const posix_spawnattr_t *, sigset_t *);
extern int	posix_spawnattr_setsigdefault(posix_spawnattr_t *, const sigset_t *);
extern int	posix_spawnattr_getsigdefault(const posix_spawnattr_t *, sigset_t *);

extern int	posix_spawn_file_actions_init(posix_spawn_file_actions_t *);
extern int	posix_spawn_file_actions_destroy(posix_spawn_file_actions_t *);
extern int	posix_spawn_file_actions_addopen(posix_spawn_file_actions_t *, int, const char *, int, mode_t);
extern int	posix_spawn_file_actions_addclose(posix_spawn_file_actions_t *, int);
extern int	posix_spawn_file_actions_adddup2(posix_spawn_file_actions_t *, int, int);
extern int	posix_spawn_file_actions_addchdir(posix_spawn_file_actions_t *, const char *);
extern int	posix_spawn_file_actions_addfchdir(posix_spawn_file_actions_t *, int);
/* the names from before POSIX had them */
extern int	posix_spawn_file_actions_addchdir_np(posix_spawn_file_actions_t *, const char *);
extern int	posix_spawn_file_actions_addfchdir_np(posix_spawn_file_actions_t *, int);

#ifdef __cplusplus
}
#endif
#endif
