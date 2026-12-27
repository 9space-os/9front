/* libaml (aml(2)): byte code written by hand after the ACPI specification, 20 */
#include <u.h>
#include <libc.h>
#include <aml.h>
#include <atf.h>

static uchar code[] = {
	/* Name(NUM_, 0x1234) */
	0x08, 'N','U','M','_', 0x0b, 0x34, 0x12,
	/* Name(BIG_, 0x1122334455667788) */
	0x08, 'B','I','G','_', 0x0e, 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11,
	/* Name(STR_, "text") */
	0x08, 'S','T','R','_', 0x0d, 't','e','x','t', 0,
	/* Name(BUF_, Buffer(4){1,2,3,4}) */
	0x08, 'B','U','F','_', 0x11, 0x07, 0x0a, 0x04, 1, 2, 3, 4,
	/* Name(PKG_, Package(3){One, 0x55, "p"}) */
	0x08, 'P','K','G','_', 0x12, 0x08, 0x03, 0x01, 0x0a, 0x55, 0x0d, 'p', 0,
	/* Name(HID_, EisaId("PNP0A03")) */
	0x08, 'H','I','D','_', 0x0c, 0x41, 0xd0, 0x0a, 0x03,
	/* Method(ADD_, 2){Return(Add(Arg0, Arg1))} */
	0x14, 0x0b, 'A','D','D','_', 0x02, 0xa4, 0x72, 0x68, 0x69, 0x00,
	/* Method(MAX_, 2){If(LGreater(Arg0, Arg1)){Return(Arg0)} Return(Arg1)} */
	0x14, 0x0f, 'M','A','X','_', 0x02,
		0xa0, 0x06, 0x94, 0x68, 0x69, 0xa4, 0x68, 0xa4, 0x69,
	/* Method(SUM_, 1){Store(0, Local0) While(Arg0){Add(Local0, Arg0, Local0) Decrement(Arg0)} Return(Local0)} */
	0x14, 0x14, 'S','U','M','_', 0x01,
		0x70, 0x00, 0x60, 0xa2, 0x08, 0x68, 0x72, 0x60, 0x68, 0x60, 0x76, 0x68, 0xa4, 0x60,
	/* Method(INC_, 0){Increment(NUM_) Return(NUM_)} */
	0x14, 0x10, 'I','N','C','_', 0x00, 0x75, 'N','U','M','_', 0xa4, 'N','U','M','_',
	/* Method(LEN_, 1){Return(SizeOf(Arg0))} */
	0x14, 0x09, 'L','E','N','_', 0x01, 0xa4, 0x87, 0x68,
	/* Method(PK1_, 0) of the package's element: Return(DerefOf(Index(PKG_, One))) */
	0x14, 0x0f, 'P','K','1','_', 0x00, 0xa4, 0x83, 0x88, 'P','K','G','_', 0x01, 0x00,
	/* Device(DEV_){Name(_ADR, 7) Method(GET_, 0){Return(_ADR)}} */
	0x5b, 0x82, 0x18, 'D','E','V','_',
		0x08, '_','A','D','R', 0x0a, 0x07,
		0x14, 0x0b, 'G','E','T','_', 0x00, 0xa4, '_','A','D','R',
};

static void
load(void)
{
	amlinit();
	REQUIRE(amlload(code, sizeof code) >= 0, "amlload");
}

static void*
val(char *name)
{
	void *p;

	p = amlwalk(amlroot, name);
	REQUIRE(p != nil, "%s is not there", name);
	return amlval(p);
}

