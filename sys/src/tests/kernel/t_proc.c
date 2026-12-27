/* processes: rfork(2), exec(2), wait(2), notify(2), postnote(2), rendezvous(2), semacquire(2), alarm, sleep, proc(3) */
#include <u.h>
#include <libc.h>
#include <atf.h>

static int shared;
static char got[ERRMAX];
static int ngot;

static int
catch(void*, char *s)
{
	strecpy(got, got+sizeof got, s);
	ngot++;
	return 1;
}

static Waitmsg*
waitfor(int pid)
{
	Waitmsg *w;

	while((w = wait()) != nil && w->pid != pid)
		free(w);
	REQUIRE(w != nil, "no child %d: %r", pid);
	return w;
}

static void
memory(void)
{
	int pid, stk;

	shared = 1;
	pid = rfork(RFPROC|RFFDG);
	if(pid == 0){
		shared = 2;
		exits(nil);
	}
	free(waitfor(pid));
	CHECK(shared == 1, "a child without RFMEM changed our memory");
	stk = 1;
	pid = rfork(RFPROC|RFMEM);
	if(pid == 0){
		shared = 3;
		stk = 2;
		_exits(nil);
	}
	free(waitfor(pid));
	CHECK(shared == 3, "a child with RFMEM did not");
	CHECK(stk == 1, "it changed our stack, which is never shared");
}

static void
groups(void)
{
	int pid, fd;
	char *s;

	/* descriptors */
	fd = open("/dev/null", OREAD);
	pid = rfork(RFPROC|RFFDG);
	if(pid == 0){ close(fd); exits(nil); }
	free(waitfor(pid));
	CHECK(dup(fd, -1) >= 0, "a close in a copy (RFFDG): %r");
	pid = rfork(RFPROC);
	if(pid == 0){ close(fd); exits(nil); }
	free(waitfor(pid));
	CHECK(dup(fd, -1) < 0, "a close in the shared table did not close it here");
	fd = open("/dev/null", OREAD);
	pid = rfork(RFPROC|RFCFDG);
	if(pid == 0) _exits(dup(fd, -1) >= 0 || dup(0, -1) >= 0 ? "open" : nil);
	CHECK(waitfor(pid)->msg[0] == 0, "RFCFDG: a descriptor is open");
	CHECK(rfork(RFFDG|RFCFDG) < 0, "RFFDG with RFCFDG");
	/* the environment */
	putenv("atfx", "1");
	pid = rfork(RFPROC|RFFDG|RFENVG);
	if(pid == 0){ putenv("atfx", "2"); exits(nil); }
	free(waitfor(pid));
	s = getenv("atfx");
	CHECK(s != nil && strcmp(s, "1") == 0, "a copy's variable came to us: %s", s);
	pid = rfork(RFPROC|RFFDG);
	if(pid == 0){ putenv("atfx", "3"); exits(nil); }
	free(waitfor(pid));
	s = getenv("atfx");
	CHECK(s != nil && strcmp(s, "3") == 0, "a shared variable: %s", s);
	pid = rfork(RFPROC|RFFDG|RFCENVG);
	if(pid == 0) exits(getenv("atfx") != nil || getenv("path") != nil ? "there" : nil);
	CHECK(waitfor(pid)->msg[0] == 0, "RFCENVG: a variable is there");
}

static void
nowait(void)
{
	int pid, p[2];
	char c;

	pipe(p);
	pid = rfork(RFPROC|RFFDG|RFNOWAIT);
	REQUIRE(pid >= 0, "rfork: %r");
	if(pid == 0){
		close(p[0]);
		write(p[1], "x", 1);
		exits("not seen");
	}
	close(p[1]);
	CHECK(read(p[0], &c, 1) == 1, "the child: %r");
	CHECK(read(p[0], &c, 1) == 0, "its end");
	CHECK(waitpid() < 0, "a child of RFNOWAIT waited for");
}

