/*
 * ext4srv(4): a directory that changes while it is read, run inside 9front
 * (sys/src/build/host/tests/guest/run.sh) on a file system made in a file of ramfs(4).
 * The files that are there all the time must be read, each once, while others
 * before them are removed, renamed or created between two reads.  And a
 * directory's mtime and version change with its entries, a file's with its length.
 *
 * Output: "ok name" or "FAIL name: detail" per check, then
 * "ext4test: N ok, M failed".
 */
#include <u.h>
#include <libc.h>
#include <fcall.h>

enum {
	Nkeep = 300,
	Nold = 100,
	Nnew = 600,
	Count = 8192,	/* bytes a read asks for */
};

enum { Remove, Rename, Create };

static int nok, nfail;

static void
touch(char *dir, char *pfx, int i)
{
	char name[128];
	int fd;

	snprint(name, sizeof name, "%s/%s%d", dir, pfx, i);
	if((fd = create(name, OWRITE, 0666)) < 0)
		sysfatal("create %s: %r", name);
	close(fd);
}

static void
change(char *dir, int how, int i)
{
	char name[128];
	Dir d;

	snprint(name, sizeof name, "%s/old%d", dir, i);
	switch(how){
	case Remove:
		if(remove(name) < 0)
			sysfatal("remove %s: %r", name);
		break;
	case Rename:
		nulldir(&d);
		d.name = smprint("renamed%d", i);
		if(dirwstat(name, &d) < 0)
			sysfatal("rename %s: %r", name);
		free(d.name);
		break;
	case Create:
		for(i *= Nnew/Nold; i % (Nnew/Nold) != Nnew/Nold-1; i++)
			touch(dir, "new-with-a-longer-name-", i);
		break;
	}
}

static void
test(char *name, char *dir, int how)
{
	int fd, i, n, m, next, seen[Nkeep], missed, twice;
	uchar buf[Count], *p;
	char strs[1024];
	Dir d;

	if((fd = create(dir, OREAD, DMDIR|0777)) < 0)
		sysfatal("create %s: %r", dir);
	close(fd);
	for(i = 0; i < Nold; i++)
		touch(dir, "old", i);
	for(i = 0; i < Nkeep; i++)
		touch(dir, "keep", i);

	memset(seen, 0, sizeof seen);
	if((fd = open(dir, OREAD)) < 0)
		sysfatal("open %s: %r", dir);
	next = 0;
	while((n = read(fd, buf, sizeof buf)) > 0){
		for(p = buf; p < buf+n; p += m){
			m = convM2D(p, buf+n-p, &d, strs);
			if(m <= BIT16SZ)
				sysfatal("bad directory entry");
			if(strncmp(d.name, "keep", 4) == 0)
				seen[atoi(d.name+4)]++;
		}
		for(i = 0; i < Nold/2 && next < Nold; i++)
			change(dir, how, next++);
	}
	if(n < 0)
		sysfatal("read %s: %r", dir);
	close(fd);

	missed = twice = 0;
	for(i = 0; i < Nkeep; i++){
		missed += seen[i] == 0;
		twice += seen[i] > 1;
	}
	if(missed == 0 && twice == 0 && next == Nold){
		nok++;
		print("ok ext4: directory read while entries are %s\n", name);
	}else{
		nfail++;
		print("FAIL ext4: directory read while entries are %s: %d of %d missed, %d twice, %d changes\n",
			name, missed, Nkeep, twice, next);
	}
}

/* set name's mtime to long ago; its version then */
static ulong
old(char *name)
{
	Dir d, *p;
	ulong v;

	nulldir(&d);
	d.mtime = 1000;
	if(dirwstat(name, &d) < 0 || (p = dirstat(name)) == nil)
		sysfatal("wstat %s: %r", name);
	if(p->mtime != 1000)
		sysfatal("mtime of %s: %lud", name, p->mtime);
	v = p->qid.vers;
	free(p);
	return v;
}

