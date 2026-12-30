#include "apetest.h"

static volatile int nchld;

static void onchld(int s) { (void)s; nchld++; }

/*
 * a child forked while SIGCHLD was not handled, the handler set after: the
 * watcher's wait knows it (it said ECHILD at once, the status was lost)
 */
CASE(sigchldearly, "SIGCHLD of a child that ends at once")
{
	struct sigaction sa;
	int pid, st, r;

	memset(&sa, 0, sizeof sa);
	sa.sa_handler = SIG_DFL;
	sigaction(SIGCHLD, &sa, NULL);
	if((pid = fork()) == 0){
		usleep(200000);
		_exit(9);
	}
	sa.sa_handler = onchld;
	sigaction(SIGCHLD, &sa, NULL);
	st = 0;
	r = waitpid(pid, &st, 0);
	check("waitpid of a child forked before the handler: its status 9", r == pid && WIFEXITED(st) && WEXITSTATUS(st) == 9, "%d %x %d", r, st, errno);
	errno = 0;
	r = waitpid(-1, &st, WNOHANG);
	check("then none left: -1, ECHILD", r == -1 && errno == ECHILD, "%d %d", r, errno);
	signal(SIGCHLD, SIG_DFL);	/* as testsigchld leaves it: the "child" notes interrupt the tests after (buf's select) */
}

CASE(sigchld, "SIGCHLD, wait")
{
	struct sigaction sa;
	int pid, pid2, st, r, i;

	memset(&sa, 0, sizeof sa);
	sa.sa_handler = onchld;
	sigemptyset(&sa.sa_mask);
	check("sigaction SIGCHLD", sigaction(SIGCHLD, &sa, NULL) == 0, NULL);
	if((pid = fork()) == 0)
		_exit(3);
	for(i = 0; i < 500 && nchld == 0; i++)
		usleep(10000);
	check("SIGCHLD when the child exited", nchld == 1, "%d", nchld);
	st = 0;
	r = waitpid(-1, &st, WNOHANG);
	check("waitpid WNOHANG: its pid and status 3", r == pid && WIFEXITED(st) && WEXITSTATUS(st) == 3, "%d %x", r, st);
	errno = 0;
	r = waitpid(-1, &st, WNOHANG);
	check("waitpid WNOHANG with no child left: -1, ECHILD (was 0)", r == -1 && errno == ECHILD, "%d %d", r, errno);
	errno = 0;
	r = waitpid(-1, &st, 0);
	check("waitpid with no child left: -1, ECHILD (hung)", r == -1 && errno == ECHILD, "%d %d", r, errno);
	errno = 0;
	r = waitpid(12345678, &st, 0);
	check("waitpid of a pid that is no child: -1, ECHILD", r == -1 && errno == ECHILD, "%d %d", r, errno);
	if((pid = fork()) == 0){
		usleep(300000);
		_exit(6);
	}
	check("waitpid WNOHANG while a child runs: 0", waitpid(-1, &st, WNOHANG) == 0, NULL);
	r = waitpid(pid, &st, 0);
	check("then its status 6", r == pid && WEXITSTATUS(st) == 6, "%d %x", r, st);
	for(i = 0; i < 100 && nchld < 2; i++)
		usleep(10000);
	if((pid = fork()) == 0){
		usleep(200000);
		_exit(4);
	}
	if((pid2 = fork()) == 0)
		_exit(5);
	st = 0;
	r = waitpid(pid, &st, 0);
	check("waitpid of the later child, the other exited first", r == pid && WEXITSTATUS(st) == 4, "%d %x", r, st);
	r = waitpid(pid2, &st, 0);
	check("then the other's", r == pid2 && WEXITSTATUS(st) == 5, "%d %x", r, st);
	for(i = 0; i < 100 && nchld < 4; i++)
		usleep(10000);
	check("SIGCHLD for each", nchld == 4, "%d", nchld);
	{
		sigset_t set, old;
		int fd[2], ep, n0;
		char c;
		struct epoll_event ev;

		sigemptyset(&set);
		check("sigaddset SIGTERM, SIGCHLD (APE refused them)", sigaddset(&set, SIGTERM) == 0 && sigaddset(&set, SIGCHLD) == 0 &&
			sigismember(&set, SIGCHLD) == 1, NULL);
		sigprocmask(SIG_BLOCK, &set, &old);
		n0 = nchld;
		pipe(fd);
		if((pid = fork()) == 0){
			usleep(100000);
			write(fd[1], "x", 1);	/* after the parent's child below exited */
			_exit(0);
		}
		if((pid2 = fork()) == 0)
			_exit(7);
		r = read(fd[0], &c, 1);
		check("a blocked SIGCHLD interrupts no read", r == 1 && nchld == n0, "%d %d", r, nchld - n0);
		usleep(100000);
		ep = epoll_create1(0);
		memset(&ev, 0, sizeof ev);
		ev.events = EPOLLIN;
		epoll_ctl(ep, EPOLL_CTL_ADD, fd[0], &ev);
		r = epoll_pwait(ep, &ev, 1, 2000, &old);
		check("epoll_pwait opening the mask: the pending SIGCHLD, EINTR", r < 0 && errno == EINTR && nchld > n0, "%d %d", r, nchld - n0);
		sigprocmask(SIG_SETMASK, &old, NULL);
		waitpid(pid, &st, 0);
		waitpid(pid2, &st, 0);
		close(ep);
		close(fd[0]);
		close(fd[1]);
	}
	{
		/* an eventfd written by plain write, as foot's shutdown does: readable on it */
		struct epoll_event ev;
		uint64_t v;
		int e, ep;

		e = eventfd(0, EFD_CLOEXEC|EFD_NONBLOCK);
		ep = epoll_create1(0);
		memset(&ev, 0, sizeof ev);
		ev.events = EPOLLIN;
		epoll_ctl(ep, EPOLL_CTL_ADD, e, &ev);
		v = 1;
		check("eventfd: write(2) on it", write(e, &v, sizeof v) == sizeof v, "%s", strerror(errno));
		check("eventfd: epoll sees it readable", epoll_wait(ep, &ev, 1, 2000) == 1, NULL);
		v = 0;
		check("eventfd: its value read back", read(e, &v, sizeof v) == sizeof v && v == 1, "%llu", (unsigned long long)v);
		close(ep);
		close(e);
	}
	signal(SIGCHLD, SIG_DFL);
	if((pid = fork()) == 0)
		_exit(6);
	r = waitpid(pid, &st, 0);
	check("SIG_DFL: the note ignored, waitpid as before", r == pid && WEXITSTATUS(st) == 6, "%d %x", r, st);
}

