/*
 * 9space: the calendar and the time zones of gcc's APE (kencc's programs have
 * ../plan9/ctime.c, ../gen/mktime.c, ../posix/tzset.c). The conversions are
 * musl's (../../musl/src/time), strftime and strptime too.
 * The zone, as POSIX's: the variable TZ, in POSIX's form (CET-1CEST,M3.5.0,M10.5.0/3)
 * or the name of a zone of /adm/timezone (US/Eastern is US_Eastern there);
 * without TZ Plan 9's: /env/timezone, a table of the same form.
 * The parser of POSIX's form and the rules are musl's __tz.c's (MIT licence:
 * ../../musl/COPYRIGHT).
 */
#define _REENTRANT_SOURCE
#define _LOCK_EXTENSION
#define _PLAN9_SOURCE
#define _RESEARCH_SOURCE
#include "../plan9/lib.h"
#include "../plan9/sys9.h"
#include <errno.h>
#include <lock.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

/* musl's */
extern int	__month_to_secs(int, int);
extern long long	__year_to_secs(long long, int *);
extern long long	__tm_to_secs(const struct tm *);
extern int	__secs_to_tm(long long, struct tm *);

enum {
	Namelen = 32,
	Npairs = 200,
	Tabsize = 4096,
};

typedef struct Zone Zone;
struct Zone {
	char	name[2][Namelen];	/* standard, daylight saving */
	long	off[2];		/* seconds east of UTC */
	int	hasdst;
	int	table;		/* pairs are given, not the rules */
	long long	pairs[Npairs];	/* begin and end, in standard time; 0 ends them */
	int	r0[5], r1[5];	/* POSIX's rules */
};

static const char utc[] = "UTC";
static Zone zone;
static char tzold[256];		/* the TZ zone is of; "" with havezone: none was set */
static int havezone;
static Lock lk;

char *tzname[2] = { zone.name[0], zone.name[1] };
long timezone;
long altzone;
int daylight;

static int
getint(const char **p)
{
	unsigned x;

	for(x = 0; **p >= '0' && **p <= '9'; (*p)++)
		x = 10*x + **p-'0';
	return x;
}

static int
getoff(const char **p)
{
	int neg, off;

	neg = **p == '-';
	if(**p == '-' || **p == '+')
		++*p;
	off = 3600*getint(p);
	if(**p == ':'){
		++*p;
		off += 60*getint(p);
		if(**p == ':'){
			++*p;
			off += getint(p);
		}
	}
	return neg ? -off : off;
}

static void
getrule(const char **p, int rule[5])
{
	int r, i;

	r = rule[0] = **p;
	if(r != 'M'){
		if(r == 'J')
			++*p;
		else
			rule[0] = 0;
		rule[1] = getint(p);
	}else
		for(i = 1; i <= 3 && **p != 0; i++){
			++*p;
			rule[i] = getint(p);
		}
	if(**p == '/'){
		++*p;
		rule[4] = getoff(p);
	}else
		rule[4] = 7200;
}

static void
getname(char *d, const char **p)
{
	int i, c;

	i = 0;
	if(**p == '<'){
		++*p;
		for(; **p != 0 && **p != '>'; ++*p)
			if(i < Namelen-1)
				d[i++] = **p;
		if(**p != 0)
			++*p;
	}else
		for(; c = **p | 32, c >= 'a' && c <= 'z'; ++*p)
			if(i < Namelen-1)
				d[i++] = **p;
	d[i] = 0;
}

/* POSIX's form; 0 if s is not */
static int
posixzone(Zone *z, const char *s)
{
	getname(z->name[0], &s);
	if(z->name[0][0] == 0)
		return 0;
	if(*s != '+' && *s != '-' && (*s < '0' || *s > '9')){
		if(*s != 0 || (strcmp(z->name[0], "UTC") != 0 && strcmp(z->name[0], "GMT") != 0))
			return 0;
	}else
		z->off[0] = -getoff(&s);
	getname(z->name[1], &s);
	z->off[1] = z->off[0];
	if(z->name[1][0] != 0){
		z->hasdst = 1;
		if(*s == '+' || *s == '-' || (*s >= '0' && *s <= '9'))
			z->off[1] = -getoff(&s);
		else
			z->off[1] = z->off[0] + 3600;
		if(*s != ',')
			s = ",M3.2.0,M11.1.0";	/* no rules: the ones everybody takes */
	}
	if(*s == ',')
		s++, getrule(&s, z->r0);
	if(*s == ',')
		s++, getrule(&s, z->r1);
	return 1;
}

