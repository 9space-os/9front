#define _PLAN9_SOURCE
#include "../plan9/lib.h"
#include <sys/types.h>
#include <errno.h>
#include <time.h>
#include "../plan9/sys9.h"

extern long long _NSEC(void);	/* plan9/9nsec.c */

/*
 * 9space: EINTR and the time that is left when a signal ends it, long times in
 * parts (it had no errno, rem 0, and milliseconds in 32 bits)
 */
int
nanosleep(const struct timespec *req, struct timespec *rem)	/* GCC port: types as in the prototype, kencc ignored the difference */
{
	long long left, ms, t0, now;

	if(req->tv_nsec < 0 || req->tv_nsec >= 1000000000 || req->tv_sec < 0){
		errno = EINVAL;
		return -1;
	}
	t0 = _NSEC();
	left = req->tv_sec > 9000000000LL ? 9000000000000000000LL : req->tv_sec*1000000000LL + req->tv_nsec;
	t0 = left > 9000000000000000000LL-t0 ? 9000000000000000000LL : t0+left;	/* the end */
	do{
		ms = (left + 999999)/1000000;
		if(ms > 1000000000)
			ms = 1000000000;
		if(_SLEEP(ms) < 0){
			now = _NSEC();
			left = t0 > now ? t0 - now : 0;
			if(rem){
				rem->tv_sec = left/1000000000;
				rem->tv_nsec = left%1000000000;
			}
			errno = EINTR;
			return -1;
		}
		left -= ms*1000000;
	}while(left > 0);
	return 0;
}