static void
fwait(void)
{
	char buf[256], *f[6];
	int pid, i, n;
	Waitmsg *w;

	CHECK(wait() == nil, "wait without children");
	pid = fork();
	if(pid == 0) exits("it's over");
	w = waitfor(pid);
	CHECK(strstr(w->msg, "it's over") != nil && strstr(w->msg, ": ") != nil, "the message: %q", w->msg);
	free(w);
	pid = fork();
	if(pid == 0){ sleep(300); exits(nil); }
	w = waitfor(pid);
	CHECK(w->msg[0] == 0, "a normal end: %q", w->msg);
	CHECK(w->time[2] >= 290 && w->time[2] < 10000, "its real time: %lud ms", w->time[2]);
	free(w);
	/* await's text */
	pid = fork();
	if(pid == 0) exits("two words");
	n = await(buf, sizeof buf-1);
	REQUIRE(n > 0, "await: %r");
	buf[n] = 0;
	n = tokenize(buf, f, nelem(f));
	CHECK(n == 5 && atoi(f[0]) == pid && strstr(f[4], "two words") != nil, "await: %d fields, pid %s", n, f[0]);
	/* a hundred at once: each once */
	for(i = 0; i < 100; i++)
		if(fork() == 0)
			exits(nil);
	for(n = 0; waitpid() > 0; n++)
		;
	CHECK(n == 100, "%d of 100 children", n);
}

static void
fexec(void)
{
	char buf[512], *big[402], *arg;
	int p[2], pid, n, i, fd;
	Waitmsg *w;

	/* the arguments as given; a script's #! */
	fd = create("script", OWRITE, 0777);
	REQUIRE(fd >= 0, "create: %r");
	fprint(fd, "#!/bin/echo x y\n");
	close(fd);
	pipe(p);
	pid = fork();
	if(pid == 0){
		dup(p[1], 1);
		close(p[0]);
		close(p[1]);
		execl("/tmp/script", "script", "one", "two three", nil);
		exits("exec");
	}
	close(p[1]);
	n = readn(p[0], buf, sizeof buf-1);
	buf[n > 0 ? n : 0] = 0;
	close(p[0]);
	free(waitfor(pid));
	CHECK(strcmp(buf, "x y /tmp/script one two three\n") == 0 || strcmp(buf, "x y ./script one two three\n") == 0, "#!: %q", buf);
	/* 400 KB of arguments: run or refused, not cut */
	arg = malloc(1000);
	memset(arg, 'a', 999);
	arg[999] = 0;
	big[0] = "test";
	big[1] = "-n";
	for(i = 2; i < 401; i++)
		big[i] = arg;
	big[401] = nil;
	pid = fork();
	if(pid == 0){ exec("/bin/echo", big); exits("refused"); }
	w = waitfor(pid);
	CHECK(w->msg[0] == 0 || strstr(w->msg, "refused") != nil, "400 KB of arguments: %s", w->msg);
	/* what is no program */
	fd = create("junk", OWRITE, 0777);
	write(fd, "\1\2\3\4 junk that is no program at all, and long enough for a header.......", 70);
	close(fd);
	CHECK(execl("/tmp/junk", "junk", nil) < 0, "exec of junk");
	close(create("noexec", OWRITE, 0666));
	CHECK(execl("/tmp/noexec", "noexec", nil) < 0, "exec without permission");
	CHECK(execl("/tmp", "tmp", nil) < 0, "exec of a directory");
	CHECK(execl("/no/file", "file", nil) < 0, "exec of nothing");
	fd = create("empty", OWRITE, 0777);
	close(fd);
	CHECK(execl("/tmp/empty", "empty", nil) < 0, "exec of an empty file");
}

static void
notes(void)
{
	int pid, p[2], i;
	Waitmsg *w;
	char c;

	/* one we catch interrupts a sleep */
	atnotify(catch, 1);
	pipe(p);
	pid = fork();
	if(pid == 0){
		close(p[0]);
		ngot = 0;
		write(p[1], "r", 1);
		for(i = 0; i < 100 && ngot == 0; i++)
			sleep(100);
		exits(ngot == 1 ? got : "none");
	}
	close(p[1]);
	read(p[0], &c, 1);
	CHECK(postnote(PNPROC, pid, "hello") >= 0, "postnote: %r");
	w = waitfor(pid);
	CHECK(strstr(w->msg, "hello") != nil, "the handler's note: %s", w->msg);
	free(w);
	/* without a handler it ends the process */
	pid = fork();
	if(pid == 0){ notify(nil); sleep(20000); exits("survived"); }
	sleep(200);
	postnote(PNPROC, pid, "die please");
	w = waitfor(pid);
	CHECK(strstr(w->msg, "die please") != nil, "its status: %s", w->msg);
	free(w);
	/* to a group: both of it, not us */
	ngot = 0;
	pid = rfork(RFPROC|RFFDG|RFNOTEG);
	if(pid == 0){
		notify(nil);
		if(fork() == 0){ sleep(20000); exits(nil); }
		sleep(20000);
		exits(nil);
	}
	sleep(300);
	CHECK(postnote(PNGROUP, pid, "all of you") >= 0, "postnote to the group: %r");
	free(waitfor(pid));
	CHECK(ngot == 0, "the note of another group came here: %s", got);
	CHECK(postnote(PNPROC, 0x7ffffff, "x") < 0, "a note to no process");
	/* a trap of its own */
	pid = fork();
	if(pid == 0){
		ngot = 0;
		notify(nil);
		*(volatile int*)8 = 1;
		exits(nil);
	}
	w = waitfor(pid);
	CHECK(strstr(w->msg, "fault write") != nil, "a fault's status: %s", w->msg);
	free(w);
}