/* Plan 9's table: name offset name offset, then the pairs; 0 if there is none in file */
static int
tablezone(Zone *z, const char *file)
{
	static char buf[Tabsize];	/* with lk */
	char *p, *e, *f[4];
	int fd, i, n, r;

	if((fd = _OPEN(file, 0|32)) < 0)	/* OREAD|OCEXEC */
		return 0;
	for(n = 0; n < Tabsize-1; n += r)
		if((r = _READ(fd, buf+n, Tabsize-1-n)) <= 0)
			break;
	_CLOSE(fd);
	buf[n] = 0;
	p = buf;
	for(i = 0; i < 4; i++){
		p += strspn(p, " \t\n");
		f[i] = p;
		p += strcspn(p, " \t\n");
		if(p == f[i])
			return 0;
		if(*p != 0)
			*p++ = 0;
	}
	if(strlen(f[0]) >= Namelen || strlen(f[2]) >= Namelen)
		return 0;
	strcpy(z->name[0], f[0]);
	z->off[0] = strtol(f[1], NULL, 10);
	strcpy(z->name[1], f[2]);
	z->off[1] = strtol(f[3], NULL, 10);
	z->table = 1;
	for(i = 0; i < Npairs-2; i++){
		z->pairs[i] = strtoll(p, &e, 10);
		if(e == p || z->pairs[i] == 0)
			break;
		p = e;
	}
	z->pairs[i & ~1] = 0;
	z->hasdst = z->pairs[0] != 0;
	if(!z->hasdst){
		z->name[1][0] = 0;
		z->off[1] = z->off[0];
	}
	return 1;
}

/* with lk: the zone, if TZ is another than before, or anew */
static void
setzone(int anew)
{
	static Zone z;
	char path[300], *p;
	const char *s;

	s = getenv("TZ");
	if(havezone && !anew && (s == NULL ? tzold[0] == 0 : strcmp(s[0] != 0 ? s : utc, tzold) == 0))
		return;
	memset(&z, 0, sizeof z);
	if(s == NULL){
		tzold[0] = 0;
		if(!tablezone(&z, "/env/timezone")){
			memset(&z, 0, sizeof z);
			strcpy(z.name[0], "GMT");
		}
	}else{
		if(*s == 0)
			s = utc;
		if(strlen(s) >= sizeof tzold)
			s = utc;
		strcpy(tzold, s);
		if(*s == ':')
			s++;
		else if(posixzone(&z, s))
			s = NULL;
		if(s != NULL){
			memset(&z, 0, sizeof z);
			snprintf(path, sizeof path, "/adm/timezone/%s", s);
			for(p = path + strlen("/adm/timezone/"); *p != 0; p++)
				if(*p == '/')
					*p = '_';
			if(*s == 0 || *s == '.' || !tablezone(&z, path)){
				memset(&z, 0, sizeof z);
				strcpy(z.name[0], utc);
			}
		}
	}
	zone = z;
	havezone = 1;
	if(!zone.hasdst)
		strcpy(zone.name[1], zone.name[0]);	/* tzname[1], as elsewhere */
	timezone = -zone.off[0];
	altzone = -zone.off[1];
	daylight = zone.hasdst;
}

/* a rule in a year as seconds since the epoch */
static long long
rulesecs(const int *rule, long long year)
{
	static const char mdays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
	int leap, x, m, n, days, wday;
	long long t;

	t = __year_to_secs(year, &leap);
	if(rule[0] != 'M'){
		x = rule[1];
		if(rule[0] == 'J' && (x < 60 || !leap))
			x--;
		t += 86400LL*x;
	}else{
		m = rule[1];
		if(m < 1 || m > 12)
			m = 1;
		n = rule[2];
		t += __month_to_secs(m-1, leap);
		wday = (int)((t + 4*86400) % (7*86400)) / 86400;
		if(wday < 0)
			wday += 7;
		days = rule[3] - wday;
		if(days < 0)
			days += 7;
		if(n == 5 && days+28 >= mdays[m-1] + (m == 2 && leap))
			n = 4;
		t += 86400LL*(days + 7*(n-1));
	}
	return t + rule[4];
}

/* with lk: whether daylight saving time is in effect at t, UTC's or (local) the zone's clock's */
static int
indst(long long t, int local)
{
	long long y, t0, t1, *p;

	if(!zone.hasdst)
		return 0;
	if(zone.table){
		/* the pairs are in standard time; the clock says dst when one ends */
		if(!local)
			t += zone.off[0];
		for(p = zone.pairs; p[0] != 0; p += 2)
			if(t >= p[0] && t < p[1] + (local ? zone.off[1]-zone.off[0] : 0))
				return 1;
		return 0;
	}
	y = t/31556952 + 70;
	while(__year_to_secs(y, NULL) > t)
		y--;
	while(__year_to_secs(y+1, NULL) < t)
		y++;
	t0 = rulesecs(zone.r0, y);
	t1 = rulesecs(zone.r1, y);
	if(!local){
		t0 -= zone.off[0];
		t1 -= zone.off[1];
	}
	if(t0 < t1)
		return t >= t0 && t < t1;
	return !(t >= t1 && t < t0);
}

