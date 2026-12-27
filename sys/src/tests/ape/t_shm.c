#include "apetest.h"

/* the mode of segment dir (its ctl's, as devsegment shows it), -1 without */
static int
segmode(const char *dir)
{
	char ctl[96];
	struct stat st;

	snprintf(ctl, sizeof ctl, "%s/ctl", dir);
	return stat(ctl, &st) < 0 ? -1 : (int)(st.st_mode & 0777);
}

CASE(shm, "shm_open, memfd_create")
{
	char seg[64];
	char *p, *q, path[64];
	int fd, fd2, st;
	size_t len;	/* the object's at last: only on 64 bits it reserves addresses to grow (ap/gnu/mman.c) */
	pid_t pid;

	len = sizeof(void *) == 8 ? 2<<20 : 1<<20;
	snprintf(seg, sizeof seg, "#g/apegnutest.%d", getpid());
	if(mkdir(seg, 0700) == 0){
		check("a new segment is 0660, as front's (create's 0700 not taken)", segmode(seg) == 0660, "%#o", segmode(seg));
		rmdir(seg);
	} else
		check("a segment by mkdir", 0, "%s", strerror(errno));
	fd = memfd_create("apegnutest", MFD_CLOEXEC);
	check("memfd_create", fd >= 0, "%s", strerror(errno));
	if(fd < 0)
		return;
	check("mmap of a memfd before ftruncate fails", mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0) == MAP_FAILED, NULL);
	check("ftruncate a memfd", ftruncate(fd, 1<<20) == 0, "%s", strerror(errno));
	p = mmap(NULL, 1<<20, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0);
	check("mmap MAP_SHARED of a memfd", p != MAP_FAILED, "%s", strerror(errno));
	if(p == MAP_FAILED){
		close(fd);
		return;
	}
	q = mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 8192);
	check("a second mmap: the same memory at an offset", q == p + 8192, "%p %p", p, q);
	strcpy(p + 8192, "parent");
	if(len > 1<<20)
		check("ftruncate larger, within what it reserved", ftruncate(fd, len) == 0, "%s", strerror(errno));
	else
		check("ftruncate larger fails: nothing reserved", ftruncate(fd, 2<<20) < 0 && errno == EFBIG, "%s", strerror(errno));
	switch(pid = fork()){
	case -1:
		check("fork", 0, "%s", strerror(errno));
		break;
	case 0:
		munmap(q, 4096);
		munmap(p, 1<<20);
		p = mmap(NULL, len, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0);
		if(p == MAP_FAILED || strcmp(p + 8192, "parent") != 0)
			_exit(1);
		strcpy(p + len - 4096 + 5, "child");
		_exit(0);
	default:
		waitpid(pid, &st, 0);
		check("another mapping in the child sees the parent's bytes", WIFEXITED(st) && WEXITSTATUS(st) == 0, "%#x", st);
		check("the child's write seen here", strcmp(p + len - 4096 + 5, "child") == 0, NULL);
	}
	fd2 = dup(fd);
	if(fd2 >= 0){
		q = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd2, 0);
		check("mmap of a dup: the same segment", q == p, "%p %p", p, q);
		if(q != MAP_FAILED)
			munmap(q, 4096);
		close(fd2);
	}
	/* 9front-ng: a private mapping is a copy (xkbcommon maps Wayland's keymap so) */
	q = mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_PRIVATE, fd, 8192);
	check("mmap MAP_PRIVATE of a memfd: a copy of its bytes", q != MAP_FAILED && q != p + 8192 && strcmp(q, "parent") == 0, "%p", q);
	if(q != MAP_FAILED){
		strcpy(q, "copy");
		check("written, the memfd's bytes stay", strcmp(p + 8192, "parent") == 0, NULL);
		munmap(q, 4096);
	}
	munmap(p + 8192, 4096);
	check("munmap of the last mapping", munmap(p, 1<<20) == 0, NULL);
	snprintf(path, sizeof path, "#g/ape.memfd.%d.0", getpid());
	check("the memfd's segment in #g while open", access(path, 0) == 0, "%s", path);
	check("its mode 0600 (devsegment gives 0660, as front; a wstat of ctl after the create)", segmode(path) == 0600, "%#o", segmode(path));
	close(fd);
	check("gone with the last descriptor", access(path, 0) < 0, "%s", path);

	fd = shm_open("/apegnutest", O_RDWR|O_CREAT|O_EXCL, 0600);
	check("shm_open O_CREAT", fd >= 0, "%s", strerror(errno));
	if(fd >= 0){
		check("shm_open O_EXCL of an existing one: EEXIST", shm_open("/apegnutest", O_RDWR|O_CREAT|O_EXCL, 0600) < 0 && errno == EEXIST, NULL);
		check("shm_open's segment has its mode, 0600", segmode("#g/ape.shm.apegnutest") == 0600, "%#o", segmode("#g/ape.shm.apegnutest"));
		ftruncate(fd, 4096);
		p = mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0);
		if(p != MAP_FAILED)
			strcpy(p, "named");
		fd2 = shm_open("/apegnutest", O_RDWR, 0);
		q = fd2 >= 0 ? mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd2, 0) : MAP_FAILED;
		check("shm_open by name: the same memory", p != MAP_FAILED && q == p && strcmp(q, "named") == 0, NULL);
		if(q != MAP_FAILED)
			munmap(q, 4096);
		if(p != MAP_FAILED)
			munmap(p, 4096);
		close(fd2);
		close(fd);
		check("shm_unlink", shm_unlink("/apegnutest") == 0 && shm_open("/apegnutest", O_RDWR, 0) < 0, NULL);
	}
}

