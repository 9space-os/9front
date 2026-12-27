/*
 * atfrun(1): runs the cases of test programs (atf(2)), each in a process,
 * note group, environment, name space and /tmp of its own, with a time
 * limit; kills what a case leaves behind.
 *
 * The case's result comes through a file of its environment (#e), which it
 * reaches whatever it does to its name space.  Its processes are known by
 * the bind of its directory on /tmp in their /proc/n/ns, in whatever note
 * group they are.
 */
#include <u.h>
#include <libc.h>
#include <bio.h>

typedef struct Case Case;
typedef struct Known Known;

struct Case
{
	char	*name;
	int	timeout;
	int	cleanup;
	char	*leaves;	/* a server the system's libraries start, which stays */
	int	nreq;
	char	*req[16];	/* name, value */
	char	*reqval[16];
	Case	*next;
};

struct Known
{
	char	*name;		/* prog:case, or prog:* */
	int	skip;		/* else it fails */
	char	*why;
	Known	*next;
};

enum {
	Pass, Fail, Skip, Xfail, Noutcome,

	Deftimeout	= 60,	/* s */
	Grace		= 3000,	/* ms: what a case's processes may take to go after it */
	Stuck		= 5000,	/* ms: a killed process that is still there is stuck */
};

char *Resfile = "#e/atfresult";

char	*objtype;
char	*root;		/* the tests' directory */
char	base[64];	/* ours in /tmp */
char	*knownfile;
char	*after;
int	aflag, lflag, sflag, vflag;
int	deftimeout = Deftimeout;
int	ncase;
Known	*known;
Biobuf	*ofile;
char	*vars[64];
int	nvars;
long	total[Noutcome];
long	nchecks;
int	timedout;
char	*leaves;	/* the case's: a program that may stay, and is ended */
int	casepid;	/* of the case that runs: its note group too */

void*
emalloc(ulong n)
{
	void *p;

	p = mallocz(n, 1);
	if(p == nil)
		sysfatal("malloc: %r");
	return p;
}

char*
estrdup(char *s)
{
	s = strdup(s);
	if(s == nil)
		sysfatal("strdup: %r");
	return s;
}

void
usage(void)
{
	fprint(2, "usage: %s [-lsV] [-a prog:case] [-d dir] [-k known] [-o file] [-t seconds] [-v name=value] [prog[:case] | dir ...]\n", argv0);
	exits("usage");
}

/* prog:case xfail|skip objtype|* why */
void
readknown(char *file, int must)
{
	char *s, *f[4];
	Biobuf *b;
	Known *k;
	int line;

	b = Bopen(file, OREAD);
	if(b == nil){
		if(must)
			sysfatal("%s: %r", file);
		return;
	}
	for(line = 1; (s = Brdstr(b, '\n', 1)) != nil; line++){
		if(s[0] == '#' || s[0] == 0){
			free(s);
			continue;
		}
		if(getfields(s, f, 4, 1, " \t") != 4 || strcmp(f[1], "xfail") != 0 && strcmp(f[1], "skip") != 0)
			sysfatal("%s:%d: not prog:case xfail|skip objtype|* reason", file, line);
		if(strcmp(f[2], "*") != 0 && strcmp(f[2], objtype) != 0){
			free(s);
			continue;
		}
		k = emalloc(sizeof *k);
		k->name = f[0];
		k->skip = strcmp(f[1], "skip") == 0;
		k->why = f[3];
		k->next = known;
		known = k;
	}
	Bterm(b);
}

Known*
isknown(char *prog, char *name)
{
	Known *k;
	int n;

	n = strlen(prog);
	for(k = known; k != nil; k = k->next)
		if(strncmp(k->name, prog, n) == 0 && k->name[n] == ':')
		if(strcmp(k->name+n+1, "*") == 0 || strcmp(k->name+n+1, name) == 0)
			return k;
	return nil;
}

char*
readstr(char *file, char *buf, int n)
{
	int fd;

	buf[0] = 0;
	fd = open(file, OREAD);
	if(fd < 0)
		return buf;
	n = read(fd, buf, n-1);
	close(fd);
	buf[n > 0 ? n : 0] = 0;
	return buf;
}

