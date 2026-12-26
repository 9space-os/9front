/* 9space: kencc's; with gcc libap has musl's (../../musl, sys/src/build/gen/genmusl.py), exact to the last bit or nearly */
#ifndef __GNUC_MINOR__
#include <math.h>

double
fmin(double a, double b)
{
	if(isNaN(a))
		return b;
	if(isNaN(b))
		return a;
	return a < b ? a : b;
}
#endif
