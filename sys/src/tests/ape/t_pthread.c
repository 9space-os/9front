#include "apetest.h"

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static pthread_cond_t cv = PTHREAD_COND_INITIALIZER;
static long counter;
static int ready, others;
static pthread_t mainself;

static void *
worker(void *v)
{
	int i;

	for(i = 0; i < 20000; i++){
		pthread_mutex_lock(&mu);
		counter++;
		pthread_mutex_unlock(&mu);
	}
	pthread_mutex_lock(&mu);
	ready++;
	if(!pthread_equal(pthread_self(), mainself))
		others++;
	pthread_cond_broadcast(&cv);
	pthread_mutex_unlock(&mu);
	return v;
}

CASE(threads, "mutexes, condition variables")
{
	pthread_t t[4];
	void *r;
	int i, ok;

	mainself = pthread_self();
	check("pthread_self", pthread_equal(mainself, pthread_self()), NULL);
	ok = 1;
	for(i = 0; i < 4; i++)
		ok &= pthread_create(&t[i], NULL, worker, (void*)(uintptr_t)i) == 0;
	check("pthread_create", ok, NULL);
	pthread_mutex_lock(&mu);
	while(ready < 4)
		pthread_cond_wait(&cv, &mu);
	pthread_mutex_unlock(&mu);
	ok = 1;
	for(i = 0; i < 4; i++)
		ok &= pthread_join(t[i], &r) == 0 && r == (void*)(uintptr_t)i;
	check("pthread_join", ok, NULL);
	check("mutex: 4 x 20000", counter == 80000, "%ld", counter);
	check("pthread_self in threads", others == 4, "%d", others);
}

/* 9space: pthread_cleanup_push/pop: pop(0) drops, pop(1) runs, pthread_exit
 * runs the rest, last pushed first */
static char cleanorder[8];
static int ncleanorder;

static void
cleanup(void *v)
{
	cleanorder[ncleanorder++] = *(char*)v;
}

static void *
cleanthread(void *v)
{
	static char a = 'a', b = 'b', c = 'c', d = 'd';

	pthread_cleanup_push(cleanup, &a);
	pthread_cleanup_push(cleanup, &b);
	pthread_cleanup_push(cleanup, &c);
	pthread_cleanup_pop(0);
	pthread_cleanup_push(cleanup, &d);
	pthread_cleanup_pop(1);
	pthread_exit(v);
	pthread_cleanup_pop(0);
	pthread_cleanup_pop(0);
	return NULL;
}

CASE(cleanup, "pthread_cleanup_push")
{
	pthread_t t;
	void *r;

	r = NULL;
	check("pthread_cleanup_push/pop, pthread_exit runs the rest",
		pthread_create(&t, NULL, cleanthread, (void*)7) == 0 && pthread_join(t, &r) == 0 &&
		r == (void*)7 && ncleanorder == 3 && memcmp(cleanorder, "dba", 3) == 0,
		"%.*s", ncleanorder, cleanorder);
}

/*
 * 9space: kill(2) of a signal already pending succeeds (POSIX), also when
 * the proc's queue of notes is full (it said EPERM): a stopped child gets
 * ten SIGUSR1, then a different note fails while the queue is full
 */
static volatile int usr1count;

static void
countusr1(int sig)
{
	usr1count++;
}

CASE(killpending, "pthread_kill, pending signals")
{
	int p[2], i, ok, st, fd, last;
	pid_t pid;
	char buf[64], c;

	if(pipe(p) < 0)
		return;
	pid = fork();
	if(pid == 0){
		/*
		 * spins without system calls: a stop (ctl) takes it at a clock
		 * interrupt (one sleeping in pause would never get to it)
		 */
		signal(SIGUSR1, countusr1);
		write(p[1], "r", 1);
		for(last = 0;;)
			if(usr1count != last){
				last = usr1count;
				c = '0' + last;
				write(p[1], &c, 1);
			}
	}
	read(p[0], &c, 1);
	snprintf(buf, sizeof buf, "/proc/%d/ctl", pid);
	fd = open(buf, O_WRONLY);
	ok = fd >= 0 && write(fd, "stop", 4) == 4;
	check("stop the child", ok, "%s", strerror(errno));
	for(i = 0; ok && i < 10; i++)
		ok = kill(pid, SIGUSR1) == 0;
	check("ten SIGUSR1 to a stopped proc: all posted", ok, "the %dth: %s", i, strerror(errno));
	check("a different one with the queue full: fails", kill(pid, SIGUSR2) < 0, NULL);
	if(fd >= 0){
		write(fd, "start", 5);
		close(fd);
	}
	/* delivered: once per note queued (5), not ten times */
	sleep(1);
	kill(pid, SIGKILL);
	waitpid(pid, &st, 0);
	close(p[1]);
	i = 0;
	while(read(p[0], &c, 1) == 1)
		i = c - '0';
	close(p[0]);
	check("the child handled it, once per queued note", i >= 1 && i <= 5, "%d", i);
}

