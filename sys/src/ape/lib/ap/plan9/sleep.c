#include "lib.h"
#include <unistd.h>
#include <time.h>
#include "sys9.h"

unsigned int
sleep(unsigned int secs)
{
	time_t t0, t;
	unsigned int n, left;

	/* 9space: long times in parts; what is left when a signal ends it (it said the time that had passed) */
	for(left = secs; left > 0; left -= n){
		n = left > 1000000 ? 1000000 : left;
		t0 = time(0);
		if(_SLEEP(n*1000) < 0){
			t = time(0)-t0;
			return t >= n ? left-n : left-t;
		}
	}
	return 0;
}
