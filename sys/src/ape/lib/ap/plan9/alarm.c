#include "lib.h"
#include <unistd.h>
#include "sys9.h"

unsigned int
alarm(unsigned seconds)
{
	long ms;

	if(seconds > 2147483)	/* 9space: alarm(2) counts milliseconds in 32 bits */
		seconds = 2147483;
	ms = _ALARM(seconds*1000);
	return ms <= 0 ? 0 : (ms+999)/1000;	/* 9space: it said milliseconds */
}