/*
 * 9space: fork's child keeps the forking thread's values of pthread keys,
 * from main and from a thread: the port gcc's __thread is emutls on them
 * (this test's own build, the host gcc, has none: no __thread here)
 */
static pthread_key_t forkkey;

static int
forkkeeps(int v)
{
	pid_t pid;
	int st;

	pthread_setspecific(forkkey, (void*)(uintptr_t)v);
	pid = fork();
	if(pid == 0)
		_exit(pthread_getspecific(forkkey) == (void*)(uintptr_t)v ? 0 : 1);
	return pid > 0 && waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0;
}

/* a child that a thread forked: the same pthread_self, and its return from the thread's function ends the child */
static void *
forkself(void *v)
{
	pthread_t me;
	int pid, st;

	me = pthread_self();
	pid = fork();
	if(pid == 0){
		if(!pthread_equal(me, pthread_self()))
			_exit(9);
		return NULL;
	}
	st = -1;
	waitpid(pid, &st, 0);
	return (void*)(uintptr_t)st;
}

static void *
forkthread(void *v)
{
	return (void*)(uintptr_t)forkkeeps(23);
}

CASE(forktls, "thread-specific data after fork")
{
	pthread_t t;
	void *r;

	pthread_key_create(&forkkey, NULL);
	check("fork from main: the child keeps its key values", forkkeeps(17), NULL);
	r = (void*)1;
	check("fork from a thread: the child has its pthread_self, returns from it",
		pthread_create(&t, NULL, forkself, NULL) == 0 && pthread_join(t, &r) == 0 && r == NULL, "%p", r);
	check("fork from a thread: the child keeps its values",
		pthread_create(&t, NULL, forkthread, NULL) == 0 && pthread_join(t, &r) == 0 && r == (void*)1, NULL);
}

/*
 * 9space: sigaltstack (notestack(2)): a handler runs on the stack set,
 * which says SS_ONSTACK there and cannot be changed from it; a thread
 * starts without one, a forked child keeps it
 */
static char *altbase;
static volatile uintptr_t althere;
static volatile int altflags, altchange;

static void
althandler(int sig)
{
	stack_t cur, nw;
	char here;

	althere = (uintptr_t)&here;
	altflags = sigaltstack(NULL, &cur) == 0 ? cur.ss_flags : -1;
	nw.ss_sp = altbase;
	nw.ss_size = SIGSTKSZ;
	nw.ss_flags = 0;
	altchange = sigaltstack(&nw, NULL) < 0 && errno == EPERM;
}

static void *
altthread(void *v)
{
	stack_t cur;

	return (void*)(uintptr_t)(sigaltstack(NULL, &cur) == 0 && cur.ss_flags == SS_DISABLE);
}

CASE(altstack, "sigaltstack")
{
	struct sigaction sa;
	stack_t ss, cur;
	pthread_t t;
	void *r;
	int st;
	pid_t pid;

	check("sigaltstack: none at first", sigaltstack(NULL, &cur) == 0 && cur.ss_flags == SS_DISABLE, "%d", cur.ss_flags);
	altbase = malloc(SIGSTKSZ);
	ss.ss_sp = altbase;
	ss.ss_size = MINSIGSTKSZ - 1;
	ss.ss_flags = 0;
	check("sigaltstack below MINSIGSTKSZ: ENOMEM", sigaltstack(&ss, NULL) < 0 && errno == ENOMEM, NULL);
	ss.ss_size = SIGSTKSZ;
	check("sigaltstack set", sigaltstack(&ss, NULL) == 0 && sigaltstack(NULL, &cur) == 0 &&
		cur.ss_sp == altbase && cur.ss_size == SIGSTKSZ && cur.ss_flags == 0, NULL);
	memset(&sa, 0, sizeof sa);
	sa.sa_handler = althandler;
	sa.sa_flags = SA_ONSTACK;
	sigaction(SIGUSR1, &sa, NULL);
	raise(SIGUSR1);
	check("the handler runs on the alternate stack",
		althere > (uintptr_t)altbase && althere <= (uintptr_t)altbase + SIGSTKSZ,
		"%#" PRIxPTR " not in %p+%d", althere, altbase, SIGSTKSZ);
	check("SS_ONSTACK in the handler", altflags == SS_ONSTACK, "%d", altflags);
	check("no change while on it: EPERM", altchange, NULL);
	check("a thread starts without one",
		pthread_create(&t, NULL, altthread, NULL) == 0 && pthread_join(t, &r) == 0 && r == (void*)1, NULL);
	pid = fork();
	if(pid == 0)
		_exit(sigaltstack(NULL, &cur) == 0 && cur.ss_sp == altbase && cur.ss_flags == 0 ? 0 : 1);
	check("a forked child keeps it", pid > 0 && waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0, NULL);
	ss.ss_flags = SS_DISABLE;
	check("SS_DISABLE", sigaltstack(&ss, NULL) == 0 && sigaltstack(NULL, &cur) == 0 && cur.ss_flags == SS_DISABLE, NULL);
	althere = 0;
	raise(SIGUSR1);
	check("then the handler runs on the stack it interrupted",
		althere != 0 && (althere <= (uintptr_t)altbase || althere > (uintptr_t)altbase + SIGSTKSZ), NULL);
	signal(SIGUSR1, SIG_DFL);
	free(altbase);
}

