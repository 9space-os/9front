/*
 * renametest addr: a file server's answer to a stat of a file that was
 * renamed while it is open, asked over 9P itself: the kernel puts the name
 * of the path it knows into what stat(2) and fstat(2) return (gefs left the
 * new name on a stack, where the next rename's name overwrote it).
 * The server must take an attach without authentication (gefs -A).
 */
#include <u.h>
#include <libc.h>
#include <fcall.h>

enum { Msize = 8192+IOHDRSZ };

static int srv;
static uchar buf[Msize];

static void
rpc(Fcall *t, Fcall *r)
{
	int n, type;

	type = t->type;
	t->tag = type == Tversion ? NOTAG : 1;
	n = convS2M(t, buf, sizeof buf);
	if(n <= 0 || write(srv, buf, n) != n)
		sysfatal("write %F: %r", t);
	n = read9pmsg(srv, buf, sizeof buf);
	if(n <= 0 || convM2S(buf, n, r) != n)
		sysfatal("read: %r");
	if(r->type == Rerror)
		sysfatal("%F: %s", t, r->ename);
	if(r->type != type+1)
		sysfatal("%F: answer %F", t, r);
}

/* fid: a new file name in the root (fid 0), open */
static void
mk(int fid, char *name)
{
	Fcall t, r;

	memset(&t, 0, sizeof t);
	t.type = Twalk;
	t.fid = 0;
	t.newfid = fid;
	rpc(&t, &r);
	memset(&t, 0, sizeof t);
	t.type = Tcreate;
	t.fid = fid;
	t.name = name;
	t.perm = 0666;
	t.mode = ORDWR;
	rpc(&t, &r);
}

static void
mv(int fid, char *name)
{
	uchar st[512];
	Fcall t, r;
	Dir d;

	nulldir(&d);
	d.name = name;
	memset(&t, 0, sizeof t);
	t.type = Twstat;
	t.fid = fid;
	t.nstat = convD2M(&d, st, sizeof st);
	t.stat = st;
	rpc(&t, &r);
}

static int
isname(int fid, char *name)
{
	char strs[1024];
	Fcall t, r;
	Dir d;

	memset(&t, 0, sizeof t);
	t.type = Tstat;
	t.fid = fid;
	rpc(&t, &r);
	if(r.nstat > sizeof strs || convM2D(r.stat, r.nstat, &d, strs) == 0){
		print("FAIL renametest: no stat for %s\n", name);
		return 0;
	}
	if(strcmp(d.name, name) != 0){
		print("FAIL renametest: %s is called %q\n", name, d.name);
		return 0;
	}
	return 1;
}

void
main(int argc, char **argv)
{
	Fcall t, r;
	int ok, i;

	fmtinstall('F', fcallfmt);
	quotefmtinstall();
	if(argc != 2)
		sysfatal("usage: renametest addr");
	if((srv = dial(argv[1], nil, nil, nil)) < 0)
		sysfatal("dial %s: %r", argv[1]);
	memset(&t, 0, sizeof t);
	t.type = Tversion;
	t.msize = Msize;
	t.version = VERSION9P;
	rpc(&t, &r);
	memset(&t, 0, sizeof t);
	t.type = Tattach;
	t.fid = 0;
	t.afid = NOFID;
	t.uname = getuser();
	t.aname = "%main";
	rpc(&t, &r);
	mk(1, "rename.a");
	mk(2, "rename.b");
	mv(1, "rename.first");
	ok = isname(1, "rename.first");
	mv(2, "rename.theother");
	ok &= isname(1, "rename.first");
	ok &= isname(2, "rename.theother");
	for(i = 1; i <= 2; i++){
		memset(&t, 0, sizeof t);
		t.type = Tremove;
		t.fid = i;
		rpc(&t, &r);
	}
	if(!ok)
		exits("fail");
	print("ok renametest: names of files renamed while open\n");
	exits(nil);
}