/* 9space: blocked signals are kept: sigpending, sigsuspend, sigwait, a mask per thread */
static volatile int sigcount;
static volatile int sigwho;

static void
countsig(int sig)
{
	(void)sig;
	sigcount++;
	sigwho = getpid();
}

static void*
maskthread(void *v)
{
	sigset_t s;
	int *r = v;

	/* its maker's mask, USR1 blocked; now not */
	pthread_sigmask(SIG_BLOCK, NULL, &s);
	r[0] = sigismember(&s, SIGUSR1);
	sigemptyset(&s);
	sigaddset(&s, SIGUSR1);
	pthread_sigmask(SIG_UNBLOCK, &s, NULL);
	r[1] = getpid();
	r[2] = 1;
	while(r[2] == 1)
		usleep(1000);
	return NULL;
}

static void*
waitthread(void *v)
{
	sigset_t s;
	int sig = 0;

	(void)v;
	sigemptyset(&s);
	sigaddset(&s, SIGUSR2);
	sigwait(&s, &sig);
	return (void*)(intptr_t)sig;
}

CASE(masks, "signal masks")
{
	sigset_t s, old, p;
	struct timespec ts;
	siginfo_t si;
	sigjmp_buf jb;
	pthread_t t;
	void *ret;
	static int r[3];
	int i, n, st;

	signal(SIGUSR1, countsig);
	signal(SIGUSR2, countsig);
	sigemptyset(&s);
	sigaddset(&s, SIGUSR1);
	sigprocmask(SIG_BLOCK, &s, &old);
	raise(SIGUSR1);
	sigpending(&p);
	n = sigcount;
	i = sigismember(&p, SIGUSR1);
	sigprocmask(SIG_SETMASK, &old, NULL);
	check("a blocked signal waits for the unblocking", n == 0 && i == 1 && sigcount == 1, "%d handled, pending %d, then %d", n, i, sigcount);
	sigpending(&p);
	check("and is pending no longer", !sigismember(&p, SIGUSR1), NULL);

	sigprocmask(SIG_BLOCK, &s, NULL);
	raise(SIGUSR1);
	i = sigsuspend(&old);
	st = errno;
	raise(SIGUSR1);
	check("sigsuspend", i == -1 && st == EINTR && sigcount == 2, "%d, errno %d, %d handled", i, st, sigcount);
	i = 0;
	check("sigwait takes a pending one", sigwait(&s, &i) == 0 && i == SIGUSR1 && sigcount == 2, "signal %d, %d handled", i, sigcount);
	ts.tv_sec = 0;
	ts.tv_nsec = 50*1000*1000;
	i = sigtimedwait(&s, &si, &ts);
	check("sigtimedwait: the time", i == -1 && errno == EAGAIN, "%d, errno %d", i, errno);
	fflush(stdout);
	if((i = fork()) == 0){
		usleep(100*1000);
		kill(getppid(), SIGUSR1);
		_exit(0);
	}
	n = sigwaitinfo(&s, &si);
	waitpid(i, &st, 0);
	check("sigwaitinfo waits", n == SIGUSR1 && si.si_signo == SIGUSR1 && sigcount == 2, "%d", n);

	if(sigsetjmp(jb, 1) == 0){
		sigprocmask(SIG_UNBLOCK, &s, NULL);
		siglongjmp(jb, 1);
	}
	sigprocmask(SIG_BLOCK, NULL, &p);
	check("siglongjmp restores the mask", p == s, "%lx, not %lx", (long)p, (long)s);

	r[2] = 0;
	pthread_create(&t, NULL, maskthread, r);
	while(r[2] == 0)
		usleep(1000);
	kill(getpid(), SIGUSR1);
	for(i = 0; i < 1000 && sigcount == 2; i++)
		usleep(1000);
	check("a thread that does not block it takes the program's signal", r[0] == 1 && sigcount == 3 && sigwho == r[1], "inherited %d, %d handled, by %d, not %d", r[0], sigcount, sigwho, r[1]);
	pthread_kill(t, SIGUSR2);
	for(i = 0; i < 1000 && sigcount == 3; i++)
		usleep(1000);
	check("pthread_kill", sigcount == 4 && sigwho == r[1], "%d handled, by %d", sigcount, sigwho);
	r[2] = 2;
	pthread_join(t, NULL);

	sigaddset(&s, SIGUSR2);
	sigprocmask(SIG_BLOCK, &s, NULL);
	pthread_create(&t, NULL, waitthread, NULL);
	usleep(50*1000);
	kill(getpid(), SIGUSR2);
	pthread_join(t, &ret);
	check("sigwait in a thread", (int)(intptr_t)ret == SIGUSR2 && sigcount == 4, "signal %d, %d handled", (int)(intptr_t)ret, sigcount);
	sigprocmask(SIG_SETMASK, &old, NULL);
	signal(SIGUSR1, SIG_DFL);
	signal(SIGUSR2, SIG_DFL);
	check("strsignal", strcmp(strsignal(SIGINT), "Interrupt") == 0, "%s", strsignal(SIGINT));
}