int
inpath(char *prog)
{
	char buf[256];

	if(prog[0] == '/')
		return access(prog, AEXEC) == 0;
	snprint(buf, sizeof buf, "/bin/%s", prog);
	return access(buf, AEXEC) == 0;
}

/* why the case cannot run here, or nil */
char*
unmet(Case *c)
{
	static char why[256];
	char buf[256], user[64], *v, *f[32];
	int i, j, n;

	for(i = 0; i < c->nreq; i++){
		v = estrdup(c->reqval[i]);
		n = tokenize(v, f, nelem(f));
		snprint(why, sizeof why, "require.%s: %s", c->req[i], c->reqval[i]);
		if(strcmp(c->req[i], "arch") == 0){
			for(j = 0; j < n; j++)
				if(strcmp(f[j], objtype) == 0)
					break;
			if(j == n)
				return why;
		}else if(strcmp(c->req[i], "progs") == 0){
			for(j = 0; j < n; j++)
				if(!inpath(f[j]))
					return why;
		}else if(strcmp(c->req[i], "files") == 0){
			for(j = 0; j < n; j++)
				if(access(f[j], AEXIST) < 0)
					return why;
		}else if(strcmp(c->req[i], "user") == 0){
			/* none is root here; what needs it needs the host owner */
			if(strcmp(c->reqval[i], "root") == 0)
			if(strcmp(readstr("/dev/hostowner", buf, sizeof buf), readstr("/dev/user", user, sizeof user)) != 0)
				return why;
		}else if(strcmp(c->req[i], "ncpu") == 0){
			v = getenv("NPROC");
			if(v == nil || atoi(v) < atoi(c->reqval[i]))
				return why;
		}else if(strcmp(c->req[i], "net") == 0){
			/* loopback */
			Biobuf *b;
			char *l;
			int ok;

			ok = 0;
			b = Bopen("/net/ipselftab", OREAD);
			while(b != nil && (l = Brdline(b, '\n')) != nil){
				l[Blinelen(b)-1] = 0;
				if(strstr(l, "127.0.0.1") != nil)
					ok = 1;
			}
			if(b != nil)
				Bterm(b);
			if(!ok)
				return why;
		}
		/* memory, diskspace, config, ...: not checked */
	}
	return nil;
}

void
addreq(Case *c, char *name, char *val)
{
	if(c->nreq == nelem(c->req))
		sysfatal("%s: too many requirements", c->name);
	c->req[c->nreq] = estrdup(name);
	c->reqval[c->nreq++] = estrdup(val);
}

/* the cases the program lists; nil and errstr set when it does not */
Case*
listcases(char *path)
{
	Case *first, **last, *c;
	char *l, *v;
	Waitmsg *w;
	Biobuf b;
	int p[2], pid, n;

	if(pipe(p) < 0)
		sysfatal("pipe: %r");
	/* apart: a script may bind and set before it comes to -l */
	pid = rfork(RFPROC|RFFDG|RFREND|RFNAMEG|RFENVG);
	if(pid < 0)
		sysfatal("fork: %r");
	if(pid == 0){
		close(p[0]);
		dup(p[1], 1);
		close(p[1]);
		close(0);
		open("/dev/null", OREAD);
		execl(path, path, "-l", nil);
		sysfatal("exec: %r");
	}
	close(p[1]);
	first = nil;
	last = &first;
	c = nil;
	Binit(&b, p[0], OREAD);
	while((l = Brdline(&b, '\n')) != nil){
		n = Blinelen(&b);
		l[n-1] = 0;
		v = strstr(l, ": ");
		if(v == nil)
			continue;
		*v = 0;
		v += 2;
		if(strcmp(l, "ident") == 0){
			c = emalloc(sizeof *c);
			c->name = estrdup(v);
			*last = c;
			last = &c->next;
		}else if(c == nil)
			continue;
		else if(strcmp(l, "timeout") == 0)
			c->timeout = atoi(v);
		else if(strcmp(l, "has.cleanup") == 0)
			c->cleanup = strcmp(v, "true") == 0;
		else if(strcmp(l, "leaves") == 0)
			c->leaves = estrdup(v);
		else if(strncmp(l, "require.", 8) == 0)
			addreq(c, l+8, v);
	}
	Bterm(&b);
	close(p[0]);
	while((w = wait()) != nil){
		if(w->pid == pid)
			break;
		free(w);
	}
	if(w == nil || w->msg[0] != 0){
		werrstr("-l: %s", w != nil ? w->msg : "no wait message");
		free(w);
		return nil;
	}
	free(w);
	if(first == nil)
		werrstr("no cases");
	return first;
}

