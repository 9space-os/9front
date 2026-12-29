#include "apetest.h"

static int
fmtis(const char *f, struct tm *tm, const char *want)
{
	char buf[200];

	buf[0] = 0;
	strftime(buf, sizeof buf, f, tm);
	check("strftime", strcmp(buf, want) == 0, "%s gives '%s', not '%s'", f, buf, want);
	return 0;
}

CASE(time, "clocks, strftime, strptime, timegm")
{
	struct tm tm, tb;
	time_t t, u;
	char *e, buf[100];

	setenv("TZ", "CET-1CEST,M3.5.0,M10.5.0/3", 1);
	tzset();
	check("TZ: timezone, tzname", timezone == -3600 && daylight == 1 && strcmp(tzname[0], "CET") == 0 && strcmp(tzname[1], "CEST") == 0, "%ld %d %s %s", timezone, daylight, tzname[0], tzname[1]);
	t = 1782000000;		/* 2026-06-21 00:00:00 UTC */
	localtime_r(&t, &tm);
	fmtis("%F %T %z %Z|%G-W%V-%u|%C|%D|%e", &tm, "2026-06-21 02:00:00 +0200 CEST|2026-W25-7|20|06/21/26|21");
	u = mktime(&tm);
	check("mktime, summer", u == t && tm.tm_isdst == 1, "%ld, not %ld", (long)u, (long)t);
	t = 1798761599;		/* 2026-12-31 23:59:59 UTC */
	localtime_r(&t, &tm);
	fmtis("%Y-%m-%d %H:%M:%S %Z %j", &tm, "2027-01-01 00:59:59 CET 001");
	memset(&tm, 0, sizeof tm);
	tm.tm_year = 126;
	tm.tm_mon = 2;
	tm.tm_mday = 29;
	tm.tm_hour = 3;
	tm.tm_isdst = -1;
	u = mktime(&tm);
	check("mktime at the change", u == 1774746000, "%ld", (long)u);
	setenv("TZ", "US/Eastern", 1);
	tzset();
	t = 1782000000;
	localtime_r(&t, &tm);
	fmtis("%F %T %z %Z", &tm, "2026-06-20 20:00:00 -0400 EDT");
	setenv("TZ", "UTC", 1);
	tzset();
	t = -1;
	localtime_r(&t, &tm);
	u = mktime(&tm);
	fmtis("%F %T", &tm, "1969-12-31 23:59:59");
	check("mktime of -1", u == -1 && tm.tm_wday == 3, "%ld, day %d", (long)u, tm.tm_wday);
	check("asctime", strcmp(asctime_r(&tm, buf), "Wed Dec 31 23:59:59 1969\n") == 0, "%s", buf);
	memset(&tb, 0, sizeof tb);
	e = strptime("Thu, 25 Dec 2026 18:30:05", "%a, %d %b %Y %H:%M:%S", &tb);
	check("strptime", e != NULL && *e == 0 && tb.tm_year == 126 && tb.tm_mon == 11 && tb.tm_mday == 25 && tb.tm_hour == 18 && tb.tm_sec == 5, "%s", e == NULL ? "nil" : e);
	unsetenv("TZ");
	tzset();
	{
		volatile double mz = -0.0, m1 = -1.0;

		check("atan2 of zeros", atan2(0.0, mz) == M_PI && atan2(mz, m1) == -M_PI && signbit(atan2(mz, 0.0)), "%g %g", atan2(0.0, mz), atan2(mz, m1));
	}
}

static double
since(clockid_t id, struct timespec *t)
{
	struct timespec n;

	clock_gettime(id, &n);
	return n.tv_sec - t->tv_sec + (n.tv_nsec - t->tv_nsec)/1e9;
}

CASE(nanosleep, "clock_nanosleep: relative, until a time, errors")
{
	static clockid_t ids[] = {CLOCK_REALTIME, CLOCK_MONOTONIC};
	struct timespec t0, ts;
	double d;
	int i, r;

	for(i = 0; i < 2; i++){
		ts.tv_sec = 0;
		ts.tv_nsec = 50000000;
		clock_gettime(ids[i], &t0);
		r = clock_nanosleep(ids[i], 0, &ts, NULL);
		d = since(ids[i], &t0);
		check("50 ms", r == 0 && d > 0.045 && d < 2, "%d, %g s", r, d);
		clock_gettime(ids[i], &t0);
		ts = t0;
		ts.tv_nsec += 950000000;	/* the sum carries */
		if(ts.tv_nsec >= 1000000000){
			ts.tv_nsec -= 1000000000;
			ts.tv_sec++;
		}
		r = clock_nanosleep(ids[i], TIMER_ABSTIME, &ts, NULL);
		d = since(ids[i], &ts);
		check("until a time", r == 0 && d >= 0 && d < 2, "%d, %g s after it", r, d);
		r = clock_nanosleep(ids[i], TIMER_ABSTIME, &t0, NULL);
		check("a time gone by", r == 0 && since(ids[i], &ts) < 2, "%d", r);
	}
	ts.tv_sec = 0;
	ts.tv_nsec = 1000000000;
	errno = 0;
	check("EINVAL is returned, not in errno", clock_nanosleep(CLOCK_REALTIME, 0, &ts, NULL) == EINVAL
		&& clock_nanosleep(99, 0, &t0, NULL) == EINVAL && errno == 0, "errno %d", errno);
}

ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, time);
	ATF_TP_ADD_TC(tp, nanosleep);
	return atf_no_error();
}
