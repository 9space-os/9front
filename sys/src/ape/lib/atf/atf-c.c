/*
 * atf-c(3)'s interface for tests under APE, with atfrun(1)'s protocol, as
 * /sys/src/libatf/atf.c has it for native programs: the result file gets a
 * line "check: ..." for each check that failed, then the result.  It is
 * opened for each line, so that no descriptor of ours is among the test's,
 * and a check in a forked child counts too.
 */
#include <errno.h>
#include <fcntl.h>
#include <regex.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <atf-c.h>

struct atf_var {
	char *name, *value;
	struct atf_var *next;
};

/* what the case says will happen from here on */
enum { Epass, Efail, Edeath, Etimeout };

static struct atf_var *config;
static const char *resfile;
static pid_t casepid;
static int expect;
static char why[256];
static long nok, nfail;		/* all threads' */
static long nxfail, nxfail1;	/* failed as expected: ever, since the last atf_tc_expect_fail */

static void finish(void) ATF_DEFS_ATTRIBUTE_NORETURN;

static void
nomem(void)
{
	fprintf(stderr, "atf: out of memory\n");
	exit(1);
}

static char *
vformat(const char *fmt, va_list arg)
{
	char *s;

	if (vasprintf(&s, fmt, arg) < 0)
		nomem();
	return s;
}

static struct atf_var *
lookup(struct atf_var *v, const char *name)
{
	for (; v != NULL; v = v->next)
		if (strcmp(v->name, name) == 0)
			return v;
	return NULL;
}

/* takes value */
static void
set(struct atf_var **list, const char *name, char *value)
{
	struct atf_var *v;

	v = lookup(*list, name);
	if (v != NULL) {
		free(v->value);
		v->value = value;
		return;
	}
	while (*list != NULL)
		list = &(*list)->next;
	v = malloc(sizeof *v);
	if (v == NULL || (v->name = strdup(name)) == NULL)
		nomem();
	v->value = value;
	v->next = NULL;
	*list = v;
}

/* one line, a newline in it is a blank */
static void
result(const char *kind, const char *text)
{
	char buf[1024];
	int e, fd, i, n;

	e = errno;
	n = snprintf(buf, sizeof buf - 1, "%s%s%s", kind, text != NULL ? ": " : "", text != NULL ? text : "");
	if (n > (int)sizeof buf - 2)
		n = sizeof buf - 2;
	for (i = 0; i < n; i++)
		if (buf[i] == '\n')
			buf[i] = ' ';
	buf[n++] = '\n';
	if (resfile == NULL)
		write(1, buf, n);
	else if ((fd = open(resfile, O_WRONLY)) < 0)
		fprintf(stderr, "atf: %s: %s\n", resfile, strerror(errno));
	else {
		lseek(fd, 0, SEEK_END);
		write(fd, buf, n);
		close(fd);
	}
	errno = e;
}

/* the case broke its promise (atf_tc_expect_...) */
static void
unexpected(const char *what)
{
	char buf[512];

	snprintf(buf, sizeof buf, "%s: %s", what, why);
	result("failed", buf);
	exit(1);
}

static void
checkexpect(void)
{
	switch (expect) {
	case Efail:
		if (nxfail1 == 0)
			unexpected("expected to fail, but did not");
		break;
	case Edeath:
		unexpected("expected to end, but went on");
	case Etimeout:
		unexpected("expected to hang, but went on");
	}
}

static void
finish(void)
{
	char buf[64];

	checkexpect();
	if (nfail > 0) {
		snprintf(buf, sizeof buf, "%ld of %ld checks", nfail, nok + nfail);
		result("failed", buf);
		exit(1);
	}
	if (nxfail > 0) {
		result("expected_failure", why);
		exit(0);
	}
	snprintf(buf, sizeof buf, "%ld", nok);
	result("passed", buf);
	exit(0);
}

