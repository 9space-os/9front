/*
 * The program's side of atfrun(1): lists the cases (-l), runs one (-r file
 * case).  The result file gets a line "check: ..." for each check that
 * failed, then the result; a case that dies has no result, and atfrun knows.
 * The lines are written as they come, so that a check in a forked child
 * counts too; the file is opened for each, so that no descriptor of ours
 * is among the test's.
 */
#include <u.h>
#include <libc.h>
#include <atf.h>

/* exits is _Noreturn: another type for 6c */
static void
doexits(char *s)
{
	exits(s);
}
void (*atfexits)(char*) = doexits;

static char *resfile;
static int casepid;
static int expecting;		/* the checks are expected to fail now */
static char xfail[256];		/* why */
static long nok;		/* checks of all processes sharing memory */
static long nfail;
static long nxfail;		/* checks that failed as expected */
static long nxfail1;		/* since the last atfxfail */

static struct {
	char *name;
	char *val;
} var[32];
static int nvar;

static void
result(char *fmt, ...)
{
	char buf[1024], *p, *q;
	va_list arg;
	int fd;

	va_start(arg, fmt);
	p = vseprint(buf, buf+sizeof buf-1, fmt, arg);
	va_end(arg);
	/* one line */
	for(q = buf; q < p; q++)
		if(*q == '\n')
			*q = ' ';
	*p++ = '\n';
	if(resfile == nil){
		write(1, buf, p-buf);
		return;
	}
	fd = open(resfile, OWRITE);
	if(fd < 0){
		fprint(2, "atf: %s: %r\n", resfile);
		return;
	}
	seek(fd, 0, 2);
	write(fd, buf, p-buf);
	close(fd);
}

static void
done(char *status)
{
	atfexits(status);
}

static void
finish(void)
{
	if(nfail > 0){
		result("failed: %ld of %ld checks", nfail, nok+nfail);
		done("failed");
	}
	if(expecting && nxfail1 == 0){
		result("failed: expected to fail, but did not: %s", xfail);
		done("failed");
	}
	if(nxfail > 0){
		result("expected_failure: %s", xfail);
		done(nil);
	}
	result("passed: %ld", nok);
	done(nil);
}

static void
vcheck(char *what, int require, char *fmt, va_list arg)
{
	char buf[768], *p;

	p = buf;
	*p = 0;
	if(what != nil)
		p = seprint(p, buf+sizeof buf, "%s%s", what, fmt != nil ? ": " : "");
	if(fmt != nil)
		vseprint(p, buf+sizeof buf, fmt, arg);
	if(expecting){
		ainc(&nxfail);
		ainc(&nxfail1);
		fprint(2, "expected: %s\n", buf);
	}else{
		ainc(&nfail);
		result("check: %s", buf);
	}
	if(require){
		/* a forked child ends itself only; its line made the case fail */
		if(getpid() != casepid)
			done("failed");
		finish();
	}
}

void
atfcheck(char *what, int ok, char *fmt, ...)
{
	va_list arg;

	if(ok){
		ainc(&nok);
		return;
	}
	va_start(arg, fmt);
	vcheck(what, 0, fmt, arg);
	va_end(arg);
}

void
atfrequire(char *what, int ok, char *fmt, ...)
{
	va_list arg;

	if(ok){
		ainc(&nok);
		return;
	}
	va_start(arg, fmt);
	vcheck(what, 1, fmt, arg);
	va_end(arg);
}

void
atfcheckat(char *file, int line, int require, char *fmt, ...)
{
	char buf[128], *p;
	va_list arg;

	buf[0] = 0;
	if(file != nil){
		p = utfrrune(file, '/');
		snprint(buf, sizeof buf, "%s:%d", p != nil ? p+1 : file, line);
	}
	va_start(arg, fmt);
	vcheck(buf[0] ? buf : nil, require, fmt, arg);
	va_end(arg);
}

void
atffail(char *fmt, ...)
{
	va_list arg;

	va_start(arg, fmt);
	vcheck(nil, 1, fmt, arg);
	va_end(arg);
}

void
atfpass(void)
{
	finish();
}

void
atfskip(char *fmt, ...)
{
	char buf[512];
	va_list arg;

	va_start(arg, fmt);
	vsnprint(buf, sizeof buf, fmt, arg);
	va_end(arg);
	result("skipped: %s", buf);
	done(nil);
}

/* the checks from here on fail, and why; nil: they hold again */
void
atfxfail(char *fmt, ...)
{
	va_list arg;

	if(expecting && nxfail1 == 0){
		expecting = 0;
		atffail("expected to fail, but did not: %s", xfail);
	}
	expecting = fmt != nil;
	nxfail1 = 0;
	if(fmt == nil)
		return;
	va_start(arg, fmt);
	vsnprint(xfail, sizeof xfail, fmt, arg);
	va_end(arg);
}

char*
atfvar(char *name, char *def)
{
	int i;

	for(i = nvar-1; i >= 0; i--)
		if(strcmp(var[i].name, name) == 0)
			return var[i].val;
	return def;
}

static void
list(Atfcase *c)
{
	char *f[16], *s, *v;
	int i, n;

	print("Content-Type: application/X-atf-tp; version=\"1\"\n");
	for(; c->name != nil; c++){
		print("\nident: %s\n", c->name);
		if(c->descr != nil)
			print("descr: %s\n", c->descr);
		if(c->timeout != 0)
			print("timeout: %d\n", c->timeout);
		if(c->cleanup != nil)
			print("has.cleanup: true\n");
		if(c->require == nil)
			continue;
		s = strdup(c->require);
		n = getfields(s, f, nelem(f), 1, ";");
		for(i = 0; i < n; i++){
			v = strchr(f[i], '=');
			if(v == nil)
				sysfatal("%s: require: %s", c->name, f[i]);
			*v++ = 0;
			print("require.%s: %s\n", f[i], v);
		}
		free(s);
	}
}

static void
usage(void)
{
	fprint(2, "usage: %s -l | [-r resultfile] [-v name=value] case[:cleanup]\n", argv0);
	atfexits("usage");
}

void
atfmain(int argc, char **argv, Atfcase *cases)
{
	char *p, *name;
	Atfcase *c;

	ARGBEGIN{
	case 'l':
		list(cases);
		atfexits(nil);
	case 'r':
		resfile = EARGF(usage());
		break;
	case 'v':
		name = EARGF(usage());
		p = strchr(name, '=');
		if(p == nil || nvar == nelem(var))
			usage();
		*p++ = 0;
		var[nvar].name = name;
		var[nvar++].val = p;
		break;
	default:
		usage();
	}ARGEND
	if(argc != 1)
		usage();
	p = strchr(argv[0], ':');
	if(p != nil){
		*p++ = 0;
		if(strcmp(p, "cleanup") != 0)
			usage();
	}
	for(c = cases; c->name != nil; c++)
		if(strcmp(c->name, argv[0]) == 0)
			break;
	if(c->name == nil){
		fprint(2, "%s: no case %s\n", argv0, argv[0]);
		atfexits("no case");
	}
	if(p != nil){
		if(c->cleanup != nil)
			c->cleanup();
		atfexits(nil);
	}
	casepid = getpid();
	c->fn();
	/* a forked child that came back here is no second result */
	if(getpid() != casepid)
		atfexits(nil);
	finish();
}