void
removeall(char *dir)
{
	char buf[1024];
	Dir *d, nd;
	int fd, i, n;

	if(remove(dir) >= 0)
		return;
	/* a directory the test made unreadable */
	nulldir(&nd);
	nd.mode = DMDIR|0777;
	dirwstat(dir, &nd);
	fd = open(dir, OREAD);
	if(fd < 0)
		return;
	n = dirreadall(fd, &d);
	close(fd);
	for(i = 0; i < n; i++){
		snprint(buf, sizeof buf, "%s/%s", dir, d[i].name);
		if(d[i].mode & DMDIR)
			removeall(buf);
		else
			remove(buf);
	}
	if(n > 0)
		free(d);
	remove(dir);
}

/*
 * the processes with mark in their name space, or in the case's note group: into
 * names, killed with kill. One that a trap ended stays Broken for a debugger,
 * without a name space: it is gone for the case, so it is only removed.
 */
int
leftover(char *mark, int kill, char *names, int nnames)
{
	char file[64], st[128], *f[4], *l, *p;
	int fd, i, n, nd, found, broken;
	Biobuf *b;
	Dir *d;

	p = names;
	*p = 0;
	n = 0;
	fd = open("/proc", OREAD);
	if(fd < 0)
		sysfatal("/proc: %r");
	nd = dirreadall(fd, &d);
	close(fd);
	for(i = 0; i < nd; i++){
		if(atoi(d[i].name) == 0)
			continue;
		snprint(file, sizeof file, "/proc/%s/noteid", d[i].name);
		found = atoi(readstr(file, st, sizeof st)) == casepid;
		snprint(file, sizeof file, "/proc/%s/ns", d[i].name);
		if(!found && (b = Bopen(file, OREAD)) != nil){
			while(!found && (l = Brdline(b, '\n')) != nil){
				l[Blinelen(b)-1] = 0;
				found = strstr(l, mark) != nil;
			}
			Bterm(b);
		}
		if(!found)
			continue;
		snprint(file, sizeof file, "/proc/%s/status", d[i].name);
		readstr(file, st, sizeof st);
		/* name, user, state */
		if(tokenize(st, f, nelem(f)) < 3)
			continue;
		broken = strcmp(f[2], "Broken") == 0;
		if(!broken && (kill || strcmp(f[0], leaves) != 0)){
			n++;
			p = seprint(p, names+nnames, " %s(%s)", f[0], d[i].name);
		}
		if(kill || broken){
			snprint(file, sizeof file, "/proc/%s/ctl", d[i].name);
			fd = open(file, OWRITE);
			if(fd >= 0){
				write(fd, "kill", 4);
				close(fd);
			}
		}
	}
	if(nd > 0)
		free(d);
	return n;
}

void
onnote(void*, char *s)
{
	if(strcmp(s, "alarm") == 0){
		timedout = 1;
		noted(NCONT);
	}
	noted(NDFLT);
}

