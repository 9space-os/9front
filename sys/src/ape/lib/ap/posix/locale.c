#include	<locale.h>
#include	<limits.h>
#include	<string.h>

static struct lconv Clocale = {
	".",		/* decimal_point */
	"",		/* thousands_sep */
	"",		/* grouping */
	"",		/* int_curr_symbol */
	"",		/* currency_symbol */
	"",		/* mon_decimal_point */
	"",		/* mon_thousands_sep */
	"",		/* mon_grouping */
	"",		/* positive_sign */
	"",		/* negative_sign */
	CHAR_MAX,	/* int_frac_digits */
	CHAR_MAX,	/* frac_digits */
	CHAR_MAX,	/* p_cs_precedes */
	CHAR_MAX,	/* p_sep_by_space */
	CHAR_MAX,	/* n_cs_precedes */
	CHAR_MAX,	/* n_sep_by_space */
	CHAR_MAX,	/* p_sign_posn */
	CHAR_MAX,	/* n_sign_posn */
	CHAR_MAX,	/* int_p_cs_precedes */
	CHAR_MAX,	/* int_n_cs_precedes */
	CHAR_MAX,	/* int_p_sep_by_space */
	CHAR_MAX,	/* int_n_sep_by_space */
	CHAR_MAX,	/* int_p_sign_posn */
	CHAR_MAX,	/* int_n_sign_posn */
};

/*
 * 9space: the locales' names as musl's: "" (the environment's) is C.UTF-8, as APE's
 * multibyte functions are UTF-8 whatever the locale; LC_MESSAGES; LC_ALL
 * of categories that differ is their names with ; between, and is
 * accepted back.
 */
static char *localename[] = {"C", "C.UTF-8"};
static short catlocale[7] = {0, 0, 0, 0, 0, 0, 0};
	/* indices into localename  for categories LC_ALL (unused), LC_COLLATE, etc. */

#define ASIZE(a) (sizeof(a)/sizeof(a[0]))

/* the index of the name of n bytes, or -1 */
static int
findlocale(const char *s, int n)
{
	int c;

	if(n == 0)
		return 1;
	if(n == 5 && strncmp(s, "POSIX", 5) == 0)
		return 0;
	for(c=0; c<ASIZE(localename); c++)
		if(strlen(localename[c]) == n && strncmp(s, localename[c], n) == 0)
			return c;
	return -1;
}

static char *
allname(void)
{
	static char buf[ASIZE(catlocale)*8];
	int i;

	for(i=2; i<ASIZE(catlocale); i++)
		if(catlocale[i] != catlocale[1])
			break;
	if(i == ASIZE(catlocale))
		return localename[catlocale[1]];
	buf[0] = 0;
	for(i=1; i<ASIZE(catlocale); i++){
		if(i > 1)
			strcat(buf, ";");
		strcat(buf, localename[catlocale[i]]);
	}
	return buf;
}

char *
setlocale(int category, const char *locale)
{
	short new[ASIZE(catlocale)];
	const char *e;
	int c, i;

	if(category < 0 || category >= ASIZE(catlocale))
		return 0;
	if(category != LC_ALL){
		if(locale){
			c = findlocale(locale, strlen(locale));
			if(c < 0)
				return 0;
			catlocale[category] = c;
		}
		return localename[catlocale[category]];
	}
	if(locale){
		if(strchr(locale, ';') == 0){
			c = findlocale(locale, strlen(locale));
			if(c < 0)
				return 0;
			for(i=1; i<ASIZE(catlocale); i++)
				new[i] = c;
		}else
			for(i=1; i<ASIZE(catlocale); i++){
				e = strchr(locale, ';');
				if((e == 0) != (i == ASIZE(catlocale)-1))
					return 0;
				if(e == 0)
					e = locale + strlen(locale);
				c = findlocale(locale, e-locale);
				if(c < 0)
					return 0;
				new[i] = c;
				locale = e+1;
			}
		for(i=1; i<ASIZE(catlocale); i++)
			catlocale[i] = new[i];
	}
	return allname();
}

struct lconv *
localeconv(void)
{
	/* BUG: posix says look at environment variables
         * to set locale "", but we just make it the same
	 * as C, always.
	 */
	return &Clocale;
}

