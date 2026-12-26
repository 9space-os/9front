/* 9space: kencc's; with gcc libap has musl's (../../musl, sys/src/build/gen/genmusl.py), exact to the last bit or nearly */
#ifndef __GNUC_MINOR__
#include <math.h>

/*
	tanh(arg) computes the hyperbolic tangent of its floating
	point argument.

	sinh and cosh are called except for large arguments, which
	would cause overflow improperly.
 */

double
tanh(double arg)
{

	if(arg < 0) {
		arg = -arg;
		if(arg > 21)
			return -1;
		return -sinh(arg)/cosh(arg);
	}
	if(arg > 21)
		return 1;
	return sinh(arg)/cosh(arg);
}
#endif