/* runs prog with the case in the work directory; the wait message's string */
char*
runproc(char *path, char *name, char *work, char *log, int timeout)
{
	char *argv[2*nelem(vars)+8], *msg;
	int fd, i, n, pid;
	Waitmsg *w;

	n = 0;
	argv[n++] = path;
	argv[n++] = "-r";
	argv[n++] = Resfile;
	for(i = 0; i < nvars; i++){
		argv[n++] = "-v";
		argv[n++] = vars[i];
	}
	argv[n++] = name;
	argv[n] = nil;

	timedout = 0;
	pid = rfork(RFPROC|RFFDG|RFREND|RFNOTEG|RFNAMEG);
	if(pid < 0)
		sysfatal("rfork: %r");
	casepid = pid;
	if(pid == 0){
		notify(nil);
		fd = open(log, OWRITE);
		if(fd < 0)
			sysfatal("%s: %r", log);
		seek(fd, 0, 2);
		dup(fd, 1);
		dup(fd, 2);
		close(0);
		open("/dev/null", OREAD);
		for(i = 3; i < 30; i++)
			close(i);
		if(bind(work, "/tmp", MREPL|MCREATE) < 0 || chdir("/tmp") < 0)
			sysfatal("%s: %r", work);
		exec(path, argv);
		sysfatal("exec %s: %r", path);
	}
	msg = nil;
	alarm(timeout*1000);
	for(;;){
		w = wait();
		if(w != nil){
			if(w->pid == pid){
				msg = estrdup(w->msg);
				free(w);
				break;
			}
			free(w);
			continue;
		}
		if(!timedout)
			break;
		if(timedout == 1){
			/* a killed process may take its time, but not forever */
			postnote(PNGROUP, pid, "kill");
			alarm(Stuck);
			timedout = 0;
			while((w = wait()) == nil && !timedout)
				;
			free(w);
			msg = estrdup(w != nil ? "timeout" : "timeout, and stuck: it did not die");
			timedout = 1;
			break;
		}
	}
	alarm(0);
	return msg != nil ? msg : estrdup("no wait message");
}

void
showlog(char *log)
{
	char *ring[20], *s;
	Biobuf *b;
	int i, n;

	b = Bopen(log, OREAD);
	if(b == nil)
		return;
	memset(ring, 0, sizeof ring);
	for(n = 0; (s = Brdstr(b, '\n', 1)) != nil; n++){
		if(!vflag){
			free(ring[n%nelem(ring)]);
			ring[n%nelem(ring)] = s;
			continue;
		}
		print("	| %s\n", s);
		free(s);
	}
	Bterm(b);
	if(vflag)
		return;
	if(n > nelem(ring))
		print("	| ... (%d lines)\n", n);
	for(i = 0; i < nelem(ring); i++)
		if((s = ring[(n+i)%nelem(ring)]) != nil)
			print("	| %s\n", s);
}

/*
 * The environment as atfrun found it, for each case anew: a copy of the one
 * before would have what the last case left in it, an rc's variables and
 * functions. The case and atfrun share it, the result is in it.
 */
void
newenv(void)
{
	static struct { char *name; char *s; long n; } *env;
	static int nenv = -1;
	char file[256];
	int fd, i;
	Dir *d;

	if(nenv < 0){
		fd = open("#e", OREAD);
		if(fd < 0)
			sysfatal("#e: %r");
		nenv = dirreadall(fd, &d);
		close(fd);
		if(nenv < 0)
			nenv = 0;
		env = emalloc((nenv+1)*sizeof *env);
		for(i = 0; i < nenv; i++){
			env[i].name = estrdup(d[i].name);
			env[i].s = emalloc(d[i].length+1);
			snprint(file, sizeof file, "#e/%s", d[i].name);
			fd = open(file, OREAD);
			env[i].n = fd < 0 ? 0 : readn(fd, env[i].s, d[i].length);
			if(fd >= 0)
				close(fd);
		}
		if(nenv > 0)
			free(d);
	}
	if(rfork(RFCENVG) < 0)
		sysfatal("rfork: %r");
	for(i = 0; i < nenv; i++){
		snprint(file, sizeof file, "#e/%s", env[i].name);
		fd = create(file, OWRITE, 0666);
		if(fd < 0)
			sysfatal("%s: %r", file);
		if(env[i].n > 0)
			write(fd, env[i].s, env[i].n);
		close(fd);
	}
}

/*
 * one case, in a process of its own (its environment group is the case's):
 * prints the outcome, exits with "outcome checks"
 */