/* sleep, nanosleep and alarm: what is left */
static void
onalarm(int s)
{
}

CASE(sleep, "sleep, alarm, pause")
{
	struct timespec t, r;
	int n;

	signal(SIGALRM, onalarm);
	alarm(100);
	n = alarm(1);
	check("alarm: seconds left", n == 100 || n == 99, "%d", n);
	t.tv_sec = 30;
	t.tv_nsec = 0;
	r.tv_sec = 0;
	n = nanosleep(&t, &r);
	check("nanosleep interrupted", n == -1 && errno == EINTR && r.tv_sec >= 27 && r.tv_sec < 30, "%d %s %ld", n, strerror(errno), (long)r.tv_sec);
	alarm(1);
	n = sleep(30);
	check("sleep: seconds left", n >= 27 && n <= 30, "%d", n);
	alarm(0);
	{	/* a timerfd by itself */
		struct itimerspec it;
		struct pollfd p;
		uint64_t c1, c2;

		p.fd = timerfd_create(CLOCK_REALTIME, 0);
		p.events = POLLIN;
		memset(&it, 0, sizeof it);
		it.it_value.tv_nsec = it.it_interval.tv_nsec = 200000000;
		timerfd_settime(p.fd, 0, &it, NULL);
		c1 = c2 = 0;
		n = read(p.fd, &c1, sizeof c1);
		check("timerfd: read waits for it", n == 8 && c1 == 1, "%d", n);
		n = poll(&p, 1, 3000);
		check("timerfd: poll sees it", n == 1 && read(p.fd, &c2, sizeof c2) == 8 && c2 >= 1, "%d", n);
		close(p.fd);
	}
	n = getgroups(0, NULL);
	check("getgroups", n >= 1, "%d %s", n, strerror(errno));
	n = open("/tmp/setfl", O_WRONLY|O_CREAT|O_TRUNC, 0600);
	fcntl(n, F_SETFL, O_NONBLOCK);
	check("F_SETFL keeps the access mode", (fcntl(n, F_GETFL) & O_ACCMODE) == O_WRONLY, "%x", fcntl(n, F_GETFL));
	close(n);
	unlink("/tmp/setfl");
}