static void
names(void)
{
	void *p, **pp;
	char *s;

	load();
	p = val("NUM");
	CHECK(amltag(p) == 'i' && amlint(p) == 0x1234, "NUM: %c %llux", amltag(p), amlint(p));
	CHECK(amlint(val("BIG")) == 0x1122334455667788ULL, "BIG: %llux", amlint(val("BIG")));
	p = val("STR");
	CHECK(amltag(p) == 's' && amllen(p) == 4 && strcmp(p, "text") == 0, "STR");
	p = val("BUF");
	CHECK(amltag(p) == 'b' && amllen(p) == 4 && memcmp(p, "\1\2\3\4", 4) == 0, "BUF");
	CHECK(amlint(p) == 0x04030201, "BUF as an integer: %llux", amlint(p));
	p = val("PKG");
	pp = p;
	CHECK(amltag(p) == 'p' && amllen(p) == 3, "PKG: %c %d", amltag(p), amllen(p));
	CHECK(amlint(pp[0]) == 1 && amlint(pp[1]) == 0x55 && strcmp(pp[2], "p") == 0, "PKG's elements");
	s = amleisaid(val("HID"));
	CHECK(s != nil && strcmp(s, "PNP0A03") == 0, "HID: %s", s);
	CHECK(amlint(val("\\DEV._ADR")) == 7, "\\DEV._ADR");
	CHECK(amlwalk(amlroot, "NONE") == nil, "NONE");
	p = amlwalk(amlroot, "DEV");
	CHECK(p != nil && amlwalk(p, "_ADR") != nil, "_ADR from DEV");
	amlexit();
}

static void
methods(void)
{
	void *r, *dev;

	load();
	r = nil;
	CHECK(amleval(amlwalk(amlroot, "ADD"), "ii", 40, 2, &r) == 0 && amlint(r) == 42, "ADD: %llud", amlint(r));
	CHECK(amleval(amlwalk(amlroot, "ADD"), "II", 0xffffffffULL, 1ULL, &r) == 0 && amlint(r) == 0x100000000ULL, "ADD: %llux", amlint(r));
	CHECK(amleval(amlwalk(amlroot, "MAX"), "ii", 3, 9, &r) == 0 && amlint(r) == 9, "MAX(3,9): %llud", amlint(r));
	CHECK(amleval(amlwalk(amlroot, "MAX"), "ii", 9, 3, &r) == 0 && amlint(r) == 9, "MAX(9,3): %llud", amlint(r));
	CHECK(amleval(amlwalk(amlroot, "SUM"), "i", 100, &r) == 0 && amlint(r) == 5050, "SUM(100): %llud", amlint(r));
	CHECK(amleval(amlwalk(amlroot, "INC"), "", &r) == 0 && amlint(r) == 0x1235, "INC: %llux", amlint(r));
	CHECK(amlint(val("NUM")) == 0x1235, "NUM after INC: %llux", amlint(val("NUM")));
	CHECK(amleval(amlwalk(amlroot, "LEN"), "s", "seven77", &r) == 0 && amlint(r) == 7, "LEN: %llud", amlint(r));
	CHECK(amleval(amlwalk(amlroot, "PK1"), "", &r) == 0 && amlint(r) == 0x55, "PK1: %llux", amlint(r));
	dev = amlwalk(amlroot, "DEV");
	CHECK(amleval(amlwalk(dev, "GET"), "", &r) == 0 && amlint(r) == 7, "DEV.GET: %llud", amlint(r));
	CHECK(amleval(amlwalk(amlroot, "ADD"), "i", 1, &r) < 0, "ADD with one argument");
	/* many, with the garbage collected in between */
	CHECK(amleval(amlwalk(amlroot, "SUM"), "i", 20000, &r) == 0 && amlint(r) == 200010000, "SUM(20000): %llud", amlint(r));
	amlexit();
}

static int
count(void *dot, void *a)
{
	USED(dot);
	(*(int*)a)++;
	return 0;
}

static void
objects(void)
{
	void *p;
	int n;

	load();
	p = amlnew('b', 10);
	CHECK(amltag(p) == 'b' && amllen(p) == 10, "a buffer");
	amltake(p);
	amldrop(p);
	p = amlnew('p', 4);
	CHECK(amltag(p) == 'p' && amllen(p) == 4, "a package");
	p = amlnew('s', 5);
	CHECK(amltag(p) == 's', "a string");
	n = 0;
	amlenum(amlroot, "_ADR", count, &n);
	CHECK(n == 1, "%d times _ADR", n);
	n = 0;
	amlenum(amlroot, nil, count, &n);
	CHECK(n > 15, "%d names", n);
	amlexit();
}

static Atfcase cases[] = {
	{"names", "integers, strings, buffers, packages", names},
	{"methods", "amleval", methods, 60},
	{"objects", "amlnew, amlenum", objects},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