void
runcase(char *prog, char *path, Case *c)
{
	char work[128], mark[160], log[128], names[256], why[768], buf[300];
	char *msg, *s, *res, *checks;
	int outcome, n, t, left, stuck, nbad;
	vlong t0;
	Biobuf *b;
	Known *k;
	char *word[Noutcome] = {"ok", "FAIL", "skip", "xfail"};

	rfork(RFNOTEG);
	newenv();
	notify(onnote);
	snprint(work, sizeof work, "%s/%d", base, ncase);
	snprint(log, sizeof log, "%s/%d.log", base, ncase);
	snprint(mark, sizeof mark, "%s ", work);
	n = create(work, OREAD, DMDIR|0777);
	if(n < 0)
		sysfatal("%s: %r", work);
	close(n);
	if((n = create(log, OWRITE, 0666)) < 0)
		sysfatal("%s: %r", log);
	close(n);
	if((n = create(Resfile, OWRITE, 0666)) < 0)
		sysfatal("%s: %r", Resfile);
	close(n);

	leaves = c->leaves != nil ? c->leaves : "";
	t0 = nsec();
	msg = runproc(path, c->name, work, log, c->timeout ? c->timeout : deftimeout);
	timedout = strncmp(msg, "timeout", 7) == 0;

	/* the program's processes end a little after it (servers whose mount went) */
	left = 0;
	names[0] = 0;
	for(t = 0; t < Grace; t += 50){
		left = leftover(mark, timedout, names, sizeof names);
		if(left == 0)
			break;
		sleep(50);
	}
	stuck = 0;
	if(left > 0 || leaves[0] != 0)
		for(t = 0;; t += 50){
			stuck = leftover(mark, 1, buf, sizeof buf);
			if(stuck == 0 || t >= Stuck)
				break;
			sleep(50);
		}

	/* the result file: the failed checks, then the result */
	outcome = Fail;
	nbad = 0;
	checks = "0";
	res = nil;
	b = Bopen(Resfile, OREAD);
	if(b == nil)
		sysfatal("%s: %r", Resfile);
	while((s = Brdstr(b, '\n', 1)) != nil){
		if(strncmp(s, "check: ", 7) == 0)
			nbad++;
		else
			res = s;
	}
	Bseek(b, 0, 0);
	why[0] = 0;
	if(res != nil && strncmp(res, "expected_", 9) == 0 && strncmp(res+9, "failure", 7) != 0 && nbad == 0
	&& (s = strstr(res, ": ")) != nil && (timedout ? strncmp(res+9, "timeout", 7) == 0 : strncmp(res+9, "timeout", 7) != 0)){
		/* APE's atf_tc_expect_signal and its kin: written before it happens */
		outcome = Xfail;
		snprint(why, sizeof why, "%s", s+2);
	}else if(timedout)
		snprint(why, sizeof why, "%s after %d s", msg, c->timeout ? c->timeout : deftimeout);
	else if(res == nil)
		snprint(why, sizeof why, "died: %s", msg[0] ? msg : "it exited without a result");
	else if(strncmp(res, "passed", 6) == 0){
		if(res[6] == ':')
			checks = res+8;
		if(nbad > 0)
			snprint(why, sizeof why, "%d checks failed in its processes", nbad);
		else if(msg[0] != 0)
			snprint(why, sizeof why, "passed, but its status is: %s", msg);
		else
			outcome = Pass;
	}else if(strncmp(res, "skipped: ", 9) == 0){
		outcome = Skip;
		snprint(why, sizeof why, "%s", res+9);
	}else if(strncmp(res, "expected_failure: ", 18) == 0 && nbad == 0){
		outcome = Xfail;
		snprint(why, sizeof why, "%s", res+18);
	}else
		snprint(why, sizeof why, "%s", res);
	if(left > 0 && !timedout){
		n = strlen(why);
		snprint(why+n, sizeof why-n, "%sleft processes behind:%s", n ? "; " : "", names);
		outcome = Fail;
	}
	if(stuck){
		n = strlen(why);
		snprint(why+n, sizeof why-n, "; stuck, not killed:%s", buf);
		outcome = Fail;
	}

	k = isknown(prog, c->name);
	if(k != nil && outcome != Skip){
		if(outcome == Pass){
			outcome = Fail;
			snprint(why, sizeof why, "passed, but %s says it fails: %s", knownfile, k->why);
		}else if(outcome == Fail){
			outcome = Xfail;
			snprint(why, sizeof why, "%s", k->why);
		}
	}

	t0 = (nsec() - t0)/1000000;
	print("%s %s:%s", word[outcome], prog, c->name);
	if(why[0])
		print(": %s", why);
	if(outcome == Pass)
		print(" (%s checks, %lld.%02d s)", checks, t0/1000, (int)(t0%1000)/10);
	print("\n");
	if(ofile != nil){
		Bprint(ofile, "%s	%s:%s	%s	%lld	%s\n", word[outcome], prog, c->name, checks, t0, why);
		Bflush(ofile);
	}
	if(outcome == Fail)
		while((s = Brdstr(b, '\n', 1)) != nil)
			if(strncmp(s, "check: ", 7) == 0)
				print("	%s\n", s+7);
	Bterm(b);
	if(c->cleanup){
		snprint(buf, sizeof buf, "%s:cleanup", c->name);
		s = runproc(path, buf, work, log, deftimeout);
		if(s[0])
			print("	cleanup: %s\n", s);
		leftover(mark, 1, buf, sizeof buf);
	}
	if(outcome == Fail || vflag)
		showlog(log);
	remove(log);
	removeall(work);
	snprint(buf, sizeof buf, "%d %s", outcome, checks);
	exits(buf);
}

