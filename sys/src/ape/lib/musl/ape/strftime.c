/*
 * 9space: musl's strftime for APE: one locale, C (musl's is the thread's,
 * in a struct APE's threads do not have), its names here.
 */
#include <langinfo.h>
#include "locale_impl.h"
#undef CURRENT_LOCALE
#define CURRENT_LOCALE ((locale_t)0)

static const char timestr[] =
	"Sun\0Mon\0Tue\0Wed\0Thu\0Fri\0Sat\0"
	"Sunday\0Monday\0Tuesday\0Wednesday\0Thursday\0Friday\0Saturday\0"
	"Jan\0Feb\0Mar\0Apr\0May\0Jun\0Jul\0Aug\0Sep\0Oct\0Nov\0Dec\0"
	"January\0February\0March\0April\0May\0June\0July\0August\0"
	"September\0October\0November\0December\0"
	"AM\0PM\0%a %b %e %T %Y\0%m/%d/%y\0%H:%M:%S\0%I:%M:%S %p\0\0\0%m/%d/%y\0"
	"0123456789\0%a %b %e %T %Y\0%H:%M:%S";

/* the names strftime and strptime ask for: LC_TIME's, in <langinfo.h>'s order */
char *
__musl_langinfo(nl_item item)
{
	const char *s;
	int i;

	i = item - ABDAY_1;
	if (i < 0 || i > ERA_T_FMT - ABDAY_1)
		return "";
	for (s = timestr; i > 0; i--)
		while (*s++)
			;
	return (char *)s;
}

#define __nl_langinfo_l(item, loc)	__musl_langinfo(item)
#include "../src/time/strftime.c"
