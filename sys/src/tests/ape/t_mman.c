#include "apetest.h"

CASE(mmap, "mmap, anonymous and of a file")
{
	char *p;
	int fd;

	p = mmap(NULL, 10000, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
	check("mmap anonymous: zeros", p != MAP_FAILED && p[0] == 0 && p[9999] == 0, NULL);
	if(p != MAP_FAILED){
		p[5] = 'x';
		check("munmap", munmap(p, 10000) == 0, NULL);
	}
	/*
	 * 9space: a new mapping's pages are segfree(2)'s, not written: a
	 * reservation larger than the guest's memory (as OCaml's minor heaps)
	 * costs nothing until touched, and memory malloc used before comes
	 * back zero
	 */
	{
		/* 386: a segment has at most 1984 MB (pc/mem.h, SEGMAPSIZE) */
		size_t big = (size_t)(sizeof(void *) == 8 ? 2048 : 512)*1024*1024, i;
		char *q;
		int zero;

		p = mmap(NULL, big, PROT_NONE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
		check(sizeof(void *) == 8 ? "mmap PROT_NONE of 2 GB (more than the memory)" : "mmap PROT_NONE of 512 MB", p != MAP_FAILED, "%s", strerror(errno));
		if(p != MAP_FAILED){
			check("then a page of it read-write: zeros",
				mprotect(p + big/2, 4096, PROT_READ|PROT_WRITE) == 0 && p[big/2] == 0 && p[big/2 + 4095] == 0, NULL);
			check("munmap of it", munmap(p, big) == 0, NULL);
		}
		q = malloc(1<<20);
		memset(q, 0x5a, 1<<20);
		free(q);
		p = mmap(NULL, (1<<20) + 100, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
		zero = p != MAP_FAILED;
		for(i = 0; zero && i < (1<<20) + 100; i++)
			zero = p[i] == 0;
		check("mmap of memory malloc used before: zeros", zero, NULL);
		if(p != MAP_FAILED)
			munmap(p, (1<<20) + 100);
	}
	fd = open("/tmp/apegnutest", O_RDWR|O_CREAT|O_TRUNC, 0666);
	if(fd < 0){
		check("mmap of a file", 0, "open: %s", strerror(errno));
		return;
	}
	write(fd, "mapped file", 11);
	p = mmap(NULL, 11, PROT_READ, MAP_PRIVATE, fd, 0);
	check("mmap of a file", p != MAP_FAILED && memcmp(p, "mapped file", 11) == 0, NULL);
	if(p != MAP_FAILED)
		munmap(p, 11);
	close(fd);
	remove("/tmp/apegnutest");
}

/*
 * 9space: munmap of a part of a mapping unmaps that part only (before, the whole
 * mapping went, memory still in use: SpiderMonkey's GC trims a mapping to an aligned
 * chunk so). msync tells what is still mapped (ENOMEM where nothing is). A shared,
 * writable file mapping writes back the part unmapped; the rest at its own munmap.
 */
CASE(munmap, "munmap of a part")
{
	enum { P = 4096 };
	char *p, buf[2];
	int fd, i;

	p = mmap(NULL, 4*P, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
	if(p == MAP_FAILED){
		check("munmap of a part", 0, "mmap: %s", strerror(errno));
		return;
	}
	for(i = 0; i < 4; i++)
		p[i*P] = 'a' + i;
	check("munmap of a page in the middle", munmap(p + P, P) == 0, "%s", strerror(errno));
	check("the pages before and after it stay mapped",
		msync(p, P, MS_SYNC) == 0 && msync(p + 2*P, P, MS_SYNC) == 0 && msync(p + 3*P, P, MS_SYNC) == 0, NULL);
	check("the page unmapped is not", msync(p + P, P, MS_SYNC) < 0 && errno == ENOMEM, NULL);
	check("their bytes kept", p[0] == 'a' && p[2*P] == 'c' && p[3*P] == 'd', NULL);
	check("munmap of the head and the tail (an aligned chunk's trim)",
		munmap(p, P) == 0 && munmap(p + 3*P, P) == 0, "%s", strerror(errno));
	check("the page left stays", msync(p + 2*P, P, MS_SYNC) == 0 && p[2*P] == 'c', NULL);
	check("munmap of a range with nothing mapped", munmap(p, 2*P) == 0, "%s", strerror(errno));
	check("munmap not at a page: EINVAL", munmap(p + 2*P + 1, 1) < 0 && errno == EINVAL, NULL);
	check("munmap of the last part", munmap(p + 2*P, P) == 0 && msync(p + 2*P, P, MS_SYNC) < 0, NULL);

	fd = open("/tmp/apegnutest.munmap", O_RDWR|O_CREAT|O_TRUNC, 0666);
	if(fd < 0){
		check("munmap of a part of a shared file mapping", 0, "open: %s", strerror(errno));
		return;
	}
	ftruncate(fd, 2*P);
	p = mmap(NULL, 2*P, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0);
	if(p == MAP_FAILED){
		check("munmap of a part of a shared file mapping", 0, "mmap: %s", strerror(errno));
		close(fd);
		return;
	}
	p[0] = 'y';
	p[P] = 'x';
	check("munmap of its second page", munmap(p + P, P) == 0, "%s", strerror(errno));
	check("that page written back, the first not yet",
		pread(fd, buf, 1, P) == 1 && buf[0] == 'x' && pread(fd, buf, 1, 0) == 1 && buf[0] == 0, NULL);
	check("then the first at its munmap",
		munmap(p, P) == 0 && pread(fd, buf, 1, 0) == 1 && buf[0] == 'y', NULL);
	close(fd);
	remove("/tmp/apegnutest.munmap");
}

/*
 * 9space: mprotect (segprot(2)): PROT_NONE and read only fault (in a child),
 * never write and execute at once (EACCES), code made executable and run,
 * mmap with PROT_NONE and PROT_EXEC, munmap gives malloc its pages back with
 * their rights, a shared memory object's pages get rights too
 */
/* the child's fault: an exit (unhandled, the proc would stay Broken) */
static void
segvexit(int sig)
{
	(void)sig;
	_exit(1);
}

static int
childfaults(volatile char *p, int write)
{
	int pid, st;

	if((pid = fork()) == 0){
		signal(SIGSEGV, segvexit);
		if(write)
			*p = 1;
		else
			st = *p;
		_exit(0);
	}
	if(pid < 0 || waitpid(pid, &st, 0) != pid)
		return 0;
	return !(WIFEXITED(st) && WEXITSTATUS(st) == 0);
}

typedef int Codefn(void);

CASE(mprotect, "mprotect, W^X")
{
	enum { P = 4096 };
	char *p, *q, *b[64];
	int fd, i, n;

	p = mmap(NULL, 3*P, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
	if(p == MAP_FAILED){
		check("mprotect", 0, "mmap: %s", strerror(errno));
		return;
	}
	memset(p, 7, 3*P);
	check("mprotect PROT_NONE", mprotect(p, P, PROT_NONE) == 0, "%s", strerror(errno));
	check("PROT_NONE: read faults", childfaults(p, 0), NULL);
	check("PROT_NONE: the next page writable", !childfaults(p + P, 1), NULL);
	check("mprotect PROT_READ", mprotect(p, P, PROT_READ) == 0 && p[10] == 7, "%s", strerror(errno));
	check("PROT_READ: write faults", childfaults(p, 1), NULL);
	check("PROT_READ|PROT_WRITE|PROT_EXEC: EACCES (W^X)",
		mprotect(p, P, PROT_READ|PROT_WRITE|PROT_EXEC) < 0 && errno == EACCES, NULL);
	check("mprotect not at a page: EINVAL", mprotect(p + 1, P, PROT_READ) < 0 && errno == EINVAL, NULL);
	check("mmap PROT_WRITE|PROT_EXEC: EACCES (W^X)",
		mmap(NULL, P, PROT_READ|PROT_WRITE|PROT_EXEC, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0) == MAP_FAILED && errno == EACCES, NULL);
#if defined(__x86_64__) || defined(__i386__)
	q = p + 2*P;
	memcpy(q, "\xb8\x2a\x00\x00\x00\xc3", 6);	/* movl $42, %eax; ret */
	check("mprotect PROT_READ|PROT_EXEC", mprotect(q, P, PROT_READ|PROT_EXEC) == 0, "%s", strerror(errno));
	n = ((Codefn*)q)();
	check("code run", n == 42, "%d", n);
#else
	(void)q; (void)n;
#endif
	check("munmap after mprotect", munmap(p, 3*P) == 0, "%s", strerror(errno));
	/* malloc's blocks there again are writable */
	for(i = 0; i < 64; i++)
		if((b[i] = malloc(P)) != NULL)
			memset(b[i], 1, P);
	for(i = 0; i < 64; i++)
		free(b[i]);
	check("malloc's memory after munmap writable", 1, NULL);

	p = mmap(NULL, 2*P, PROT_NONE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
	check("mmap PROT_NONE", p != MAP_FAILED, "%s", strerror(errno));
	if(p != MAP_FAILED){
		check("mmap PROT_NONE: read faults", childfaults(p, 0), NULL);
		check("then PROT_READ|PROT_WRITE: zeros, writable",
			mprotect(p, 2*P, PROT_READ|PROT_WRITE) == 0 && p[0] == 0 && p[2*P-1] == 0 && (p[5] = 3) == 3, NULL);
		munmap(p, 2*P);
	}

	fd = memfd_create("mprotect", 0);
	if(fd >= 0 && ftruncate(fd, 2*P) == 0 && (p = mmap(NULL, 2*P, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0)) != MAP_FAILED){
		p[0] = 9;
		check("memfd: mprotect PROT_READ", mprotect(p, P, PROT_READ) == 0 && p[0] == 9, "%s", strerror(errno));
		check("memfd: write faults", childfaults(p, 1), NULL);
		check("memfd: PROT_READ|PROT_WRITE again", mprotect(p, P, PROT_READ|PROT_WRITE) == 0 && (p[0] = 4) == 4, NULL);
		munmap(p, 2*P);
	}else
		check("memfd: mprotect", 0, "memfd: %s", strerror(errno));
	if(fd >= 0)
		close(fd);
}

/*
 * 9front-ng: shared memory objects (memfd_create, shm_open): segments at an
 * address the kernel chooses, the same memory in every process; a child
 * that detaches what fork gave it and maps the descriptor again sees the
 * parent's bytes and writes some back; memfd's segment goes with its last
 * descriptor
 */
/*
 * 9front-ng: a memfd's seals (F_ADD_SEALS, F_GET_SEALS: weston's anonymous
 * files): without MFD_ALLOW_SEALING none can be added; shrink and grow
 * sealed, ftruncate to another size fails; write sealed, a writable shared
 * mapping fails, a readable one not; F_SEAL_SEAL ends adding
 */
CASE(seals, "memfd_create's seals")
{
	char *p;
	int fd, pfd[2];

	fd = memfd_create("seals0", 0);
	if(fd >= 0){
		check("a memfd without MFD_ALLOW_SEALING: F_GET_SEALS is F_SEAL_SEAL", fcntl(fd, F_GET_SEALS) == F_SEAL_SEAL, NULL);
		check("its F_ADD_SEALS: EPERM", fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK) < 0 && errno == EPERM, "%s", strerror(errno));
		close(fd);
	}
	fd = memfd_create("seals", MFD_CLOEXEC|MFD_ALLOW_SEALING);
	check("memfd_create MFD_ALLOW_SEALING", fd >= 0, "%s", strerror(errno));
	if(fd < 0)
		return;
	check("no seals yet", fcntl(fd, F_GET_SEALS) == 0, NULL);
	ftruncate(fd, 8192);
	check("F_ADD_SEALS shrink and grow", fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK|F_SEAL_GROW) == 0, "%s", strerror(errno));
	check("F_GET_SEALS: them", fcntl(fd, F_GET_SEALS) == (F_SEAL_SHRINK|F_SEAL_GROW), NULL);
	check("ftruncate smaller: EPERM", ftruncate(fd, 4096) < 0 && errno == EPERM, "%s", strerror(errno));
	check("ftruncate larger: EPERM", ftruncate(fd, 16384) < 0 && errno == EPERM, "%s", strerror(errno));
	check("ftruncate to its size", ftruncate(fd, 8192) == 0, "%s", strerror(errno));
	check("F_ADD_SEALS write", fcntl(fd, F_ADD_SEALS, F_SEAL_WRITE) == 0, NULL);
	check("a writable shared mapping: EPERM", mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0) == MAP_FAILED && errno == EPERM, NULL);
	p = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, 0);
	check("a readable one", p != MAP_FAILED, "%s", strerror(errno));
	if(p != MAP_FAILED)
		munmap(p, 4096);
	check("F_ADD_SEALS F_SEAL_SEAL", fcntl(fd, F_ADD_SEALS, F_SEAL_SEAL) == 0, NULL);
	check("then no more: EPERM", fcntl(fd, F_ADD_SEALS, F_SEAL_GROW) < 0 && errno == EPERM, NULL);
	close(fd);
	if(pipe(pfd) == 0){
		check("F_GET_SEALS of a pipe: EINVAL", fcntl(pfd[0], F_GET_SEALS) < 0 && errno == EINVAL, NULL);
		close(pfd[0]);
		close(pfd[1]);
	}
}

ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, mmap);
	ATF_TP_ADD_TC(tp, munmap);
	ATF_TP_ADD_TC(tp, mprotect);
	ATF_TP_ADD_TC(tp, seals);
	return atf_no_error();
}