static void
failed(int require, const char *text)
{
	if (expect == Efail) {
		__atomic_add_fetch(&nxfail, 1, __ATOMIC_RELAXED);
		__atomic_add_fetch(&nxfail1, 1, __ATOMIC_RELAXED);
		fprintf(stderr, "expected: %s\n", text);
	} else {
		__atomic_add_fetch(&nfail, 1, __ATOMIC_RELAXED);
		result("check", text);
	}
	if (!require)
		return;
	/* a forked child ends itself only; its line made the case fail */
	if (getpid() != casepid)
		exit(1);
	/* what was expected has happened, or it does not matter any more */
	if (expect != Efail)
		expect = Epass;
	finish();
}

static void
vfailed(int require, const char *file, size_t line, const char *fmt, va_list arg)
{
	char *s, *t;
	const char *p;
	int e;

	e = errno;
	s = vformat(fmt, arg);
	if (file != NULL) {
		p = strrchr(file, '/');
		if (asprintf(&t, "%s:%zu: %s", p != NULL ? p + 1 : file, line, s) < 0)
			nomem();
		free(s);
		s = t;
	}
	failed(require, s);
	free(s);
	errno = e;
}

void
atf_tc_holds(void)
{
	__atomic_add_fetch(&nok, 1, __ATOMIC_RELAXED);
}

void
atf_tc_fail_check(const char *file, const size_t line, const char *fmt, ...)
{
	va_list arg;

	va_start(arg, fmt);
	vfailed(0, file, line, fmt, arg);
	va_end(arg);
}

void
atf_tc_fail_requirement(const char *file, const size_t line, const char *fmt, ...)
{
	va_list arg;

	va_start(arg, fmt);
	vfailed(1, file, line, fmt, arg);
	va_end(arg);
	abort();	/* not reached */
}

void
atf_tc_fail(const char *fmt, ...)
{
	va_list arg;

	va_start(arg, fmt);
	vfailed(1, NULL, 0, fmt, arg);
	va_end(arg);
	abort();	/* not reached */
}

void
atf_tc_fail_nonfatal(const char *fmt, ...)
{
	va_list arg;

	va_start(arg, fmt);
	vfailed(0, NULL, 0, fmt, arg);
	va_end(arg);
}

static void
checkerrno(int require, const char *file, size_t line, int want, const char *expr, bool ok)
{
	int got;
	char *s;

	got = errno;
	if (ok && got == want) {
		atf_tc_holds();
		return;
	}
	if (asprintf(&s, ok ? "%s:%zu: errno %d (%s), not %d, after %s" : "%s:%zu: errno %d (%s), not %d, and not true: %s",
	    strrchr(file, '/') != NULL ? strrchr(file, '/') + 1 : file, line, got, strerror(got), want, expr) < 0)
		nomem();
	failed(require, s);
	free(s);
	errno = got;
}

void
atf_tc_check_errno(const char *file, const size_t line, const int want, const char *expr, const bool ok)
{
	checkerrno(0, file, line, want, expr, ok);
}

void
atf_tc_require_errno(const char *file, const size_t line, const int want, const char *expr, const bool ok)
{
	checkerrno(1, file, line, want, expr, ok);
}

void
atf_tc_pass(void)
{
	finish();
}

void
atf_tc_skip(const char *fmt, ...)
{
	va_list arg;

	va_start(arg, fmt);
	result("skipped", vformat(fmt, arg));
	va_end(arg);
	exit(0);
}

void
atf_tc_require_prog(const char *prog)
{
	char *path, *p, *s;

	if (prog[0] == '/') {
		if (access(prog, X_OK) < 0)
			atf_tc_skip("no program %s", prog);
		return;
	}
	path = getenv("PATH");
	path = strdup(path != NULL && path[0] ? path : "/bin");
	if (path == NULL)
		nomem();
	for (p = strtok(path, ":"); p != NULL; p = strtok(NULL, ":")) {
		if (asprintf(&s, "%s/%s", p, prog) < 0)
			nomem();
		if (access(s, X_OK) == 0) {
			free(s);
			free(path);
			return;
		}
		free(s);
	}
	atf_tc_fail("no program %s in the path", prog);
}

