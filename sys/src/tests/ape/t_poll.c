#include "apetest.h"

static int pfd[2];

static void *
writer(void *v)
{
	usleep(200*1000);
	write(pfd[1], "hello", 5);
	return v;
}

CASE(select, "select and poll on pipes")
{
	char buf[16];
	pthread_t w;
	fd_set rf;
	struct timeval tv;
	struct pollfd pf;
	int n;

	if(pipe(pfd) < 0){
		check("pipe", 0, "%s", strerror(errno));
		return;
	}
	pf.fd = pfd[0];
	pf.events = POLLIN;
	check("poll: nothing yet", poll(&pf, 1, 100) == 0, NULL);
	pthread_create(&w, NULL, writer, NULL);
	FD_ZERO(&rf);
	FD_SET(pfd[0], &rf);
	tv.tv_sec = 5;
	tv.tv_usec = 0;
	n = select(pfd[0]+1, &rf, NULL, NULL, &tv);
	check("select: a thread's write", n == 1 && FD_ISSET(pfd[0], &rf), "%d", n);
	check("poll: ready", poll(&pf, 1, 0) == 1 && (pf.revents & POLLIN), NULL);
	n = read(pfd[0], buf, sizeof buf);
	check("read after select", n == 5 && memcmp(buf, "hello", 5) == 0, "%d", n);
	pthread_join(w, NULL);
}

/*
 * APE's read buffering (ap/gnu/buf.c) without threads: a forked child
 * writes; more than a buffer holds (PERFDMAX 16K: the copy proc waits
 * for room); the end (EOF, POLLHUP); two descriptors; close of a buffered
 * descriptor (its copy proc goes); fork after buffering (the child reads
 * its descriptor itself).
 */
CASE(buf, "select's buffers: dup, close, fork, the end")
{
	char buf[8192], c;
	int a[2], b[2], n, total, st, ok;
	pid_t pid;
	fd_set rf;
	struct timeval tv;
	struct pollfd pf[2];
	long want;
	int i;

	if(pipe(a) < 0 || pipe(b) < 0){
		check("buf: pipes", 0, "%s", strerror(errno));
		return;
	}
	pid = fork();
	if(pid == 0){
		close(a[0]);
		close(b[0]);
		usleep(100*1000);
		write(b[1], "B", 1);	/* the second descriptor first */
		for(i = 0; i < 100000; i++){	/* 100000 bytes: six buffers */
			c = i % 251;
			write(a[1], &c, 1);
		}
		close(a[1]);
		close(b[1]);
		_exit(0);
	}
	close(a[1]);
	close(b[1]);
	FD_ZERO(&rf);
	FD_SET(a[0], &rf);
	FD_SET(b[0], &rf);
	tv.tv_sec = 5;
	tv.tv_usec = 0;
	n = select((a[0] > b[0] ? a[0] : b[0]) + 1, &rf, NULL, NULL, &tv);
	check("buf: select on two, without threads", n >= 1 && (FD_ISSET(a[0], &rf) || FD_ISSET(b[0], &rf)), "%d", n);
	pf[0].fd = b[0];
	pf[0].events = POLLIN;
	n = poll(pf, 1, 5000);
	check("buf: poll, the second", n == 1 && (pf[0].revents & POLLIN) && read(b[0], &c, 1) == 1 && c == 'B', "%d", n);
	/* all of it, through select, in order */
	total = 0;
	ok = 1;
	for(;;){
		FD_ZERO(&rf);
		FD_SET(a[0], &rf);
		tv.tv_sec = 5;
		tv.tv_usec = 0;
		if(select(a[0]+1, &rf, NULL, NULL, &tv) != 1){
			ok = 0;
			break;
		}
		n = read(a[0], buf, sizeof buf);
		if(n <= 0)
			break;
		for(i = 0; i < n; i++)
			if((unsigned char)buf[i] != (total+i) % 251)
				ok = 0;
		total += n;
	}
	want = 100000;
	check("buf: 100000 bytes through select, in order, then EOF", ok && total == want && n == 0, "%d bytes, ok %d", total, ok);
	pf[0].fd = a[0];
	pf[0].events = POLLIN;
	check("buf: poll after the end: POLLHUP", poll(pf, 1, 0) == 1 && (pf[0].revents & POLLHUP), "%x", pf[0].revents);
	pf[1].fd = b[0];
	pf[1].events = POLLIN;
	n = poll(pf+1, 1, 5000);
	check("buf: the second's end", n == 1 && read(b[0], &c, 1) == 0, "%d", n);
	check("buf: close of buffered descriptors", close(a[0]) == 0 && close(b[0]) == 0, NULL);
	check("buf: the writer", waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0, "%x", st);

	/* close while the copy proc waits in a read: it goes */
	if(pipe(a) < 0)
		return;
	pf[0].fd = a[0];
	pf[0].events = POLLIN;
	check("buf: poll times out", poll(pf, 1, 50) == 0, NULL);
	check("buf: close with a copy proc reading", close(a[0]) == 0, NULL);
	close(a[1]);

	/* fork after buffering: the child reads the descriptor itself */
	if(pipe(a) < 0)
		return;
	pf[0].fd = a[0];
	pf[0].events = POLLIN;
	poll(pf, 1, 10);
	pid = fork();
	if(pid == 0){
		n = read(a[0], buf, sizeof buf);
		_exit(n == 2 && memcmp(buf, "hi", 2) == 0 ? 0 : 1);
	}
	usleep(100*1000);
	write(a[1], "hi", 2);
	/* the parent's copy proc may take it first: then give it back */
	usleep(100*1000);
	if(poll(pf, 1, 0) == 1){
		n = read(a[0], buf, sizeof buf);
		write(a[1], buf, n);
	}
	check("buf: fork after buffering", waitpid(pid, &st, 0) == pid && WIFEXITED(st) && WEXITSTATUS(st) == 0, "%x", st);
	close(a[0]);
	close(a[1]);
}

