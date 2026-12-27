#include "apetest.h"

/*
 * 9space: file locks (dup(3), plan9/filelock.c, gnu/flock.c). Another
 * process's view: a child that opens the file anew (or uses fd, if it is
 * not -1) and exits with the operation's errno, 0 if it was granted.
 */
static char *lockname;

static int
setlk(int fd, int cmd, int type, off_t start, off_t len)
{
	struct flock lk;

	memset(&lk, 0, sizeof lk);
	lk.l_type = type;
	lk.l_whence = SEEK_SET;
	lk.l_start = start;
	lk.l_len = len;
	return fcntl(fd, cmd, &lk);
}

static int
childerr(int pid)
{
	int st;

	if(waitpid(pid, &st, 0) != pid || !WIFEXITED(st))
		return -1;
	return WEXITSTATUS(st);
}

static int
otherlk(int type, off_t start, off_t len)
{
	int pid, fd;

	if((pid = fork()) == 0){
		fd = open(lockname, O_RDWR);
		_exit(fd < 0 ? 255 : setlk(fd, F_SETLK, type, start, len) < 0 ? errno : 0);
	}
	return childerr(pid);
}

static int
otherflock(int fd, int op)
{
	int pid;

	if((pid = fork()) == 0){
		if(fd < 0)
			fd = open(lockname, O_RDWR);
		_exit(fd < 0 ? 255 : flock(fd, op) < 0 ? errno : 0);
	}
	return childerr(pid);
}

static void
onalrm(int sig)
{
	(void)sig;
}

/* n processes add to the number in the file, each under the lock; what it is at the end */
static int
lockcount(int bsd, int n, int rounds)
{
	char buf[16];
	int i, r, fd, v;

	fd = open(lockname, O_RDWR|O_TRUNC);
	pwrite(fd, "0", 1, 0);
	close(fd);
	for(i = 0; i < n; i++)
		if(fork() == 0){
			fd = open(lockname, O_RDWR);
			for(r = 0; r < rounds; r++){
				if((bsd ? flock(fd, LOCK_EX) : setlk(fd, F_SETLKW, F_WRLCK, 0, 0)) < 0)
					_exit(1);
				memset(buf, 0, sizeof buf);
				pread(fd, buf, sizeof buf-1, 0);
				v = atoi(buf)+1;
				snprintf(buf, sizeof buf, "%d", v);
				pwrite(fd, buf, strlen(buf), 0);
				if((bsd ? flock(fd, LOCK_UN) : setlk(fd, F_SETLK, F_UNLCK, 0, 0)) < 0)
					_exit(1);
			}
			_exit(0);
		}
	for(i = 0; i < n; i++)
		wait(NULL);
	fd = open(lockname, O_RDONLY);
	memset(buf, 0, sizeof buf);
	pread(fd, buf, sizeof buf-1, 0);
	close(fd);
	return atoi(buf);
}