/* main's locals shared with threads: main runs on shared memory (pthread.c's
 * __plan9_mainstack, from APE's _apemain: the tree links without --wrap=main) */
struct Shared {
	pthread_mutex_t	mu;
	long	n;
};

static void *
addlocal(void *v)
{
	struct Shared *sh = v;
	int i;

	for(i = 0; i < 10000; i++){
		pthread_mutex_lock(&sh->mu);
		sh->n++;
		pthread_mutex_unlock(&sh->mu);
	}
	return NULL;
}

CASE(locals, "threads' stacks and shared data")
{
	struct Shared sh;
	pthread_t t[2];

	pthread_mutex_init(&sh.mu, NULL);
	sh.n = 0;
	pthread_create(&t[0], NULL, addlocal, &sh);
	pthread_create(&t[1], NULL, addlocal, &sh);
	pthread_join(t[0], NULL);
	pthread_join(t[1], NULL);
	check("threads on main's locals", sh.n == 20000, "%ld", sh.n);
}

static mtx_t c11m;
static cnd_t c11c;
static int c11v;
static tss_t c11k;
static once_flag c11once = ONCE_FLAG_INIT;
static int c11ones;

static void c11one(void) { c11ones++; }

static int
c11thread(void *a)
{
	tss_set(c11k, a);
	mtx_lock(&c11m);
	c11v = (int)(intptr_t)tss_get(c11k);
	cnd_signal(&c11c);
	mtx_unlock(&c11m);
	call_once(&c11once, c11one);
	return 42;
}

CASE(c11threads, "C11 threads")
{
	thrd_t t;
	int r;
	struct timespec ts;

	check("mtx_init, cnd_init, tss_create", mtx_init(&c11m, mtx_plain) == thrd_success &&
		cnd_init(&c11c) == thrd_success && tss_create(&c11k, NULL) == thrd_success, NULL);
	call_once(&c11once, c11one);
	mtx_lock(&c11m);
	check("thrd_create", thrd_create(&t, c11thread, (void*)7) == thrd_success, NULL);
	while(c11v == 0)
		cnd_wait(&c11c, &c11m);
	mtx_unlock(&c11m);
	check("the thread's tss and the condition", c11v == 7, "%d", c11v);
	check("thrd_join: its result", thrd_join(t, &r) == thrd_success && r == 42, "%d", r);
	check("call_once: once", c11ones == 1, "%d", c11ones);
	check("tss_get in main: not the thread's", tss_get(c11k) == NULL, NULL);
	mtx_init(&c11m, mtx_recursive);
	check("mtx_recursive: twice", mtx_lock(&c11m) == thrd_success && mtx_trylock(&c11m) == thrd_success, NULL);
	mtx_unlock(&c11m);
	mtx_unlock(&c11m);
	timespec_get(&ts, TIME_UTC);
	ts.tv_nsec += 20000000;
	if(ts.tv_nsec >= 1000000000){
		ts.tv_sec++;
		ts.tv_nsec -= 1000000000;
	}
	mtx_lock(&c11m);
	check("cnd_timedwait: thrd_timedout", cnd_timedwait(&c11c, &c11m, &ts) == thrd_timedout, NULL);
	mtx_unlock(&c11m);
	ts.tv_sec = 0;
	ts.tv_nsec = 1000000;
	check("thrd_sleep", thrd_sleep(&ts, NULL) == 0, NULL);
}

/* getpid is the program's in every thread, and in a thread's child its own */
static void *
pidthread(void *v)
{
	int *r = v, st, p;

	r[0] = getpid();
	p = fork();
	if(p == 0)
		_exit(getpid() != r[0] && getppid() == r[0] ? 7 : 1);
	st = 0;
	waitpid(p, &st, 0);
	r[1] = WIFEXITED(st) ? WEXITSTATUS(st) : -1;
	return NULL;
}

CASE(pid, "getpid in threads")
{
	pthread_t t;
	int r[2] = { 0, 0 };

	pthread_create(&t, NULL, pidthread, r);
	pthread_join(t, NULL);
	check("getpid in a thread", r[0] == getpid(), "%d %d", r[0], getpid());
	check("getpid, getppid in a thread's child", r[1] == 7, "%d", r[1]);
}

ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, threads);
	ATF_TP_ADD_TC(tp, cleanup);
	ATF_TP_ADD_TC(tp, killpending);
	ATF_TP_ADD_TC(tp, forktls);
	ATF_TP_ADD_TC(tp, altstack);
	ATF_TP_ADD_TC(tp, locals);
	ATF_TP_ADD_TC(tp, c11threads);
	ATF_TP_ADD_TC(tp, pid);
	return atf_no_error();
}