/* 9space: writes with O_NONBLOCK, poll of a full pipe or connection, a stack's guard page */
static void
nonblockwrite(char *what, int w, int r)
{
	static char big[256*1024];
	struct pollfd pf;
	char name[100];
	long total, got;
	int i, n, e, full, room;

	fcntl(w, F_SETFL, fcntl(w, F_GETFL) | O_NONBLOCK);
	total = 0;
	e = 0;
	for(i = 0; i < 2000; i++){
		n = write(w, big, sizeof big);
		if(n <= 0){
			e = n < 0 ? errno : -1;
			break;
		}
		total += n;
	}
	snprintf(name, sizeof name, "%s: a full one gives EAGAIN", what);
	check(name, e == EAGAIN && total > 0, "errno %d after %ld bytes", e, total);
	pf.fd = w;
	pf.events = POLLOUT;
	pf.revents = 0;
	full = poll(&pf, 1, 50);
	for(got = 0; got < total; got += n)
		if((n = read(r, big, sizeof big)) <= 0)
			break;
	pf.revents = 0;
	room = poll(&pf, 1, 5000);
	snprintf(name, sizeof name, "%s: poll says when there is room", what);
	check(name, full == 0 && room == 1 && (pf.revents & POLLOUT) && got == total, "full %d, room %d, %ld of %ld read", full, room, got, total);
}

static void*
overrun(void *v)
{
	pthread_attr_t a;
	void *lo;
	size_t size;

	if(pthread_getattr_np(pthread_self(), &a) != 0 || pthread_attr_getstack(&a, &lo, &size) != 0)
		_exit(3);
	if((char*)&a < (char*)lo || (char*)&a >= (char*)lo + size)
		_exit(4);
	((volatile char*)lo)[4096] = 1;	/* the lowest byte above the guard page */
	if(v != NULL)
		((volatile char*)lo)[100] = 1;
	_exit(0);
	return NULL;
}