static void
ticks(void)
{
	vlong t;
	long left;

	atnotify(catch, 1);
	t = nsec();
	sleep(250);
	t = (nsec()-t)/1000000;
	CHECK(t >= 249 && t < 2000, "sleep of 250 ms took %lld", t);
	ngot = 0;
	alarm(200);
	t = nsec();
	sleep(5000);
	t = (nsec()-t)/1000000;
	CHECK(ngot == 1 && strcmp(got, "alarm") == 0, "alarm: %d notes, %q", ngot, got);
	CHECK(t >= 190 && t < 2000, "after %lld ms", t);
	alarm(5000);
	left = alarm(0);
	CHECK(left > 4000 && left <= 5000, "left of an alarm: %ld", left);
	ngot = 0;
	alarm(100);
	alarm(0);
	sleep(300);
	CHECK(ngot == 0, "a cancelled alarm came");
}

static void
rendez(void)
{
	int pid, i;
	uintptr v;
	Waitmsg *w;

	pid = rfork(RFPROC|RFMEM);
	if(pid == 0){
		for(i = 0; i < 1000; i++)
			if((uintptr)rendezvous(&shared, (void*)(uintptr)(i+1)) != 2*i)
				_exits("a wrong value");
		_exits(nil);
	}
	for(i = 0; i < 1000; i++){
		v = (uintptr)rendezvous(&shared, (void*)(uintptr)(2*i));
		REQUIRE(v == i+1, "rendezvous %d: got %#p", i, v);
	}
	w = waitfor(pid);
	CHECK(w->msg[0] == 0, "%s", w->msg);
	/* interrupted by a note: ~0 */
	atnotify(catch, 1);
	alarm(100);
	CHECK(rendezvous(&pid, 0) == (void*)~0, "interrupted, and not ~0");
	/* another group's rendezvous is not ours */
	pid = rfork(RFPROC|RFMEM|RFREND);
	if(pid == 0){
		alarm(500);
		_exits(rendezvous(&shared, 0) == (void*)~0 ? nil : "met");
	}
	alarm(200);
	CHECK(rendezvous(&shared, 0) == (void*)~0, "met a process of another group");
	w = waitfor(pid);
	CHECK(w->msg[0] == 0, "%s", w->msg);
}

static int sem;
static long counter;

static void
semas(void)
{
	int pid[4], i, j;
	Waitmsg *w;

	sem = 1;
	for(i = 0; i < 4; i++){
		pid[i] = rfork(RFPROC|RFMEM);
		if(pid[i] == 0){
			for(j = 0; j < 5000; j++){
				if(semacquire(&sem, 1) != 1)
					_exits("semacquire");
				counter++;
				semrelease(&sem, 1);
			}
			_exits(nil);
		}
	}
	for(i = 0; i < 4; i++){
		w = wait();
		CHECK(w != nil && w->msg[0] == 0, "%s", w != nil ? w->msg : "none");
	}
	CHECK(counter == 20000, "counted %ld of 20000", counter);
	CHECK(sem == 1, "the semaphore is %ld", sem);
	CHECK(semacquire(&sem, 0) == 1 && semacquire(&sem, 0) == 0, "without blocking");
	CHECK(tsemacquire(&sem, 100) == 0, "tsemacquire of none left");
	CHECK(semrelease(&sem, 3) == 3, "semrelease's value");
	sem = -1;
	CHECK(semacquire(&sem, 0) < 0, "a negative semaphore");
}

