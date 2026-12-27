/*
 * segtest: a process's table of segments grows (9front-ng, port/segment.c):
 * far more segments than the table it starts with (a GPU client maps each
 * buffer object as one), each found by its address (seg's binary search:
 * write and read every one), /proc/n/segment lists them, a fork's child
 * has them all, detaching every other one and attaching again reuses the
 * free slots, an exec keeps them (segattach(2)).  9space: a sticky
 * segment with dma32 (segment(3)) has its pages below 4 GB, contiguous.
 */
#include <u.h>
#include <libc.h>
#include <atf.h>

enum { Len = 4096 };

/* what holds; what does not */
#define	ok(...)		atfcheck(nil, 1, __VA_ARGS__)
#define	fail(...)	atfcheck(nil, 0, __VA_ARGS__)

/* the lines of /proc/pid/segment */
static int
nsegs(int pid)
{
	char path[64], buf[8192];
	int fd, n, lines, i;

	snprint(path, sizeof path, "/proc/%d/segment", pid);
	if((fd = open(path, OREAD)) < 0)
		return -1;
	lines = 0;
	while((n = read(fd, buf, sizeof buf)) > 0)
		for(i = 0; i < n; i++)
			lines += buf[i] == '\n';
	close(fd);
	return lines;
}

/*
 * 9space: "va VA LEN sticky [contig] dma32": its pages (#g/name/pa)
 * below 4 GB and contiguous; aligned to the size with contig
 */
static void
dma32(char *name, uintptr va, ulong len, int contig)
{
	char path[64];
	uchar b[8];
	uvlong pa, first, align;
	ulong i;
	int fd;

	snprint(path, sizeof path, "#g/%s", name);
	if((fd = create(path, OREAD, DMDIR|0700)) < 0){
		fail("%s: create: %r", name);
		return;
	}
	close(fd);
	snprint(path, sizeof path, "#g/%s/ctl", name);
	if((fd = open(path, OWRITE)) < 0 || fprint(fd, "va %#p %#lux sticky%s dma32", va, len, contig ? " contig" : "") < 0){
		fail("%s: ctl: %r", name);
		goto out;
	}
	close(fd);
	snprint(path, sizeof path, "#g/%s/pa", name);
	if((fd = open(path, OREAD)) < 0){
		fail("%s: pa: %r", name);
		goto out;
	}
	first = 0;
	for(i = 0; i < len/4096; i++){
		if(readn(fd, b, 8) != 8){
			fail("%s: pa: short", name);
			break;
		}
		pa = (uvlong)b[0] | (uvlong)b[1]<<8 | (uvlong)b[2]<<16 | (uvlong)b[3]<<24
			| (uvlong)b[4]<<32 | (uvlong)b[5]<<40 | (uvlong)b[6]<<48 | (uvlong)b[7]<<56;
		if(i == 0)
			first = pa;
		if(pa + 4096 > 1ULL<<32 || pa != first + i*4096){
			fail("%s: page %lud at %#llux (first %#llux)", name, i, pa, first);
			break;
		}
	}
	close(fd);
	for(align = 4096; align < len && align < 2*1024*1024; align <<= 1)
		;
	if(i == len/4096){
		if(contig && (first & (align-1)) != 0)
			fail("%s: at %#llux, not aligned to %#llux", name, first, align);
		else
			ok("%s: %lud pages below 4 GB from %#llux", name, i, first);
	}
out:
	snprint(path, sizeof path, "#g/%s", name);
	remove(path);
}

/*
 * 9space: a driver's pool of pages: "sticky contig" segments of 8 MB made and
 * removed while other processes take and free pages (the kernel takes such a
 * run out of the middle of its free list, devsegment.c's fixedseg): each
 * contiguous, aligned to 2 MB, zeroed, and nobody else's: what is written
 * into each page is still there with all of them made
 */
enum { Runlen = 8*1024*1024, Nrun = 6, Nround = 8, Nchurn = 3, Runva = 0x110000000ULL };

static void
churn(void)
{
	ulong i, n;
	uchar *p;

	for(;;)
		switch(fork()){
		case -1:
			exits("fork");
		case 0:
			n = (1 + nrand(8))*1024*1024;
			if((p = sbrk(n)) == (void*)-1)
				exits("sbrk");
			for(i = 0; i < n; i += 4096){
				if(*(uvlong*)(p+i) != 0)
					exits("dirty");
				*(uvlong*)(p+i) = ~0ULL;
			}
			for(i = 0; i < n; i += 4096)
				if(*(uvlong*)(p+i) != ~0ULL)
					exits("lost");
			exits(nil);
		default:
			{
				Waitmsg *w;

				if((w = wait()) != nil && w->msg[0] != 0 && strstr(w->msg, "killed") == nil){
					fail("runs: another's memory: %s", w->msg);
					exits(w->msg);
				}
				free(w);
			}
		}
}