static void*
_exitthread(void *v)
{
	(void)v;
	_exit(42);
	return NULL;
}

static void*
exitthread(void *v)
{
	(void)v;
	exit(43);
	return NULL;
}

CASE(nonblock, "O_NONBLOCK on pipes, thread stacks, exit from a thread")
{
	pthread_t t;
	int p[2], i, st[4];

	if(pipe(p) == 0){
		nonblockwrite("pipe", p[1], p[0]);
		close(p[0]);
		close(p[1]);
	}
	if(socketpair(AF_UNIX, SOCK_STREAM, 0, p) == 0){
		nonblockwrite("socketpair", p[1], p[0]);
		close(p[0]);
		close(p[1]);
	}
	for(i = 0; i < 2; i++){
		st[i] = -1;
		fflush(stdout);
		if(fork() == 0){
			pthread_create(&t, NULL, i ? exitthread : _exitthread, NULL);
			pause();
			_exit(5);
		}
		wait(&st[i]);
	}
	check("the status is the thread's that ends the program", WIFEXITED(st[0]) && WEXITSTATUS(st[0]) == 42 && WIFEXITED(st[1]) && WEXITSTATUS(st[1]) == 43,
		"_exit %#x, exit %#x", st[0], st[1]);
	for(i = 0; i < 4; i++){		/* thread, main; in bounds, over the end */
		st[i] = -1;
		fflush(stdout);
		if(fork() == 0){
			if(i & 2)
				overrun(i & 1 ? &i : NULL);
			pthread_create(&t, NULL, overrun, i & 1 ? &i : NULL);
			pause();
			_exit(5);
		}
		wait(&st[i]);
	}
	/* 3: main is on the kernel's stack: a program not linked by toolchain/gcc's gcc */
	check("pthread_getattr_np: the stack", st[0] == 0 && (st[2] == 0 || WEXITSTATUS(st[2]) == 3), "thread %#x, main %#x", st[0], st[2]);
	{
		sem_t *s, *s2;
		struct timespec ts;
		int v, x, y;

		sem_unlink("/apetest");
		s = sem_open("/apetest", O_CREAT|O_EXCL, 0600, 1);
		check("sem_open", s != SEM_FAILED, "errno %d", errno);
		if(s != SEM_FAILED){
			x = sem_open("/apetest", O_CREAT|O_EXCL, 0600, 1) == SEM_FAILED ? errno : 0;
			v = -1;
			sem_getvalue(s, &v);
			sem_wait(s);
			fflush(stdout);
			if(fork() == 0){
				s2 = sem_open("/apetest", 0);
				if(s2 == SEM_FAILED)
					_exit(1);
				sem_post(s);	/* the inherited one and the opened one */
				sem_post(s2);
				_exit(0);
			}
			clock_gettime(CLOCK_REALTIME, &ts);
			ts.tv_sec += 10;
			y = sem_timedwait(s, &ts) == 0 && sem_timedwait(s, &ts) == 0;
			wait(&i);
			check("sem_open: a child's posts", v == 1 && x == EEXIST && y && i == 0, "value %d, errno %d, waits %d, child %#x", v, x, y, i);
			i = sem_unlink("/apetest");
			s2 = sem_open("/apetest", O_CREAT, 0600, 7);
			sem_getvalue(s2, &v);
			check("sem_unlink: the name anew", i == 0 && s2 != SEM_FAILED && s2 != s && v == 7, "%d, value %d", i, v);
			sem_unlink("/apetest");
			check("sem_close", sem_close(s) == 0 && sem_close(s2) == 0, "errno %d", errno);
		}
	}
	check("running over a stack is a fault", WIFSIGNALED(st[1]) && (WIFSIGNALED(st[3]) || WEXITSTATUS(st[3]) == 3), "thread %#x, main %#x", st[1], st[3]);
}

ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, select);
	ATF_TP_ADD_TC(tp, buf);
	ATF_TP_ADD_TC(tp, nonblock);
	return atf_no_error();
}
