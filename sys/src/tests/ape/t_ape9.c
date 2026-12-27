/*
 * Plan 9's sources under APE (sys/src/ape/lib/9's libc.h, as libdraw's):
 * getenv as Plan 9's, the /env file read now and a copy the caller frees
 * (newwindow.c and scroll.c free it); a list's NULs as blanks; none for
 * what is not there.
 */
#define _PLAN9_SOURCE
#include <libc.h>
#include <atf-c.h>

static void
setenv9(char *name, char *val, int n)
{
	char path[64];
	int fd;

	snprint(path, sizeof path, "/env/%s", name);
	if((fd = create(path, OWRITE, 0666)) < 0)
		atf_tc_fail("create %s", path);
	write(fd, val, n);
	close(fd);
}

ATF_TC(getenv);
ATF_TC_HEAD(getenv, tc)
{
	atf_tc_set_md_var(tc, "descr", "getenv as Plan 9's");
}
ATF_TC_BODY(getenv, tc)
{
	char *s;
	int i;

	/* set after the start: APE's own getenv does not see it */
	setenv9("ape9one", "one", 3);
	s = getenv("ape9one");
	ATF_CHECK_MSG(s != nil && strcmp(s, "one") == 0, "/env read now: %s", s);
	free(s);
	/* freed and read again, many times (the old one gave the environment's string) */
	for(i = 0; i < 1000; i++){
		s = getenv("ape9one");
		if(s == nil || strcmp(s, "one") != 0)
			break;
		free(s);
	}
	ATF_CHECK_MSG(i == 1000, "a copy each time, freed: broke at %d", i);
	setenv9("ape9list", "a\0b\0c\0", 6);
	s = getenv("ape9list");
	ATF_CHECK_MSG(s != nil && strcmp(s, "a b c") == 0, "a list's NULs as blanks: %s", s);
	free(s);
	s = getenv("ape9none");
	ATF_CHECK_MSG(s == nil, "none for what is not there: %s", s);
}

ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, getenv);
	return atf_no_error();
}