/*
 * 9space: a shared memory object mapped by a program that inherited its
 * segment (attached by the parent, kept over fork and exec): its own
 * segattach fails ("segments overlap") and APE takes the attached one.
 * Before, the mmap failed: on the X1 every program wsys started could not
 * map Mesa's shader cache index, so the cache stayed off.
 */
CASE(shminherit, "a shared object after exec")
{
	char *argv0 = helper(tc);
	char *p;
	int fd, pid, st;

	fd = shm_open("/apegnutest.inherit", O_RDWR|O_CREAT|O_EXCL, 0600);
	if(fd < 0){
		check("shm_open for the inherit test", 0, "%s", strerror(errno));
		return;
	}
	ftruncate(fd, 4096);
	p = mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0);
	if(p == MAP_FAILED){
		check("mmap for the inherit test", 0, "%s", strerror(errno));
		close(fd);
		shm_unlink("/apegnutest.inherit");
		return;
	}
	strcpy(p, "inherited");
	st = -1;
	switch(pid = fork()){
	case -1:
		break;
	case 0:
		execl(argv0, argv0, "-shm", NULL);
		_exit(2);
	default:
		waitpid(pid, &st, 0);
	}
	check("a shm object whose segment the program inherited maps (after exec)",
		pid > 0 && WIFEXITED(st) && WEXITSTATUS(st) == 0, "status %#x", st);
	check("and the child's write is the parent's memory", strcmp(p, "child") == 0, "%s", p);
	munmap(p, 4096);
	close(fd);
	shm_unlink("/apegnutest.inherit");
}

/* a shared object's size is the one ftruncate gave, for another process too */
CASE(shmsize, "the size of a shared object")
{
	struct stat st;
	int fd, n;

	shm_unlink("/apegnutest.size");
	fd = shm_open("/apegnutest.size", O_CREAT|O_RDWR, 0600);
	ftruncate(fd, 4097);
	if((n = fork()) == 0){
		fd = shm_open("/apegnutest.size", O_RDWR, 0);
		_exit(fd >= 0 && fstat(fd, &st) == 0 && st.st_size == 4097 && S_ISREG(st.st_mode) ? 7 : 1);
	}
	waitpid(n, &n, 0);
	check("a shared object's size in another process", WIFEXITED(n) && WEXITSTATUS(n) == 7, "%#x", n);
	ftruncate(fd, 5);
	check("and after ftruncate", fstat(fd, &st) == 0 && st.st_size == 5, "%d", (int)st.st_size);
	close(fd);
	shm_unlink("/apegnutest.size");
}

ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, shm);
	ATF_TP_ADD_TC(tp, shminherit);
	ATF_TP_ADD_TC(tp, shmsize);
	return atf_no_error();
}