CASE(filelocks, "fcntl, flock, lockf")
{
	struct flock lk;
	struct timeval t0, t1;
	struct sigaction sa;
	char dir[64], name[96], cmd[512], c;
	int fd, fd2, r, r2, r3, pid, p[2], p2[2];
	long ms;

	snprintf(dir, sizeof dir, "/tmp/apelock.%d", getpid());
	mkdir(dir, 0700);
	snprintf(name, sizeof name, "%s/f", dir);
	lockname = name;
	fd = open(name, O_RDWR|O_CREAT, 0600);
	write(fd, "0123456789", 10);

	r = setlk(fd, F_SETLK, F_WRLCK, 2, 3);
	check("fcntl lock: granted", r == 0, "%s", strerror(errno));
	r = otherlk(F_WRLCK, 4, 1);
	r2 = otherlk(F_RDLCK, 0, 0);
	check("fcntl lock: keeps another process out", r == EAGAIN && r2 == EAGAIN, "%d %d", r, r2);
	r = otherlk(F_WRLCK, 0, 2);
	r2 = otherlk(F_WRLCK, 5, 0);
	check("fcntl lock: other bytes are free", r == 0 && r2 == 0, "%d %d", r, r2);
	if((pid = fork()) == 0){
		memset(&lk, 0, sizeof lk);
		lk.l_type = F_RDLCK;
		r = fcntl(fd, F_GETLK, &lk);
		_exit(r == 0 && lk.l_type == F_WRLCK && lk.l_whence == SEEK_SET && lk.l_start == 2 && lk.l_len == 3 && lk.l_pid == getppid() ? 0 : 1);
	}
	check("fcntl lock: F_GETLK says who", childerr(pid) == 0, "");
	memset(&lk, 0, sizeof lk);
	lk.l_type = F_WRLCK;
	r = fcntl(fd, F_GETLK, &lk);
	check("fcntl lock: F_GETLK, one's own is no conflict", r == 0 && lk.l_type == F_UNLCK, "%d type %d", r, lk.l_type);

	setlk(fd, F_SETLK, F_WRLCK, 0, 0);
	setlk(fd, F_SETLK, F_UNLCK, 4, 2);
	r = otherlk(F_WRLCK, 4, 2);
	r2 = otherlk(F_WRLCK, 3, 1);
	r3 = otherlk(F_WRLCK, 6, 1);
	check("fcntl lock: unlocked in the middle", r == 0 && r2 == EAGAIN && r3 == EAGAIN, "%d %d %d", r, r2, r3);
	setlk(fd, F_SETLK, F_RDLCK, 0, 0);
	r = otherlk(F_RDLCK, 0, 0);
	r2 = otherlk(F_WRLCK, 0, 0);
	check("fcntl lock: read locks share", r == 0 && r2 == EAGAIN, "%d %d", r, r2);
	fd2 = open(name, O_RDONLY);
	errno = 0;
	r = setlk(fd2, F_SETLK, F_WRLCK, 0, 0);
	check("fcntl lock: a write lock needs a file open for writing", r < 0 && errno == EBADF, "%d errno %d", r, errno);
	setlk(fd, F_SETLK, F_WRLCK, 0, 0);
	r = otherlk(F_WRLCK, 0, 0);
	close(fd2);
	r2 = otherlk(F_WRLCK, 0, 0);
	check("fcntl lock: gone with a close of the file", r == EAGAIN && r2 == 0, "%d %d", r, r2);
	memset(&lk, 0, sizeof lk);
	lk.l_type = 99;
	errno = 0;
	check("fcntl: no such lock", fcntl(fd, F_SETLK, &lk) < 0 && errno == EINVAL, "errno %d", errno);

	/* a child holds it, we wait: it unlocks, it is killed, it is another program */
	pipe(p);
	if((pid = fork()) == 0){
		setlk(fd, F_SETLKW, F_WRLCK, 0, 0);
		write(p[1], "x", 1);
		usleep(400*1000);
		setlk(fd, F_SETLK, F_UNLCK, 0, 0);
		sleep(2);
		_exit(0);
	}
	read(p[0], &c, 1);
	gettimeofday(&t0, NULL);
	r = setlk(fd, F_SETLKW, F_WRLCK, 0, 0);
	gettimeofday(&t1, NULL);
	ms = (t1.tv_sec-t0.tv_sec)*1000 + (t1.tv_usec-t0.tv_usec)/1000;
	check("fcntl lock: F_SETLKW waits", r == 0 && ms >= 200 && ms < 1800, "%d %ld ms", r, ms);
	setlk(fd, F_SETLK, F_UNLCK, 0, 0);
	kill(pid, SIGKILL);
	waitpid(pid, NULL, 0);
	if((pid = fork()) == 0){
		setlk(fd, F_SETLKW, F_WRLCK, 0, 0);
		flock(open(name, O_RDWR), LOCK_EX);
		write(p[1], "x", 1);
		sleep(30);
		_exit(0);
	}
	read(p[0], &c, 1);
	r = setlk(fd, F_SETLK, F_WRLCK, 0, 0) < 0 && flock(fd, LOCK_EX|LOCK_NB) < 0;
	kill(pid, SIGKILL);
	waitpid(pid, NULL, 0);
	r2 = setlk(fd, F_SETLKW, F_WRLCK, 0, 0);
	r3 = flock(fd, LOCK_EX);
	check("file locks: gone with a killed process", r && r2 == 0 && r3 == 0, "%d %d %d", r, r2, r3);
	flock(fd, LOCK_UN);
	setlk(fd, F_SETLK, F_UNLCK, 0, 0);
	if((pid = fork()) == 0){
		setlk(fd, F_SETLKW, F_WRLCK, 0, 0);
		write(p[1], "x", 1);
		execl("/bin/sleep", "sleep", "2", NULL);
		_exit(1);
	}
	read(p[0], &c, 1);
	usleep(700*1000);
	r = setlk(fd, F_SETLK, F_WRLCK, 0, 0);
	r2 = errno;
	waitpid(pid, NULL, 0);
	r3 = setlk(fd, F_SETLK, F_WRLCK, 0, 0);
	check("fcntl lock: kept over exec", r < 0 && r2 == EAGAIN && r3 == 0, "%d %d %d", r, r2, r3);
	setlk(fd, F_SETLK, F_UNLCK, 0, 0);

	/* the child waits for ours, then we would wait for it */
	pipe(p2);
	setlk(fd, F_SETLK, F_WRLCK, 0, 1);
	if((pid = fork()) == 0){
		setlk(fd, F_SETLKW, F_WRLCK, 1, 1);
		write(p[1], "x", 1);
		_exit(setlk(fd, F_SETLKW, F_WRLCK, 0, 1) < 0 ? errno : 0);
	}
	read(p[0], &c, 1);
	usleep(300*1000);
	r = setlk(fd, F_SETLKW, F_WRLCK, 1, 1);
	r2 = errno;
	setlk(fd, F_SETLK, F_UNLCK, 0, 0);
	r3 = childerr(pid);
	check("fcntl lock: EDEADLK", r < 0 && r2 == EDEADLK && r3 == 0, "%d %d %d", r, r2, r3);

	if((pid = fork()) == 0){
		setlk(fd, F_SETLKW, F_WRLCK, 0, 0);
		write(p[1], "x", 1);
		sleep(30);
		_exit(0);
	}
	read(p[0], &c, 1);
	memset(&sa, 0, sizeof sa);
	sa.sa_handler = onalrm;
	sigaction(SIGALRM, &sa, NULL);
	alarm(1);
	r = setlk(fd, F_SETLKW, F_WRLCK, 0, 0);
	r2 = errno;
	alarm(0);
	signal(SIGALRM, SIG_DFL);
	check("fcntl lock: a signal ends the wait", r < 0 && r2 == EINTR, "%d %d", r, r2);
	kill(pid, SIGKILL);
	waitpid(pid, NULL, 0);

	lseek(fd, 4, SEEK_SET);
	r = lockf(fd, F_TLOCK, 2);
	r2 = otherlk(F_WRLCK, 0, 4);
	r3 = otherlk(F_WRLCK, 5, 1);
	check("lockf", r == 0 && r2 == 0 && r3 == EAGAIN && lockf(fd, F_TEST, 2) == 0 && lockf(fd, F_ULOCK, 2) == 0 &&
		otherlk(F_WRLCK, 0, 0) == 0, "%d %d %d", r, r2, r3);

	/* flock: the open file holds it */
	fd2 = open(name, O_RDWR);
	r = flock(fd, LOCK_EX);
	r2 = flock(fd2, LOCK_SH|LOCK_NB);
	r3 = errno;
	check("flock: keeps another open out", r == 0 && r2 < 0 && r3 == EWOULDBLOCK, "%d %d %d", r, r2, r3);
	r = otherflock(fd, LOCK_EX|LOCK_NB);
	r2 = otherflock(-1, LOCK_EX|LOCK_NB);
	check("flock: a forked child's descriptor is the same holder", r == 0 && r2 == EWOULDBLOCK, "%d %d", r, r2);
	r = flock(fd, LOCK_SH);
	r2 = flock(fd2, LOCK_SH|LOCK_NB);
	r3 = flock(fd2, LOCK_EX|LOCK_NB);
	check("flock: shared", r == 0 && r2 == 0 && r3 < 0 && otherflock(-1, LOCK_SH|LOCK_NB) == 0 &&
		otherflock(-1, LOCK_EX|LOCK_NB) == EWOULDBLOCK, "%d %d %d", r, r2, r3);
	close(fd2);
	flock(fd, LOCK_EX);
	fd2 = dup(fd);
	close(fd);
	r = otherflock(-1, LOCK_EX|LOCK_NB);
	close(fd2);
	r2 = otherflock(-1, LOCK_EX|LOCK_NB);
	check("flock: free at the last close", r == EWOULDBLOCK && r2 == 0, "%d %d", r, r2);
	errno = 0;
	check("flock: no such lock", flock(p[0], 99) < 0 && errno == EINVAL && flock(4000, LOCK_EX) < 0 && errno == EBADF, "errno %d", errno);

	r = lockcount(0, 4, 100);
	check("fcntl lock: four processes count", r == 400, "%d", r);
	r = lockcount(1, 4, 100);
	check("flock: four processes count", r == 400, "%d", r);

	/* one file, its server mounted twice */
	snprintf(cmd, sizeof cmd, "/bin/rc -c 'mkdir -p %s/a %s/b; ramfs -S apelock.%d; mount -c /srv/apelock.%d %s/a; "
		"mount -c /srv/apelock.%d %s/b; rm -f /srv/apelock.%d; echo x >%s/a/f; echo x >%s/a/g'",
		dir, dir, getpid(), getpid(), dir, getpid(), dir, getpid(), dir, dir);
	system(cmd);
	snprintf(name, sizeof name, "%s/a/f", dir);
	fd = open(name, O_RDWR);
	snprintf(name, sizeof name, "%s/b/f", dir);
	fd2 = open(name, O_RDWR);
	r = flock(fd, LOCK_EX);
	r2 = flock(fd2, LOCK_EX|LOCK_NB);
	r3 = errno;
	check("flock: one file by two mounts", fd >= 0 && fd2 >= 0 && r == 0 && r2 < 0 && r3 == EWOULDBLOCK, "%d %d, %d %d %d", fd, fd2, r, r2, r3);
	close(fd2);
	snprintf(name, sizeof name, "%s/b/g", dir);
	fd2 = open(name, O_RDWR);
	r = flock(fd2, LOCK_EX|LOCK_NB);
	check("flock: another file is free", r == 0, "%s", strerror(errno));
	close(fd2);
	close(fd);
	close(p[0]);
	close(p[1]);
	close(p2[0]);
	close(p2[1]);
	snprintf(cmd, sizeof cmd, "/bin/rc -c 'unmount %s/a; unmount %s/b; rm -rf %s'", dir, dir, dir);
	system(cmd);
}

ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, filelocks);
	return atf_no_error();
}
