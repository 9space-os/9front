/* 9space: kencc's; with gcc libap has musl's (../../musl, sys/src/build/gen/genmusl.py), exact to the last bit or nearly */
#ifndef __GNUC_MINOR__
#include <math.h>
/*
 * floor and ceil-- greatest integer <= arg
 * (resp least >=)
 */

double
floor(double d)
{
	double fract;

	if(d < 0) {
		fract = modf(-d, &d);
		if(fract != 0.0)
			d += 1;
		d = -d;
	} else
		modf(d, &d);
	return d;
}

double
ceil(double d)
{
	return -floor(-d);
}
#endif
