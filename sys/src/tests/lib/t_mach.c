/* libmach (mach(2)): the program's own file and memory */
#include <u.h>
#include <libc.h>
#include <bio.h>
#include <mach.h>
#include <atf.h>

int machvar = 0x12345678;

int
machfn(int a)
{
	return a*3+machvar;
}

static Fhdr fh;

static int
openself(char *file)
{
	int fd;

	fd = open(file, OREAD);
	REQUIRE(fd >= 0, "%s: %r", file);
	REQUIRE(crackhdr(fd, &fh) == 1, "crackhdr: %r");
	if(fh.symsz == 0)
		atfskip("no Plan 9 symbols in it (gcc writes ELF's)");
	return fd;
}

static char *self;

static void
symbols(void)
{
	Symbol s, t;
	char b[100];
	int fd;

	fd = openself(self);
	CHECK(fh.txtsz > 10000 && fh.entry >= fh.txtaddr, "text %ld bytes, entry %llux", fh.txtsz, fh.entry);
	REQUIRE(syminit(fd, &fh) > 0, "syminit: %r");
	CHECK(lookup(nil, "machfn", &s) && s.value == (uintptr)machfn, "machfn is at %llux, not %p", s.value, machfn);
	CHECK(lookup(nil, "machvar", &t) && t.value == (uintptr)&machvar, "machvar is at %llux, not %p", t.value, &machvar);
	CHECK(findsym(s.value+4, CTEXT, &t) && strcmp(t.name, "machfn") == 0, "findsym: %s", t.name);
	symoff(b, sizeof b, s.value+4, CTEXT);
	CHECK(strcmp(b, "machfn+4") == 0, "symoff: %s", b);
	CHECK(!lookup(nil, "nosuchsymbol", &s), "a symbol that is not there");
}

static void
maps(void)
{
	Map *m;
	Symbol s;
	ulong v;
	uvlong a;
	int fd, i, n;
	char b[200];

	fd = openself(self);
	machbytype(fh.type);
	REQUIRE(syminit(fd, &fh) > 0, "syminit: %r");
	m = loadmap(nil, fd, &fh);
	REQUIRE(m != nil, "loadmap: %r");
	REQUIRE(lookup(nil, "machvar", &s), "no machvar");
	CHECK(get4(m, s.value, &v) > 0 && v == 0x12345678, "machvar in the file: %lux", v);
	CHECK(get4(m, 0x10, &v) < 0, "address 0x10 is in the file");
	REQUIRE(lookup(nil, "machfn", &s), "no machfn");
	a = s.value;
	for(i = 0; i < 4; i++){
		b[0] = 0;
		n = machdata->das(m, a, 0, b, sizeof b);
		if(n <= 0 || b[0] == 0 || strstr(b, "?") != nil)
			break;
		CHECK(machdata->instsize(m, a) == n, "instsize at %llux", a);
		a += n;
	}
	CHECK(i == 4, "instruction %d of machfn: %s", i, b);
}

/* the running process */
static void
memory(void)
{
	Map *m;
	Symbol s;
	char b[64];
	int fd, tfd, pid;
	ulong v;

	close(openself(self));
	pid = fork();
	if(pid == 0){
		machvar = 0x7654321;
		for(;;)
			sleep(1000);
	}
	sleep(200);
	snprint(b, sizeof b, "/proc/%d/text", pid);
	tfd = openself(b);
	machbytype(fh.type);
	syminit(tfd, &fh);
	snprint(b, sizeof b, "/proc/%d/mem", pid);
	fd = open(b, ORDWR);
	REQUIRE(fd >= 0, "%s: %r", b);
	m = attachproc(pid, 0, fd, &fh);
	if(m == nil)
		atffail("attachproc: %r");
	else{
		CHECK(lookup(nil, "machvar", &s) && get4(m, s.value, &v) > 0 && v == 0x7654321, "machvar in the process: %lux", v);
		CHECK(put4(m, s.value, 5) > 0 && get4(m, s.value, &v) > 0 && v == 5, "put4: %lux: %r", v);
	}
	postnote(PNPROC, pid, "kill");
	waitpid();
}

static void
numbers(void)
{
	char b[40];
	uchar d[8] = {0x40, 0x09, 0x21, 0xfb, 0x54, 0x44, 0x2d, 0x18}, e[8];
	int i;

	CHECK(beswab(leswab(0x1234)) == 0x3412, "swab");
	CHECK(beswal(leswal(0x12345678)) == 0x78563412, "swal");
	CHECK(beswav(leswav(0x123456789abcdef0ULL)) == 0xf0debc9a78563412ULL, "swav");
	for(i = 0; i < 8; i++)
		e[i] = d[7-i];
	beieeedftos(b, sizeof b, d);
	CHECK(fabs(atof(b)-PI) < 1e-6, "beieeedftos: %s", b);
	leieeedftos(b, sizeof b, e);
	CHECK(fabs(atof(b)-PI) < 1e-6, "leieeedftos: %s", b);
	CHECK(machbyname("amd64") && machbyname("386") && machbyname("arm64") && !machbyname("pdp7"), "machbyname");
}

static Atfcase cases[] = {
	{"symbols", "crackhdr, syminit, lookup, findsym", symbols},
	{"maps", "loadmap, get4, disassembly", maps},
	{"memory", "attachproc, get4, put4", memory, 60},
	{"numbers", "byte order, floating point", numbers},
	{nil},
};

void
main(int argc, char **argv)
{
	self = smprint("/proc/%d/text", getpid());
	atfmain(argc, argv, cases);
}
