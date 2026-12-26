#ifndef __UTMP_H
#define __UTMP_H
#pragma lib "/$M/lib/ape/libap.a"

/* 9space: login_tty alone (ap/gnu/openpty.c): Plan 9 keeps no record of logins */
#ifdef __cplusplus
extern "C" {
#endif

extern int	login_tty(int);

#ifdef __cplusplus
}
#endif

#endif