static void
changed(char *what, char *name, ulong vers)
{
	Dir *p;

	if((p = dirstat(name)) == nil)
		sysfatal("stat %s: %r", name);
	if(p->mtime != 1000 && p->qid.vers != vers){
		nok++;
		print("ok ext4: mtime after %s\n", what);
	}else{
		nfail++;
		print("FAIL ext4: mtime after %s: mtime %lud, version %s\n", what, p->mtime,
			p->qid.vers != vers ? "changed" : "the same");
	}
	free(p);
}

static void
mtimes(char *dir)
{
	char file[128], sub[128];
	ulong v;
	int fd;
	Dir d;

	snprint(file, sizeof file, "%s/f0", dir);
	snprint(sub, sizeof sub, "%s/sub", dir);
	if((fd = create(dir, OREAD, DMDIR|0777)) < 0)
		sysfatal("create %s: %r", dir);
	close(fd);

	v = old(dir);
	touch(dir, "f", 0);
	changed("create", dir, v);
	v = old(dir);
	if((fd = create(sub, OREAD, DMDIR|0777)) < 0)
		sysfatal("create %s: %r", sub);
	close(fd);
	changed("mkdir", dir, v);
	v = old(dir);
	nulldir(&d);
	d.name = "g0";
	if(dirwstat(file, &d) < 0)
		sysfatal("rename %s: %r", file);
	changed("rename", dir, v);
	v = old(dir);
	if(remove(sub) < 0)
		sysfatal("remove %s: %r", sub);
	changed("remove", dir, v);
	if((fd = create(file, OWRITE|ORCLOSE, 0666)) < 0)
		sysfatal("create %s: %r", file);
	v = old(dir);
	close(fd);
	changed("remove on close", dir, v);
	if(access(file, AEXIST) < 0){
		nok++;
		print("ok ext4: a file created with ORCLOSE is gone\n");
	}else{
		nfail++;
		print("FAIL ext4: a file created with ORCLOSE is still there\n");
	}

	snprint(file, sizeof file, "%s/g0", dir);
	if((fd = open(file, OWRITE)) < 0 || write(fd, "text", 4) != 4)
		sysfatal("write %s: %r", file);
	close(fd);
	v = old(file);
	nulldir(&d);
	d.length = 2;
	if(dirwstat(file, &d) < 0)
		sysfatal("wstat %s: %r", file);
	changed("a shorter length", file, v);
	v = old(file);
	if((fd = open(file, OWRITE|OTRUNC)) < 0)
		sysfatal("open %s: %r", file);
	close(fd);
	changed("truncation", file, v);
}

void
main(void)
{
	int fd, pid;
	Waitmsg *w;

	rfork(RFNAMEG|RFENVG);
	if((pid = fork()) == 0){
		execl("/bin/ramfs", "ramfs", "-m", "/tmp", nil);
		sysfatal("ramfs: %r");
	}
	while((w = wait()) != nil && w->pid != pid)
		free(w);
	if((fd = create("/tmp/disk", ORDWR, 0666)) < 0 ||
	    pwrite(fd, "", 1, 64*1024*1024-1) != 1)
		sysfatal("/tmp/disk: %r");
	close(fd);
	if((pid = fork()) == 0){
		execl("/bin/ext4srv", "ext4srv", "-r", "4", "-S", "-f", "/tmp/disk", "-n", "ext4test", nil);
		sysfatal("ext4srv: %r");
	}
	while((w = wait()) != nil && w->pid != pid)
		free(w);
	if((fd = open("/srv/ext4test", ORDWR)) < 0 ||
	    mount(fd, -1, "/n/ext4", MREPL|MCREATE, "") < 0)
		sysfatal("mount: %r");

	test("removed", "/n/ext4/removed", Remove);
	test("renamed", "/n/ext4/renamed", Rename);
	test("created", "/n/ext4/created", Create);
	mtimes("/n/ext4/times");

	unmount(nil, "/n/ext4");
	remove("/srv/ext4test");
	print("ext4test: %d ok, %d failed\n", nok, nfail);
	exits(nfail ? "failed" : nil);
}
