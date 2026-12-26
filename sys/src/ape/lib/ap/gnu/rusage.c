/*
 * getrusage (POSIX): the process's times, or its exited children's, from
 * /dev/cputime (cons(3), milliseconds; times(3) of APE). Plan 9 counts nothing
 * else of struct rusage: 0.
 */
#include <errno.h>
#include <string.h>
#include <sys/times.h>
#include <sys/resource.h>

static struct timeval
ms(clock_t t)
{
	struct timeval tv;

	tv.tv_sec = t/1000;
	tv.tv_usec = t%1000*1000;
	return tv;
}

int
getrusage(int who, struct rusage *r)
{
	struct tms t;

	if(who != RUSAGE_SELF && who != RUSAGE_CHILDREN){
		errno = EINVAL;
		return -1;
	}
	memset(r, 0, sizeof *r);
	times(&t);
	if(who == RUSAGE_SELF){
		r->ru_utime = ms(t.tms_utime);
		r->ru_stime = ms(t.tms_stime);
	}else{
		r->ru_utime = ms(t.tms_cutime);
		r->ru_stime = ms(t.tms_cstime);
	}
	return 0;
}