static void
expecting(int what, const char *fmt, va_list arg)
{
	char *s;

	checkexpect();
	expect = what;
	nxfail1 = 0;
	s = vformat(fmt, arg);
	snprintf(why, sizeof why, "%s", s);
	free(s);
}

void
atf_tc_expect_pass(void)
{
	checkexpect();
	expect = Epass;
}

void
atf_tc_expect_fail(const char *fmt, ...)
{
	va_list arg;

	va_start(arg, fmt);
	expecting(Efail, fmt, arg);
	va_end(arg);
}

/* the rest: the line is the result unless another comes after it */
void
atf_tc_expect_exit(const int status, const char *fmt, ...)
{
	va_list arg;

	(void)status;
	va_start(arg, fmt);
	expecting(Edeath, fmt, arg);
	va_end(arg);
	result("expected_exit", why);
}

void
atf_tc_expect_signal(const int sig, const char *fmt, ...)
{
	va_list arg;

	(void)sig;
	va_start(arg, fmt);
	expecting(Edeath, fmt, arg);
	va_end(arg);
	result("expected_signal", why);
}

void
atf_tc_expect_death(const char *fmt, ...)
{
	va_list arg;

	va_start(arg, fmt);
	expecting(Edeath, fmt, arg);
	va_end(arg);
	result("expected_death", why);
}

void
atf_tc_expect_timeout(const char *fmt, ...)
{
	va_list arg;

	va_start(arg, fmt);
	expecting(Etimeout, fmt, arg);
	va_end(arg);
	result("expected_timeout", why);
}

atf_error_t
atf_tc_set_md_var(atf_tc_t *tc, const char *name, const char *fmt, ...)
{
	va_list arg;

	va_start(arg, fmt);
	set(&tc->vars, name, vformat(fmt, arg));
	va_end(arg);
	return atf_no_error();
}

const char *
atf_tc_get_ident(const atf_tc_t *tc)
{
	return tc->ident;
}

bool
atf_tc_has_md_var(const atf_tc_t *tc, const char *name)
{
	return lookup(tc->vars, name) != NULL;
}

const char *
atf_tc_get_md_var(const atf_tc_t *tc, const char *name)
{
	struct atf_var *v;

	v = lookup(tc->vars, name);
	return v != NULL ? v->value : NULL;
}

bool
atf_tc_has_config_var(const atf_tc_t *tc, const char *name)
{
	(void)tc;
	return lookup(config, name) != NULL;
}

const char *
atf_tc_get_config_var_wd(const atf_tc_t *tc, const char *name, const char *def)
{
	struct atf_var *v;

	(void)tc;
	v = lookup(config, name);
	return v != NULL ? v->value : def;
}

const char *
atf_tc_get_config_var(const atf_tc_t *tc, const char *name)
{
	if (!atf_tc_has_config_var(tc, name))
		atf_tc_fail("no variable %s (atfrun -v)", name);
	return atf_tc_get_config_var_wd(tc, name, NULL);
}

bool
atf_tc_get_config_var_as_bool(const atf_tc_t *tc, const char *name)
{
	const char *s;

	s = atf_tc_get_config_var(tc, name);
	if (strcmp(s, "yes") == 0 || strcmp(s, "true") == 0)
		return true;
	if (strcmp(s, "no") == 0 || strcmp(s, "false") == 0)
		return false;
	atf_tc_fail("variable %s: neither yes nor no: %s", name, s);
}

bool
atf_tc_get_config_var_as_bool_wd(const atf_tc_t *tc, const char *name, const bool def)
{
	return atf_tc_has_config_var(tc, name) ? atf_tc_get_config_var_as_bool(tc, name) : def;
}

