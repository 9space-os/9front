/* 9space: kencc's; with gcc libap has musl's (../../musl, sys/src/build/gen/genmusl.py), exact to the last bit or nearly */
#ifndef __GNUC_MINOR__
#include <math.h>

double
fabs(double arg)
{

	if(arg < 0)
		return -arg;
	return arg;
}
#endif