/* waitid: WNOWAIT leaves the child for the next wait, with SIGCHLD's watcher and without */
static void
waitidonce(const char *how)
{
	siginfo_t si;
	int pid, st, r;

	if((pid = fork()) == 0){
		usleep(100000);
		_exit(5);
	}
	memset(&si, 1, sizeof si);
	r = waitid(P_PID, pid, &si, WEXITED|WNOHANG);
	check("waitid WNOHANG while the child runs: 0, si_pid 0", r == 0 && si.si_pid == 0, "%s: %d %d", how, r, si.si_pid);
	r = waitid(P_PID, pid, &si, WEXITED|WNOWAIT);
	check("waitid WNOWAIT: pid, CLD_EXITED, 5", r == 0 && si.si_pid == pid && si.si_signo == SIGCHLD && si.si_code == CLD_EXITED && si.si_status == 5, "%s: %d %d %d %d", how, r, si.si_pid, si.si_code, si.si_status);
	memset(&si, 0, sizeof si);
	r = waitid(P_ALL, 0, &si, WEXITED|WNOWAIT|WNOHANG);
	check("the same again, of any child", r == 0 && si.si_pid == pid && si.si_status == 5, "%s: %d %d", how, r, si.si_pid);
	st = 0;
	r = waitpid(pid, &st, 0);
	check("waitpid still has it", r == pid && WIFEXITED(st) && WEXITSTATUS(st) == 5, "%s: %d %x", how, r, st);
	errno = 0;
	r = waitid(P_PID, pid, &si, WEXITED|WNOHANG);
	check("then none: ECHILD", r == -1 && errno == ECHILD, "%s: %d %d", how, r, errno);
	errno = 0;
	check("waitid without a kind: EINVAL", waitid(P_ALL, 0, &si, WNOHANG) == -1 && errno == EINVAL, "%d", errno);
}

