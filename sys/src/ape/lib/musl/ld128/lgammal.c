/*
 * lgammal over FreeBSD's lgammal_r (e_lgammal_r.c here), with musl's
 * signgam, as musl's src/math/lgammal.c makes it for the other formats.
 * 9space, MIT licence (README here).
 */
#include <math.h>

extern int __signgam;
long double lgammal_r(long double, int *);

long double
lgammal(long double x)
{
	return lgammal_r(x, &__signgam);
}