static char*
mkrun(int k, uvlong *t)
{
	static uchar b[Runlen/4096*8];
	char path[64];
	uvlong pa, first;
	uchar *va, *p;
	ulong i, j;
	vlong t0;
	int fd;

	va = (uchar*)(uintptr)(Runva + (uvlong)k*Runlen);
	snprint(path, sizeof path, "#g/segtest.run%d", k);
	if((fd = create(path, OREAD, DMDIR|0700)) < 0)
		return "create";
	close(fd);
	snprint(path, sizeof path, "#g/segtest.run%d/ctl", k);
	if((fd = open(path, OWRITE)) < 0)
		return "open ctl";
	t0 = nsec();
	if(fprint(fd, "va %#p %#lux sticky contig", va, (ulong)Runlen) < 0){
		close(fd);
		return "no run of pages";
	}
	*t += nsec() - t0;
	close(fd);
	snprint(path, sizeof path, "#g/segtest.run%d/pa", k);
	if((fd = open(path, OREAD)) < 0 || readn(fd, b, sizeof b) != sizeof b)
		return "pa";
	close(fd);
	first = 0;
	for(i = 0; i < Runlen/4096; i++){
		for(pa = 0, j = 8; j-- > 0;)
			pa = pa<<8 | b[i*8+j];
		if(i == 0 && ((first = pa) & (2*1024*1024-1)) != 0)
			return "not aligned";
		if(pa != first + i*4096)
			return "not contiguous";
	}
	snprint(path, sizeof path, "segtest.run%d", k);
	if(segattach(0, path, nil, 0) != va)
		return "segattach";
	for(i = 0; i < Runlen; i += 4096){
		p = va+i;
		if(*(uvlong*)p != 0 || *(uvlong*)(p+4088) != 0)
			return "not zeroed";
		*(uvlong*)p = *(uvlong*)(p+4088) = first + i + 1;
	}
	return nil;
}

/* how many runs at once: an eighth of the machine's user memory at most */
static int
nruns(void)
{
	char buf[1024], *p;
	int fd, n;

	if((fd = open("/dev/swap", OREAD)) < 0)
		return 1;
	n = readn(fd, buf, sizeof buf - 1);
	close(fd);
	if(n <= 0)
		return 1;
	buf[n] = 0;
	/* "used/all user" in pages */
	if((p = strstr(buf, " user\n")) == nil)
		return 1;
	while(p > buf && p[-1] != '/')
		p--;
	n = strtoull(p, nil, 10) / 8 / (Runlen/4096);
	return n < 1 ? 1 : n > Nrun ? Nrun : n;
}

static void
runs(void)
{
	int i, k, n, nr, m, bad, full, pid[Nchurn];
	uvlong t, tag;
	char path[64], *e;
	uchar *va;
	ulong j;

	for(i = 0; i < Nchurn; i++)
		if((pid[i] = fork()) == 0){
			srand(getpid());
			churn();
		}
	t = 0;
	n = bad = full = 0;
	nr = nruns();
	for(i = 0; i < Nround && !bad && !full; i++){
		for(k = 0; k < nr; k++){
			if((e = mkrun(k, &t)) != nil){
				/*
				 * the pages of processes do not move: after a long
				 * run no 8 MB may be free in one piece
				 */
				if(n > 0 && strcmp(e, "no run of pages") == 0){
					full = 1;
					break;
				}
				fail("runs: round %d, segment %d: %s: %r", i, k, e);
				bad = 1;
				break;
			}
			n++;
		}
		m = k;
		for(k = 0; k < nr; k++){
			va = (uchar*)(uintptr)(Runva + (uvlong)k*Runlen);
			if(!bad && k < m){
				tag = *(uvlong*)va;
				for(j = 0; j < Runlen; j += 4096)
					if(*(uvlong*)(va+j) != tag+j || *(uvlong*)(va+j+4088) != tag+j){
						fail("runs: round %d, segment %d: page %lud is not its own", i, k, j/4096);
						bad = 1;
						break;
					}
			}
			segdetach(va);
			snprint(path, sizeof path, "#g/segtest.run%d", k);
			remove(path);
		}
	}
	/* the churners still run: none found its memory wrong */
	for(i = 0; i < Nchurn; i++){
		if(postnote(PNPROC, pid[i], "kill") < 0){
			fail("runs: a process beside them ended: %r");
			bad = 1;
		}
		waitpid();
	}
	if(!bad)
		ok("%d contiguous segments of 8 MB beside %d processes' pages, %.2f ms each", n, Nchurn, t/1e6/n);
}