static void
zoneof(long long t, int local, struct tm *tm, long *opp)
{
	int d;

	lock(&lk);
	setzone(0);
	d = indst(t, local);
	tm->tm_isdst = d;
	tm->tm_gmtoff = zone.off[d];
	tm->tm_zone = tzname[d];
	if(opp != NULL)
		*opp = zone.off[!d];
	unlock(&lk);
}

/* strftime's %Z: a struct tm of the program's own making has any pointer there */
const char*
__tm_to_tzname(const struct tm *tm)
{
	const char *p;

	p = tm->tm_zone;
	lock(&lk);
	setzone(0);
	if(p != utc && p != tzname[0] && p != tzname[1])
		p = tzname[tm->tm_isdst > 0];	/* APE's programs know no tm_zone */
	unlock(&lk);
	return p;
}

void
tzset(void)
{
	lock(&lk);
	setzone(1);
	unlock(&lk);
}

struct tm*
gmtime_r(const time_t *t, struct tm *tm)
{
	if(__secs_to_tm(*t, tm) < 0){
		errno = EOVERFLOW;
		return NULL;
	}
	tm->tm_isdst = 0;
	tm->tm_gmtoff = 0;
	tm->tm_zone = utc;
	return tm;
}

struct tm*
localtime_r(const time_t *t, struct tm *tm)
{
	struct tm z;

	/* years beyond an int's: no search for the zone's year */
	if(*t < -67768040609740800LL || *t > 67768036191676799LL){
		errno = EOVERFLOW;
		return NULL;
	}
	zoneof(*t, 0, &z, NULL);
	if(__secs_to_tm((long long)*t + z.tm_gmtoff, tm) < 0){
		errno = EOVERFLOW;
		return NULL;
	}
	tm->tm_isdst = z.tm_isdst;
	tm->tm_gmtoff = z.tm_gmtoff;
	tm->tm_zone = z.tm_zone;
	return tm;
}

struct tm*
gmtime(const time_t *t)
{
	static struct tm tm;

	return gmtime_r(t, &tm);
}

struct tm*
localtime(const time_t *t)
{
	static struct tm tm;

	return localtime_r(t, &tm);
}

time_t
mktime(struct tm *tm)
{
	struct tm new;
	long long t;
	time_t r;
	long opp;

	t = __tm_to_secs(tm);
	zoneof(t, 1, &new, &opp);
	if(tm->tm_isdst >= 0 && new.tm_isdst != (tm->tm_isdst > 0))
		t -= opp - new.tm_gmtoff;
	t -= new.tm_gmtoff;
	r = t;
	if(r != t || localtime_r(&r, &new) == NULL){
		errno = EOVERFLOW;
		return (time_t)-1;
	}
	*tm = new;
	return r;
}

time_t
timegm(struct tm *tm)
{
	struct tm new;
	long long t;
	time_t r;

	t = __tm_to_secs(tm);
	r = t;
	if(r != t || gmtime_r(&r, &new) == NULL){
		errno = EOVERFLOW;
		return (time_t)-1;
	}
	*tm = new;
	return r;
}

char*
asctime_r(const struct tm *tm, char *buf)
{
	static const char day[] = "SunMonTueWedThuFriSat???";
	static const char mon[] = "JanFebMarAprMayJunJulAugSepOctNovDec???";

	/* 26 bytes are the caller's: a year of more than four digits does not fit */
	if(snprintf(buf, 26, "%.3s %.3s%3d %.2d:%.2d:%.2d %d\n",
	    day + 3*((unsigned)tm->tm_wday < 7 ? tm->tm_wday : 7),
	    mon + 3*((unsigned)tm->tm_mon < 12 ? tm->tm_mon : 12),
	    tm->tm_mday, tm->tm_hour, tm->tm_min, tm->tm_sec, 1900 + tm->tm_year) >= 26){
		errno = EOVERFLOW;
		return NULL;
	}
	return buf;
}

char*
asctime(const struct tm *tm)
{
	static char buf[26];

	return asctime_r(tm, buf);
}

char*
ctime_r(const time_t *t, char *buf)
{
	struct tm tm;

	return localtime_r(t, &tm) == NULL ? NULL : asctime_r(&tm, buf);
}

char*
ctime(const time_t *t)
{
	struct tm *tm;

	return (tm = localtime(t)) == NULL ? NULL : asctime(tm);
}