static char*
status(int pid, int field)
{
	static char buf[256];
	char name[32], *f[12];
	int fd, n;

	snprint(name, sizeof name, "/proc/%d/status", pid);
	fd = open(name, OREAD);
	if(fd < 0)
		return "gone";
	n = read(fd, buf, sizeof buf-1);
	close(fd);
	if(n <= 0)
		return "gone";
	buf[n] = 0;
	if(tokenize(buf, f, nelem(f)) <= field)
		return "short";
	return f[field];
}

static int
ctl(int pid, char *s)
{
	char name[32];
	int fd, n;

	snprint(name, sizeof name, "/proc/%d/ctl", pid);
	fd = open(name, OWRITE);
	if(fd < 0)
		return -1;
	n = write(fd, s, strlen(s));
	close(fd);
	return n;
}

static void
procdev(void)
{
	char name[64], buf[1024];
	int pid, fd, n;
	Waitmsg *w;

	pid = fork();
	if(pid == 0){
		procsetname("a name of mine");
		for(;;)
			sleep(50);
	}
	sleep(200);
	CHECK(strcmp(status(pid, 0), "t_proc") == 0, "its name: %s", status(pid, 0));
	snprint(name, sizeof name, "/proc/%d/args", pid);
	fd = open(name, OREAD);
	n = read(fd, buf, sizeof buf-1);
	close(fd);
	buf[n > 0 ? n : 0] = 0;
	CHECK(strstr(buf, "a name of mine") != nil, "args: %q", buf);
	REQUIRE(ctl(pid, "stop") > 0, "stop: %r");
	CHECK(strcmp(status(pid, 2), "Stopped") == 0, "after stop: %s", status(pid, 2));
	/* its memory, of the stopped process: ours at the fork */
	snprint(name, sizeof name, "/proc/%d/mem", pid);
	shared = 77;
	fd = open(name, ORDWR);
	REQUIRE(fd >= 0, "mem: %r");
	n = 5;
	CHECK(pwrite(fd, &n, sizeof n, (uintptr)&shared) == sizeof n, "write to its memory: %r");
	n = 0;
	CHECK(pread(fd, &n, sizeof n, (uintptr)&shared) == sizeof n && n == 5, "its memory: %d %r", n);
	CHECK(shared == 77, "ours changed");
	close(fd);
	REQUIRE(ctl(pid, "start") > 0, "start: %r");
	sleep(100);
	CHECK(strcmp(status(pid, 2), "Stopped") != 0, "after start: %s", status(pid, 2));
	CHECK(ctl(pid, "nonsense") < 0, "a nonsense ctl message");
	REQUIRE(ctl(pid, "kill") > 0, "kill: %r");
	w = waitfor(pid);
	CHECK(w->msg[0] != 0, "killed, with an empty status");
	free(w);
	CHECK(strcmp(status(pid, 0), "gone") == 0, "after its end: %s", status(pid, 0));
}

/* floating point: a process's own, across switches and in both of a fork */
static void
fpstate(void)
{
	double x;
	int i, j;
	Waitmsg *w;

	for(i = 0; i < 8; i++)
		if(fork() == 0){
			x = i;
			for(j = 0; j < 2000000; j++){
				x = x*0.5 + i*0.5;
				if(j%200000 == 0)
					sleep(0);
			}
			exits(x == i ? nil : "wrong");
		}
	while((w = wait()) != nil){
		CHECK(w->msg[0] == 0, "%s", w->msg);
		free(w);
	}
}

static Atfcase cases[] = {
	{"memory", "RFMEM, the stack", memory},
	{"groups", "RFFDG, RFCFDG, RFENVG, RFCENVG", groups},
	{"nowait", "RFNOWAIT", nowait},
	{"wait", "wait, await, 100 children", fwait},
	{"exec", "arguments, #!, what is no program", fexec},
	{"notes", "a handler, none, a group, a fault", notes},
	{"time", "sleep, alarm", ticks},
	{"rendezvous", "values, a note, RFREND", rendez},
	{"semaphore", "semacquire, tsemacquire, semrelease", semas},
	{"proc", "status, args, ctl, mem", procdev},
	{"fp", "floating point in several processes", fpstate},
	{nil},
};

void
main(int argc, char **argv)
{
	quotefmtinstall();
	atfmain(argc, argv, cases);
}
