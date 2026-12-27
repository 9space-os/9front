#include "apetest.h"

/*
 * 9space: the logged-in user is known to getpwuid and getpwnam, with
 * /adm/users or without it (gefs: run.rc runs "-pw" with /adm hidden), as
 * foot and others look up their own user for the shell and home
 */
CASE(getpw, "getlogin, getpwuid, getpwnam")
{
	struct passwd *p;
	char *l, name[64];
	uid_t uid;

	l = getlogin();
	check("getlogin", l != NULL, "null");
	if(l == NULL)
		return;
	snprintf(name, sizeof name, "%s", l);
	uid = getuid();
	p = getpwuid(uid);
	check("getpwuid(getuid()) is the logged-in user", p != NULL && strcmp(p->pw_name, name) == 0,
		"%s", p ? p->pw_name : "null");
	if(p != NULL)
		check("with its home and rc", strncmp(p->pw_dir, "/usr/", 5) == 0 &&
			strcmp(p->pw_dir+5, name) == 0 && strcmp(p->pw_shell, "/bin/rc") == 0,
			"%s %s", p->pw_dir, p->pw_shell);
	p = getpwnam(name);
	check("getpwnam(getlogin()) has getuid's uid", p != NULL && p->pw_uid == uid,
		"%d", p ? (int)p->pw_uid : -1);
}

/* 9space: getgrnam_r and getgrgid_r: getgrnam's group, all of it in the caller's buffer */
static int
samegroup(struct group *g, struct group *h, char *buf, size_t n)
{
	int i;

#define IN(p) ((char *)(p) >= buf && (char *)(p) < buf + n)
	if(strcmp(g->gr_name, h->gr_name) != 0 || g->gr_gid != h->gr_gid ||
	    !IN(g->gr_name) || !IN(g->gr_passwd) || !IN(g->gr_mem))
		return 0;
	for(i = 0; h->gr_mem[i] != NULL; i++)
		if(g->gr_mem[i] == NULL || !IN(g->gr_mem[i]) || strcmp(g->gr_mem[i], h->gr_mem[i]) != 0)
			return 0;
#undef IN
	return g->gr_mem[i] == NULL;
}

CASE(getgr, "getgrgid, getgrnam, getgroups")
{
	struct group g, *h, *res;
	char buf[4096];
	char *name;
	int e, fd;

	name = getlogin();

	h = getgrnam(name);
	check("getgrnam(getlogin())", h != NULL, "no group");
	if(h != NULL){
		e = getgrnam_r(name, &g, buf+1, sizeof buf-1, &res);
		check("getgrnam_r", e == 0 && res == &g && samegroup(&g, h, buf+1, sizeof buf-1), "error %d", e);
		e = getgrgid_r(h->gr_gid, &g, buf, sizeof buf, &res);
		check("getgrgid_r", e == 0 && res == &g && samegroup(&g, getgrnam(name), buf, sizeof buf), "error %d", e);
		e = getgrnam_r(name, &g, buf, 9, &res);
		check("getgrnam_r: a buffer too small", e == ERANGE && res == NULL, "error %d", e);
	}
	res = &g;
	e = getgrnam_r("no such group", &g, buf, sizeof buf, &res);
	check("getgrnam_r: no such group", e == 0 && res == NULL, "error %d", e);
	fd = open("/dev/null", O_RDONLY|O_NOFOLLOW);
	check("open with O_NOFOLLOW", fd >= 0, "errno %d", errno);
	if(fd >= 0)
		close(fd);
}

ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, getpw);
	ATF_TP_ADD_TC(tp, getgr);
	return atf_no_error();
}