void
count(char *s)
{
	char *p;
	int o;

	/* "atfrun 123: outcome checks" */
	p = strstr(s, ": ");
	p = p != nil ? p+2 : s;
	o = strtol(p, &p, 10);
	if(o < 0 || o >= Noutcome || *p != ' '){
		print("FAIL atfrun: its own process died: %s\n", s);
		total[Fail]++;
		return;
	}
	total[o]++;
	nchecks += atol(p);
}

void
simple(int o, char *word, char *prog, char *name, char *why)
{
	print("%s %s:%s: %s\n", word, prog, name, why);
	if(ofile != nil){
		Bprint(ofile, "%s	%s:%s	0	0	%s\n", word, prog, name, why);
		Bflush(ofile);
	}
	total[o]++;
}

void
runprog(char *prog, char *path, char *only)
{
	Case *c, *cases;
	char buf[512], *why;
	Waitmsg *w;
	Known *k;
	int found, pid;

	cases = listcases(path);
	if(cases == nil){
		if(aflag)
			return;
		snprint(buf, sizeof buf, "%r");
		simple(Fail, "FAIL", prog, "*", buf);
		return;
	}
	found = 0;
	for(c = cases; c != nil; c = c->next){
		if(only != nil && strcmp(only, c->name) != 0)
			continue;
		found = 1;
		if(aflag){
			snprint(buf, sizeof buf, "%s:%s", prog, c->name);
			if(strcmp(buf, after) == 0)
				aflag = 0;
			continue;
		}
		if(lflag){
			print("%s:%s\n", prog, c->name);
			continue;
		}
		k = isknown(prog, c->name);
		if(k != nil && k->skip){
			simple(Skip, "skip", prog, c->name, k->why);
			continue;
		}
		why = unmet(c);
		if(why != nil){
			simple(Skip, "skip", prog, c->name, why);
			continue;
		}
		if(sflag)
			print("run %s:%s\n", prog, c->name);
		ncase++;
		pid = fork();
		if(pid < 0)
			sysfatal("fork: %r");
		if(pid == 0)
			runcase(prog, path, c);
		while((w = wait()) != nil){
			if(w->pid == pid){
				count(w->msg);
				free(w);
				break;
			}
			free(w);
		}
	}
	if(!found)
		simple(Fail, "FAIL", prog, only, "no such case");
}

int
bynamed(void *a, void *b)
{
	return strcmp(((Dir*)a)->name, ((Dir*)b)->name);
}