long
atf_tc_get_config_var_as_long(const atf_tc_t *tc, const char *name)
{
	const char *s;
	char *e;
	long n;

	s = atf_tc_get_config_var(tc, name);
	n = strtol(s, &e, 10);
	if (e == s || *e != 0)
		atf_tc_fail("variable %s: not a number: %s", name, s);
	return n;
}

long
atf_tc_get_config_var_as_long_wd(const atf_tc_t *tc, const char *name, const long def)
{
	return atf_tc_has_config_var(tc, name) ? atf_tc_get_config_var_as_long(tc, name) : def;
}

atf_error_t
atf_tp_add_tc(atf_tp_t *tp, atf_tc_t *tc)
{
	set(&tc->vars, "ident", strdup(tc->ident));
	if (tc->head != NULL)
		tc->head(tc);
	if (tc->cleanup != NULL)
		set(&tc->vars, "has.cleanup", strdup("true"));
	tc->next = NULL;
	*tp->last = tc;
	tp->last = &tc->next;
	return atf_no_error();
}

static int
usage(const char *prog)
{
	fprintf(stderr, "usage: %s -l | [-r resultfile] [-s srcdir] [-v name=value] case[:cleanup]\n", prog);
	return 2;
}

static void
list(atf_tc_t *tc)
{
	struct atf_var *v;
	char *p;

	printf("Content-Type: application/X-atf-tp; version=\"1\"\n");
	for (; tc != NULL; tc = tc->next) {
		printf("\n");
		for (v = tc->vars; v != NULL; v = v->next) {
			for (p = v->value; *p != 0; p++)
				if (*p == '\n')
					*p = ' ';
			printf("%s: %s\n", v->name, v->value);
		}
	}
}

int
atf_tp_main(int argc, char **argv, atf_error_t (*add)(atf_tp_t *))
{
	atf_tp_t tp;
	atf_tc_t *tc;
	atf_error_t err;
	const char *prog;
	char *p, *dir;
	int c, lflag;

	prog = argv[0];
	/* atfrun starts us by an absolute path: our directory, for the test's files */
	dir = strdup(prog);
	if (dir == NULL)
		nomem();
	p = strrchr(dir, '/');
	if (p != NULL)
		*p = 0;
	set(&config, "srcdir", p != NULL ? dir : strdup("."));
	lflag = 0;
	while ((c = getopt(argc, argv, "lr:s:v:")) != -1)
		switch (c) {
		case 'l':
			lflag = 1;
			break;
		case 'r':
			resfile = optarg;
			break;
		case 's':
			set(&config, "srcdir", strdup(optarg));
			break;
		case 'v':
			p = strchr(optarg, '=');
			if (p == NULL)
				return usage(prog);
			*p++ = 0;
			set(&config, optarg, strdup(p));
			break;
		default:
			return usage(prog);
		}
	argc -= optind;
	argv += optind;
	/* the test's own getopt starts anew */
	optind = 1;

	tp.first = NULL;
	tp.last = &tp.first;
	err = add(&tp);
	if (atf_is_error(err)) {
		fprintf(stderr, "%s: %s\n", prog, err);
		return 1;
	}
	if (lflag) {
		if (argc != 0)
			return usage(prog);
		list(tp.first);
		return 0;
	}
	if (argc != 1)
		return usage(prog);
	p = strchr(argv[0], ':');
	if (p != NULL) {
		*p++ = 0;
		if (strcmp(p, "cleanup") != 0)
			return usage(prog);
	}
	for (tc = tp.first; tc != NULL; tc = tc->next)
		if (strcmp(tc->ident, argv[0]) == 0)
			break;
	if (tc == NULL) {
		fprintf(stderr, "%s: no case %s\n", prog, argv[0]);
		return 1;
	}
	if (p != NULL) {
		if (tc->cleanup != NULL)
			tc->cleanup(tc);
		return 0;
	}
	casepid = getpid();
	tc->body(tc);
	/* a forked child that came back here is no second result */
	if (getpid() != casepid)
		exit(0);
	finish();
}
