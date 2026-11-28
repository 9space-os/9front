#include <u.h>
#include <libc.h>
_Noreturn void
abort(void)
{
	while(*(int volatile*)0)	/* GCC port: volatile: abort is _Noreturn, so gcc took the loop's end for unreachable and dropped the read, leaving an endless loop */
		;
}