/* the t_* programs of dir and below, by name; how many */
int
rundir(char *name, char *path)
{
	char nbuf[512], pbuf[512];
	Dir *d;
	int fd, i, n, nd;

	fd = open(path, OREAD);
	if(fd < 0)
		sysfatal("%s: %r", path);
	nd = dirreadall(fd, &d);
	close(fd);
	if(nd <= 0)
		return 0;
	qsort(d, nd, sizeof *d, bynamed);
	n = 0;
	for(i = 0; i < nd; i++){
		snprint(nbuf, sizeof nbuf, "%s%s%s", name, name[0] ? "/" : "", d[i].name);
		snprint(pbuf, sizeof pbuf, "%s/%s", path, d[i].name);
		if(d[i].mode & DMDIR)
			n += rundir(nbuf, pbuf);
		else if(strncmp(d[i].name, "t_", 2) == 0){
			runprog(nbuf, pbuf, nil);
			n++;
		}
	}
	free(d);
	return n;
}

void
runarg(char *arg)
{
	char path[512], *name, *only;
	Dir *d;

	name = estrdup(arg);
	only = strrchr(name, ':');
	if(only != nil)
		*only++ = 0;
	if(name[0] == '/' || strncmp(name, "./", 2) == 0 || strncmp(name, "../", 3) == 0)
		snprint(path, sizeof path, "%s", name);
	else
		snprint(path, sizeof path, "%s/%s", root, name);
	/* the case runs in another directory */
	if(path[0] != '/'){
		char wd[256];

		if(getwd(wd, sizeof wd) == nil)
			sysfatal("getwd: %r");
		snprint(path, sizeof path, "%s/%s", wd, name);
		cleanname(path);
	}
	d = dirstat(path);
	if(d == nil){
		simple(Fail, "FAIL", name, only != nil ? only : "*", "no such program");
		return;
	}
	if(d->mode & DMDIR){
		if(rundir(name, path) == 0)
			simple(Fail, "FAIL", name, "*", "no tests in it");
	}else
		runprog(name, path, only);
	free(d);
}

void
main(int argc, char **argv)
{
	char buf[128], *s;
	int i, fd;

	quotefmtinstall();
	objtype = getenv("cputype");
	if(objtype == nil)
		sysfatal("no $cputype");
	ARGBEGIN{
	case 'a':
		after = EARGF(usage());
		aflag = 1;
		break;
	case 'd':
		root = EARGF(usage());
		break;
	case 'k':
		knownfile = EARGF(usage());
		break;
	case 'l':
		lflag = 1;
		break;
	case 'o':
		s = EARGF(usage());
		ofile = Bopen(s, OWRITE);
		if(ofile == nil)
			sysfatal("%s: %r", s);
		break;
	case 's':
		sflag = 1;
		break;
	case 't':
		deftimeout = atoi(EARGF(usage()));
		if(deftimeout <= 0)
			usage();
		break;
	case 'V':
		vflag = 1;
		break;
	case 'v':
		if(nvars == nelem(vars))
			sysfatal("too many variables");
		s = EARGF(usage());
		if(strchr(s, '=') == nil)
			usage();
		vars[nvars++] = s;
		break;
	default:
		usage();
	}ARGEND

	if(root == nil)
		root = smprint("/%s/tests", objtype);
	if(knownfile != nil)
		readknown(knownfile, 1);
	else{
		knownfile = smprint("%s/known", root);
		readknown(knownfile, 0);
	}
	if(!lflag){
		snprint(base, sizeof base, "/tmp/atf.%d", getpid());
		fd = create(base, OREAD, DMDIR|0777);
		if(fd < 0)
			sysfatal("%s: %r", base);
		close(fd);
	}
	if(argc == 0)
		rundir("", root);
	for(i = 0; i < argc; i++)
		runarg(argv[i]);
	if(lflag)
		exits(nil);
	removeall(base);
	if(aflag)
		sysfatal("no case %s to go on after", after);
	snprint(buf, sizeof buf, "%ld failed", total[Fail]);
	print("atfrun: %ld passed, %s, %ld skipped, %ld failed as expected; %ld checks\n",
		total[Pass], buf, total[Skip], total[Xfail], nchecks);
	exits(total[Fail] ? buf : nil);
}
