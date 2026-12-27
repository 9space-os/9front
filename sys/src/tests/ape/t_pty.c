#include "apetest.h"

static volatile int ptyalarm, ptyint;

static void ptyonalarm(int s) { (void)s; ptyalarm = 1; }
static void ptyonint(int s) { (void)s; ptyint = 1; }
static volatile int ptywinch;
static void ptyonwinch(int s) { (void)s; ptywinch++; }

/* ms since an earlier ptyms() */
static long
ptyms(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/*
 * the master's output until want shows (10 s at most): what came up to
 * its end in got; what came after it stays for the next call
 */
static char ptybuf[1024];
static int nptybuf;

static int
ptyexpect(int m, char *want, char *got, int ngot)
{
	char *e;
	int k, n;

	ptyalarm = 0;
	alarm(10);
	ptybuf[nptybuf] = 0;
	while((e = strstr(ptybuf, want)) == NULL && nptybuf < (int)sizeof ptybuf - 1 && !ptyalarm){
		k = read(m, ptybuf + nptybuf, sizeof ptybuf - 1 - nptybuf);
		if(k <= 0)
			break;
		nptybuf += k;
		ptybuf[nptybuf] = 0;
	}
	alarm(0);
	n = e != NULL ? (int)(e - ptybuf) + (int)strlen(want) : nptybuf;
	snprintf(got, ngot, "%.*s", n, ptybuf);
	memmove(ptybuf, ptybuf + n, nptybuf - n);
	nptybuf -= n;
	ptybuf[nptybuf] = 0;
	return e != NULL;
}

static void
ptysay(char *fmt, ...)
{
	char buf[128];
	va_list a;

	va_start(a, fmt);
	vsnprintf(buf, sizeof buf, fmt, a);
	va_end(a);
	write(1, buf, strlen(buf));
}

/* /env/name as the kernel has it (APE's getenv has its copy from the start) */
static char*
ptyenv(char *name, char *buf, int n)
{
	char path[64];
	int f, k;

	snprintf(path, sizeof path, "/env/%s", name);
	buf[0] = 0;
	if((f = open(path, O_RDONLY)) >= 0){
		k = read(f, buf, n - 1);
		buf[k > 0 ? k : 0] = 0;
		close(f);
	}
	return buf;
}

/* the programs in the pty: an APE one, then rc */
static void
ptychild(char *name)
{
	struct termios t, cooked;
	struct winsize w;
	char buf[64];
	int s, n, c;

	setsid();
	if((s = open(name, O_RDWR)) < 0 || ioctl(s, TIOCSCTTY, 0) < 0)
		_exit(10);
	dup2(s, 0);
	dup2(s, 1);
	dup2(s, 2);
	if(s > 2)
		close(s);
	ptysay("hi isatty=%d tc=%d\n", isatty(0), tcgetattr(0, &cooked) == 0 && (cooked.c_lflag & ICANON) != 0);
	n = read(0, buf, sizeof buf - 1);
	buf[n > 0 ? n : 0] = 0;
	ptysay("got[%s]\n", buf);
	t = cooked;
	t.c_lflag &= ~(ICANON|ECHO);
	t.c_cc[VMIN] = 1;
	tcsetattr(0, TCSANOW, &t);
	ptysay("raw\n");
	n = read(0, buf, sizeof buf - 1);
	buf[n > 0 ? n : 0] = 0;
	ptysay("rawgot[%s]\n", buf);
	tcsetattr(0, TCSANOW, &cooked);
	memset(&w, 0, sizeof w);
	ioctl(0, TIOCGWINSZ, &w);
	ptysay("ws %d %d\n", w.ws_row, w.ws_col);
	if((c = open("/dev/consctl", O_WRONLY)) >= 0)
		write(c, "rawon", 5);
	ptysay("rawon %d\n", c >= 0);
	n = read(0, buf, 1);
	buf[n > 0 ? n : 0] = 0;
	ptysay("cons[%s]\n", buf);
	/* raw as cons(3)'s: Return's CR stays CR (ssh sends it on as typed) */
	n = read(0, buf, 1);
	ptysay("rawcr %02x\n", n == 1 ? (unsigned char)buf[0] : 0);
	if(c >= 0)
		close(c);
	signal(SIGINT, ptyonint);
	/*
	 * the read for ^C non-canonical with a timeout (VTIME 2 s): the
	 * note may come before the read starts (the parent writes ^C as
	 * soon as it sees "sig"); ptyfs then drops the input, and a read
	 * waiting for a line waited for good.  Either way the handler ran
	 */
	t = cooked;
	t.c_lflag &= ~ICANON;
	t.c_cc[VMIN] = 0;
	t.c_cc[VTIME] = 20;
	tcsetattr(0, TCSANOW, &t);
	ptysay("sig\n");
	n = read(0, buf, sizeof buf);
	tcsetattr(0, TCSANOW, &cooked);
	ptysay("int %d %d\n", ptyint, n);

	/* VMIN and VTIME (ptyfs' timer) */
	t = cooked;
	t.c_lflag &= ~(ICANON|ECHO);
	t.c_cc[VMIN] = 3;
	t.c_cc[VTIME] = 0;
	tcsetattr(0, TCSANOW, &t);
	ptysay("min3\n");
	n = read(0, buf, sizeof buf - 1);
	buf[n > 0 ? n : 0] = 0;
	ptysay("min3[%s]\n", buf);
	t.c_cc[VMIN] = 0;
	t.c_cc[VTIME] = 3;
	tcsetattr(0, TCSANOW, &t);
	{
		long t0 = ptyms(), dt;

		n = read(0, buf, sizeof buf - 1);
		dt = ptyms() - t0;
		ptysay("time0 %d %d\n", n, dt >= 250 && dt < 2000);
	}
	t.c_cc[VMIN] = 5;
	t.c_cc[VTIME] = 2;
	tcsetattr(0, TCSANOW, &t);
	ptysay("inter\n");
	n = read(0, buf, sizeof buf - 1);
	buf[n > 0 ? n : 0] = 0;
	ptysay("inter[%s]\n", buf);
	tcsetattr(0, TCSANOW, &cooked);

	/* SIGWINCH: the size changed, the handler runs */
	signal(SIGWINCH, ptyonwinch);
	ptysay("winch on\n");
	{
		long t0 = ptyms();

		while(ptywinch == 0 && ptyms() - t0 < 5000)
			usleep(10000);
	}
	memset(&w, 0, sizeof w);
	ioctl(0, TIOCGWINSZ, &w);
	ptysay("winch %d ws %d %d\n", ptywinch, w.ws_row, w.ws_col);
	/* vt(1)'s way for native programs (ssh): winchon, then interrupt and the size in /env */
	ptyint = 0;
	signal(SIGINT, ptyonint);
	if((c = open("/dev/consctl", O_WRONLY)) >= 0)
		write(c, "winchon", 7);
	ptysay("vt on\n");
	{
		long t0 = ptyms();

		while(ptyint == 0 && ptyms() - t0 < 5000)
			usleep(10000);
	}
	{
		char l[16], k[16];

		ptysay("vt %d lines %s cols %s\n", ptyint, ptyenv("LINES", l, sizeof l), ptyenv("COLS", k, sizeof k));
	}
	if(c >= 0)
		close(c);
	/* rc after this exec: it must not get "winch" (it would die of it) */
	/* then an rc of its own: interactive on the slave (TIOCSCTTY: fd 0 is /dev/cons), its prompt (set: the guest's own is in the environment) */
	execl("/bin/rc", "rc", "-c", "echo native; x=`{read}; echo rc got $x; prompt=('ptyrc% ' '') exec rc", NULL);
	_exit(11);
}

PTYCASE(pty, "a pty with programs in it")
{
	char got[512], *name;
	struct winsize w = {30, 100, 0, 0};
	int m, st, pid;
	void (*old)(int);

	old = signal(SIGALRM, ptyonalarm);
	m = posix_openpt(O_RDWR|O_NOCTTY);
	check("posix_openpt (ptyfs started)", m >= 0, "%s", strerror(errno));
	if(m < 0)
		return;
	/*
	 * ptyfs is no child of ours: its first proc ends after posting the
	 * service, and its wait message came here (waitpid(-1) returned it,
	 * the SIGCHLD watcher reported it as a child). Without the watcher
	 * WNOHANG says 0 while there is no message, children or not.
	 */
	usleep(300000);
	errno = 0;
	pid = waitpid(-1, &st, WNOHANG);
	check("ptyfs leaves no wait message: waitpid gives no pid", pid <= 0, "%d %d", pid, errno);
	name = ptsname(m);
	check("ptsname: /dev/pttyN", name != NULL && strncmp(name, "/dev/ptty", 9) == 0, "%s", name ? name : "nil");
	check("grantpt, unlockpt", grantpt(m) == 0 && unlockpt(m) == 0, NULL);
	check("TIOCSWINSZ on the master", ioctl(m, TIOCSWINSZ, &w) == 0, "%s", strerror(errno));
	if((pid = fork()) == 0){
		close(m);
		ptychild(name);
	}
	check("the slave a tty with termios; NL is CR NL", ptyexpect(m, "hi isatty=1 tc=1\r\n", got, sizeof got), "%s", got);
	write(m, "abc\177d\r", 6);
	check("a line edited, echoed", ptyexpect(m, "got[abd\r\n]", got, sizeof got) && strstr(got, "abc\b \bd\r\n") != NULL, "%s", got);
	check("raw mode", ptyexpect(m, "raw\r\n", got, sizeof got), "%s", got);
	write(m, "xy", 2);
	check("raw: the bytes at once, no echo", ptyexpect(m, "rawgot[xy]", got, sizeof got) && strcmp(got, "rawgot[xy]") == 0, "%s", got);
	check("TIOCGWINSZ on the slave: the master's size", ptyexpect(m, "ws 30 100", got, sizeof got), "%s", got);
	check("consctl rawon (TIOCSCTTY bound it)", ptyexpect(m, "rawon 1", got, sizeof got), "%s", got);
	write(m, "q", 1);
	check("rawon: a byte, no echo", ptyexpect(m, "cons[q]", got, sizeof got) && strcmp(got, "\r\ncons[q]") == 0, "%s", got);
	write(m, "\r", 1);
	check("rawon: CR stays CR (no ICRNL: ssh sends Return as typed)", ptyexpect(m, "rawcr 0d", got, sizeof got), "%s", got);
	check("SIGINT handler set", ptyexpect(m, "sig\r\n", got, sizeof got), "%s", got);
	write(m, "\003", 1);
	check("^C: interrupt to the note group (SIGINT)", ptyexpect(m, "int 1", got, sizeof got), "%s", got);
	check("VMIN 3: raw mode set", ptyexpect(m, "min3\r\n", got, sizeof got), "%s", got);
	write(m, "a", 1);
	usleep(300000);
	write(m, "bc", 2);
	check("VMIN 3: the read waits for three bytes", ptyexpect(m, "min3[abc]", got, sizeof got), "%s", got);
	check("VMIN 0, VTIME 3: nothing after about 0.3 s", ptyexpect(m, "time0 0 1", got, sizeof got), "%s", got);
	check("VMIN 5, VTIME 2: set", ptyexpect(m, "inter\r\n", got, sizeof got), "%s", got);
	write(m, "xy", 2);
	check("VMIN 5, VTIME 2: the two bytes after a pause of 0.2 s", ptyexpect(m, "inter[xy]", got, sizeof got), "%s", got);
	check("SIGWINCH handler set", ptyexpect(m, "winch on\r\n", got, sizeof got), "%s", got);
	w.ws_row = 40;
	w.ws_col = 120;
	ioctl(m, TIOCSWINSZ, &w);
	check("a new size: SIGWINCH to the program that catches it", ptyexpect(m, "winch 1 ws 40 120", got, sizeof got), "%s", got);
	check("vt(1)'s winchon written to the pty's consctl", ptyexpect(m, "vt on\r\n", got, sizeof got), "%s", got);
	w.ws_row = 33;
	w.ws_col = 99;
	ioctl(m, TIOCSWINSZ, &w);
	check("winchon: a new size posts interrupt, LINES and COLS in /env (vt(1), ssh)", ptyexpect(m, "vt 1 lines 33 cols 99", got, sizeof got), "%s", got);
	check("rc in the pty", ptyexpect(m, "native\r\n", got, sizeof got), "%s", got);
	/* rc took the process over by exec: a new size must not kill it */
	w.ws_row = 50;
	w.ws_col = 132;
	ioctl(m, TIOCSWINSZ, &w);
	usleep(300000);
	write(m, "zz\r", 3);
	check("rc reads a line of it", ptyexpect(m, "rc got zz\r\n", got, sizeof got), "%s", got);
	check("rc without arguments is interactive in the pty: its prompt", ptyexpect(m, "ptyrc% ", got, sizeof got), "%s", got);
	write(m, "exit ''\r", 8);
	nptybuf = 0;
	ptyalarm = 0;
	alarm(10);
	while(read(m, got, sizeof got) > 0)
		;
	alarm(0);
	check("the slave gone: the master reads end of file", !ptyalarm, NULL);
	ptyalarm = 0;
	alarm(10);
	st = -1;
	if(waitpid(pid, &st, 0) < 0)
		kill(pid, SIGKILL);	/* not to hang the tests */
	alarm(0);
	check("the programs exited", st != -1 && WIFEXITED(st) && WEXITSTATUS(st) == 0, "%x", st);
	close(m);

	/* hangup: the master closes under a reader */
	nptybuf = 0;
	m = posix_openpt(O_RDWR);
	name = ptsname(m);
	if((pid = fork()) == 0){
		char b[8];
		int s;

		close(m);
		setsid();
		signal(SIGHUP, SIG_IGN);
		s = open(name, O_RDWR);
		ioctl(s, TIOCSCTTY, 0);
		write(s, "r\n", 2);
		_exit(read(s, b, sizeof b) == 0 ? 7 : 8);
	}
	ptyexpect(m, "r\r\n", got, sizeof got);
	close(m);
	ptyalarm = 0;
	alarm(10);
	st = 0;
	if(waitpid(pid, &st, 0) < 0)
		kill(pid, SIGKILL);
	alarm(0);
	check("the master closed: the slave reads end of file", !ptyalarm && WIFEXITED(st) && WEXITSTATUS(st) == 7, "%x", st);
	signal(SIGALRM, old);
}

ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, pty);
	return atf_no_error();
}