CASE(waitid, "waitid")
{
	struct sigaction sa;
	siginfo_t si;
	int pid, r;

	signal(SIGCHLD, SIG_DFL);
	waitidonce("no handler");
	if((pid = fork()) == 0){
		pause();
		_exit(0);
	}
	usleep(100000);
	kill(pid, SIGKILL);
	r = waitid(P_PID, pid, &si, WEXITED);
	check("a killed child: CLD_KILLED, SIGKILL", r == 0 && si.si_pid == pid && si.si_code == CLD_KILLED && si.si_status == SIGKILL, "%d %d %d", r, si.si_code, si.si_status);
	memset(&sa, 0, sizeof sa);
	sa.sa_handler = onchld;
	sigaction(SIGCHLD, &sa, NULL);
	waitidonce("handler");
	signal(SIGCHLD, SIG_DFL);
}

/* fd's next record within ms: its signal, 0 if there is none */
static int
sfdnext(int fd, struct signalfd_siginfo *si, int ms)
{
	struct pollfd p;

	p.fd = fd;
	p.events = POLLIN;
	p.revents = 0;
	if(poll(&p, 1, ms) != 1 || read(fd, si, sizeof *si) != sizeof *si)
		return 0;
	return si->ssi_signo;
}

static volatile int nterm;

static void onterm(int s) { (void)s; nterm++; }

CASE(signalfd, "signalfd")
{
	struct signalfd_siginfo si;
	sigset_t set, old;
	int fd, pid, r, i;

	check("a record has 128 bytes", sizeof si == 128, "%d", (int)sizeof si);
	signal(SIGTERM, onterm);
	sigemptyset(&set);
	sigaddset(&set, SIGTERM);
	sigprocmask(SIG_BLOCK, &set, &old);
	kill(getpid(), SIGTERM);	/* pending before signalfd */
	fd = signalfd(-1, &set, SFD_NONBLOCK|SFD_CLOEXEC);
	check("signalfd", fd >= 0, "%s", strerror(errno));
	check("FD_CLOEXEC", fcntl(fd, F_GETFD) & FD_CLOEXEC, NULL);
	r = sfdnext(fd, &si, 2000);
	check("a signal pending before it", r == SIGTERM, "%d", r);
	errno = 0;
	r = read(fd, &si, sizeof si);
	check("no other: EAGAIN", r == -1 && errno == EAGAIN, "%d %d", r, errno);
	kill(getpid(), SIGTERM);
	r = sfdnext(fd, &si, 2000);
	check("one that comes after", r == SIGTERM && nterm == 0, "%d, handler %d", r, nterm);

	sigaddset(&set, SIGCHLD);
	sigprocmask(SIG_BLOCK, &set, NULL);
	check("another set for it", signalfd(fd, &set, 0) == fd, "%s", strerror(errno));
	if((pid = fork()) == 0){
		usleep(100000);
		_exit(3);
	}
	r = sfdnext(fd, &si, 3000);
	check("SIGCHLD with pid and status", r == SIGCHLD && si.ssi_pid == pid && si.ssi_code == CLD_EXITED && si.ssi_status == 3, "%d %d %d", r, si.ssi_pid, si.ssi_status);
	check("the child is still there for waitpid", waitpid(pid, &r, 0) == pid && WEXITSTATUS(r) == 3, "%x", r);

	close(fd);
	errno = 0;
	check("signalfd for a closed one: EINVAL", signalfd(fd, &set, 0) == -1 && errno == EINVAL, "%d", errno);
	usleep(100000);
	kill(getpid(), SIGTERM);
	usleep(100000);
	check("closed: the signal stays pending", nterm == 0, "%d", nterm);
	sigprocmask(SIG_SETMASK, &old, NULL);
	for(i = 0; i < 100 && nterm == 0; i++)
		usleep(10000);
	check("and reaches the handler when unblocked", nterm == 1, "%d", nterm);
	signal(SIGTERM, SIG_DFL);
}

ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, sigchldearly);
	ATF_TP_ADD_TC(tp, sigchld);
	ATF_TP_ADD_TC(tp, waitid);
	ATF_TP_ADD_TC(tp, signalfd);
	ATF_TP_ADD_TC(tp, masks);
	ATF_TP_ADD_TC(tp, sleep);
	return atf_no_error();
}