/* each segment holds its number: are they all where they were */
static int
misplaced(uchar **seg, int n, int step)
{
	int i;

	for(i = 0; i < n; i += step)
		if(*(int*)seg[i] != i || *(int*)(seg[i]+Len-sizeof(int)) != ~i)
			return i;
	return -1;
}

static void
many(void)
{
	uchar **seg;
	int i, n, base, bad, pid;
	Waitmsg *w;

	n = atoi(atfvar("n", "1000"));
	seg = malloc(n*sizeof seg[0]);
	if(seg == nil)
		sysfatal("malloc: %r");
	base = nsegs(getpid());

	for(i = 0; i < n; i++){
		seg[i] = segattach(0, "shared", nil, Len);
		if(seg[i] == (void*)-1){
			fail("segattach %d of %d: %r", i, n);
			break;
		}
		*(int*)seg[i] = i;
		*(int*)(seg[i]+Len-sizeof(int)) = ~i;
	}
	if(i < n)
		return;
	ok("%d segments attached", n);
	if((bad = misplaced(seg, n, 1)) >= 0)
		fail("segment %d at %#p does not hold %d", bad, seg[bad], bad);
	else
		ok("each found by its address");
	if(nsegs(getpid()) != base+n)
		fail("/proc/n/segment: %d lines, want %d", nsegs(getpid()), base+n);
	else
		ok("/proc/n/segment lists %d", base+n);

	/* a child has them all (fork copies the table, shared segments shared) */
	switch(pid = fork()){
	case -1:
		fail("fork: %r");
		break;
	case 0:
		if(misplaced(seg, n, 1) >= 0 || nsegs(getpid()) != base+n)
			exits("child");
		*(int*)(seg[n-1]+Len/2) = 0x5e9;
		exits(nil);
	default:
		w = wait();
		if(w == nil || w->pid != pid || w->msg[0] != 0)
			fail("child: %s", w ? w->msg : "no wait");
		else if(*(int*)(seg[n-1]+Len/2) != 0x5e9)
			fail("child's write to the last segment not seen");
		else
			ok("a fork's child has all %d", n);
		free(w);
	}

	/* every other one detached, then attached again in the free slots */
	for(i = 0; i < n; i += 2)
		if(segdetach(seg[i]) < 0)
			fail("segdetach %d: %r", i);
	if(nsegs(getpid()) != base+n-(n+1)/2)
		fail("after detaching half: %d lines, want %d", nsegs(getpid()), base+n-(n+1)/2);
	for(i = 1; i < n; i += 2)
		if(*(int*)seg[i] != i){
			fail("segment %d lost after detaching the even ones", i);
			break;
		}
	for(i = 0; i < n; i += 2){
		seg[i] = segattach(0, "shared", nil, Len);
		if(seg[i] == (void*)-1){
			fail("segattach again %d: %r", i);
			break;
		}
		*(int*)seg[i] = i;
		*(int*)(seg[i]+Len-sizeof(int)) = ~i;
	}
	if((bad = misplaced(seg, n, 1)) >= 0)
		fail("after attaching again: segment %d does not hold %d", bad, bad);
	else if(nsegs(getpid()) != base+n)
		fail("after attaching again: %d lines, want %d", nsegs(getpid()), base+n);
	else
		ok("half detached and attached again: %d", n);

	/* an exec keeps them (segattach(2): without SG_CEXEC), besides the new image's own */
	switch(pid = fork()){
	case -1:
		fail("fork: %r");
		break;
	case 0:
		execl("/bin/rc", "rc", "-c",
			smprint("n=`{wc -l </proc/$pid/segment}; if(test $n -ge %d) exit ''; exit $n", n), nil);
		exits("exec");
	default:
		w = wait();
		if(w == nil || w->msg[0] != 0)
			fail("after exec: %s", w ? w->msg : "no wait");
		else
			ok("exec keeps them");
		free(w);
	}
}

static void
below4g(void)
{
	/*
	 * at 4 GB: below USTKTOP's half (the shared region) on amd64 and on
	 * arm64 too (36-bit addresses: USTKTOP is 32 GB, 0x5000000000 was
	 * out of it: "bad arg")
	 */
	dma32("segtest.dma32", 0x100000000ULL, 8*1024*1024, 0);
	dma32("segtest.dma32c", 0x101000000ULL, 8*1024*1024, 1);
}

static Atfcase cases[] = {
	{"many", "a table of 1000 segments, over fork and exec", many},
	{"dma32", "sticky segments below 4 GB", below4g},
	{"runs", "contiguous segments beside other processes", runs, 180},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
