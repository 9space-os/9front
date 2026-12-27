/* libdtracy: the machine of dtracy(1), with a provider of its own */
#include <u.h>
#include <libc.h>
#include <dtracy.h>
#include <atf.h>

static DTProbe *probe;
static int on;
static uvlong now;

static void
provide(DTProvider *p)
{
	probe = dtpnew("test:one:entry", p, nil);
	dtpnew("test:two:entry", p, nil);
}

static int
enable(DTProbe *p)
{
	USED(p);
	on++;
	return 0;
}

static void
disable(DTProbe *p)
{
	USED(p);
	on--;
}

static DTProvider prov = {"test", provide, enable, disable};
DTProvider *dtproviders[] = {&prov, nil};
int dtnmach;

/* what the kernel gives the library */
uvlong dttime(void) { return ++now; }
void *dtrealloc(void *p, ulong n) { return realloc(p, n); }
void dtfree(void *p) { free(p); }
void *dtmalloc(ulong n) { return mallocz(n, 1); }
int dtmachlock(int m) { return m < 0 ? 0 : m; }
void dtmachunlock(int m) { USED(m); }
void dtcoherence(void) { }
uvlong dtgetvar(int v) { return v == DTV_PID ? 77 : 1000+v; }

int
dtpeek(uvlong a, void *b, int n)
{
	if(a < 4096)
		return -1;
	memmove(b, (void*)(uintptr)a, n);
	return 0;
}

static DTExpr*
expr(u32int *b, int n)
{
	DTExpr *e;

	e = dtmalloc(sizeof *e);
	e->n = n;
	e->b = dtmalloc(n*sizeof b[0]);
	memmove(e->b, b, n*sizeof b[0]);
	return e;
}

static DTChan*
trace(u32int *code, int n, DTExpr *pred)
{
	DTChan *c;
	DTActGr *g;

	if(dtnmach == 0){
		dtinit(1);
		dtnmach = 1;
	}
	c = dtcnew();
	REQUIRE(c != nil, "dtcnew");
	g = dtmalloc(sizeof *g);
	g->nact = 1;
	g->pred = pred;
	g->reclen = 12+8;	/* the header and what it traces */
	g->acts = dtmalloc(sizeof(DTAct));
	g->acts[0].type = ACTTRACE;
	g->acts[0].size = 8;
	g->acts[0].p = expr(code, n);
	REQUIRE(dtgverify(c, g) >= 0, "dtgverify: %r");
	REQUIRE(dtcaddgr(c, "test:one:entry", g) == 1, "dtcaddgr: %r");
	return c;
}

static s64int
get(uchar *p, int n)
{
	uvlong v;
	int i;

	v = 0;
	for(i = n-1; i >= 0; i--)
		v = v<<8 | p[i];
	return v;
}

/* what the expression gives for two arguments */
static s64int
run(u32int *code, int n, s64int a, s64int b)
{
	static uchar buf[DTBUFSZ];
	DTChan *c;
	DTTrigInfo info;
	int r;

	c = trace(code, n, nil);
	dtcrun(c, DTCGO);
	memset(&info, 0, sizeof info);
	info.arg[0] = a;
	info.arg[1] = b;
	dtptrigger(probe, &info);
	r = dtcread(c, buf, sizeof buf);
	dtcfree(c);
	if(r != 20){
		atffail("a record of %d bytes: %r", r);
		return -1;
	}
	return get(buf+12, 8);
}

static void
alu(void)
{
	static struct { int op; s64int a, b, want; } t[] = {
		DTE_ADD, 40, 2, 42,			DTE_SUB, 1, 2, -1,
		DTE_MUL, -3, 7, -21,			DTE_SDIV, -20, 3, -6,
		DTE_SMOD, -20, 3, -2,			DTE_UDIV, 20, 3, 6,
		DTE_UDIV, -1, 2, 0x7fffffffffffffffLL,	DTE_UMOD, 20, 3, 2,
		DTE_AND, 12, 10, 8,			DTE_OR, 12, 10, 14,
		DTE_XOR, 12, 10, 6,			DTE_XNOR, 12, 10, ~6,
		DTE_LSL, 1, 40, 1LL<<40,		DTE_LSR, -1, 60, 15,
		DTE_ASR, -16, 2, -4,			DTE_SEQ, 5, 5, 1,
		DTE_SNE, 5, 5, 0,			DTE_SLT, -1, 0, 1,
		DTE_SLE, 1, 0, 0,			DTE_SLE, 0, 0, 1,
	};
	u32int c[4];
	s64int v;
	int i;

	c[0] = DTE(DTE_LDV, DTV_ARG0, 1, 0);
	c[1] = DTE(DTE_LDV, DTV_ARG1, 2, 0);
	c[3] = DTE(DTE_RET, 3, 0, 0);
	for(i = 0; i < nelem(t); i++){
		c[2] = DTE(t[i].op, 1, 2, 3);
		v = run(c, 4, t[i].a, t[i].b);
		CHECK(v == t[i].want, "op %x of %lld and %lld: %lld", t[i].op, t[i].a, t[i].b, v);
	}
	/* sign and zero extension, a branch */
	c[2] = DTE(DTE_SXT, 1, 8, 3);
	CHECK(run(c, 4, 0x1ff, 0) == -1, "sxt 8");
	c[2] = DTE(DTE_ZXT, 1, 8, 3);
	CHECK(run(c, 4, 0x1ff, 0) == 0xff, "zxt 8");
	c[2] = DTE(DTE_ZXT, 1, 64, 3);
	CHECK(run(c, 4, -1, 0) == -1, "zxt 64");
	c[0] = DTE(DTE_LDV, DTV_ARG0, 1, 0);
	c[1] = DTE(DTE_BEQ, 1, 0, 1);
	c[2] = DTE(DTE_RET, 1, 0, 0);
	c[3] = DTE(DTE_RET, 0, 0, 0);
	CHECK(run(c, 4, 9, 0) == 9 && run(c, 4, 0, 0) == 0, "beq");
	c[0] = DTE(DTE_LDV, DTV_PID, 1, 0);
	c[1] = DTE(DTE_RET, 1, 0, 0);
	CHECK(run(c, 2, 0, 0) == 77, "the variable pid");
}

static void
verify(void)
{
	static u32int bad[][2] = {
		{DTE(DTE_ADD, 1, 2, 3), DTE(DTE_ADD, 1, 2, 3)},		/* no ret */
		{DTE(DTE_ADD, 16, 2, 3), DTE(DTE_RET, 0, 0, 0)},	/* register 16 */
		{DTE(DTE_ADD, 1, 2, 0), DTE(DTE_RET, 0, 0, 0)},		/* into register 0 */
		{DTE(DTE_BEQ, 0, 0, 1), DTE(DTE_RET, 0, 0, 0)},		/* past the end */
		{DTE(DTE_LDV, DTNVARS, 1, 0), DTE(DTE_RET, 0, 0, 0)},
		{DTE(DTE_ZXT, 1, 65, 1), DTE(DTE_RET, 0, 0, 0)},
		{DTE(0xee, 1, 1, 1), DTE(DTE_RET, 0, 0, 0)},
	};
	static u32int ok[] = {DTE(DTE_BEQ, 0, 0, 0), DTE(DTE_RET, 0, 0, 0)};
	DTExpr e;
	int i;

	e.n = 2;
	for(i = 0; i < nelem(bad); i++){
		e.b = bad[i];
		CHECK(dteverify(&e) < 0, "%d was taken", i);
	}
	e.b = ok;
	CHECK(dteverify(&e) >= 0, "refused: %r");
	e.n = 0;
	CHECK(dteverify(&e) < 0, "an empty one was taken");
}

static void
chan(void)
{
	static u32int one[] = {DTE(DTE_LDV, DTV_ARG0, 1, 0), DTE(DTE_RET, 1, 0, 0)};
	static uchar buf[DTBUFSZ];
	DTChan *c;
	DTTrigInfo info;
	DTProbe **l;
	int i, n, sum;

	/* only when arg0 is not 0 */
	c = trace(one, 2, expr(one, 2));
	CHECK(on == 1, "enabled %d times", on);
	memset(&info, 0, sizeof info);
	info.arg[0] = 5;
	dtptrigger(probe, &info);
	CHECK(dtcread(c, buf, sizeof buf) == 0, "a record before it runs");
	dtcrun(c, DTCGO);
	for(i = 0; i < 100; i++){
		info.arg[0] = i%2 ? i : 0;
		dtptrigger(probe, &info);
	}
	n = dtcread(c, buf, sizeof buf);
	CHECK(n == 50*20, "%d bytes, not 50 records", n);
	sum = 0;
	for(i = 0; i < n; i += 20)
		sum += get(buf+i+12, 8);
	CHECK(sum == 2500, "the sum of the odd: %d", sum);
	CHECK(dtcread(c, buf, sizeof buf) == 0, "read twice");
	/* more than the buffer holds: dropped, not written past it */
	info.arg[0] = 1;
	for(i = 0; i < 10000; i++)
		dtptrigger(probe, &info);
	n = dtcread(c, buf, sizeof buf);
	CHECK(n == DTBUFSZ/20*20, "a full buffer: %d", n);
	dtcrun(c, DTCSTOP);
	dtptrigger(probe, &info);
	CHECK(dtcread(c, buf, sizeof buf) == 0, "a record after the stop");
	dtcfree(c);
	CHECK(on == 0, "still enabled %d times", on);
	n = dtpmatch("test:*:entry", &l);
	CHECK(n == 2, "test:*:entry matches %d", n);
	n = dtpmatch("test:none:entry", &l);
	CHECK(n == 0, "test:none:entry matches %d", n);
}

static void
pack(void)
{
	static u32int one[] = {DTE(DTE_LDV, DTV_ARG0, 1, 0), DTE(DTE_RET, 1, 0, 0)};
	DTActGr g, *h;
	DTAct a[2];
	Fmt f;
	char *s, *e, *t;

	memset(&g, 0, sizeof g);
	memset(a, 0, sizeof a);
	g.id = 4;
	g.nact = 2;
	g.acts = a;
	g.pred = expr(one, 2);
	a[0].type = ACTTRACE;
	a[0].size = 4;
	a[0].p = expr(one, 2);
	a[1].type = ACTTRACESTR;
	a[1].size = 32;
	a[1].p = expr(one, 2);
	fmtstrinit(&f);
	dtgpack(&f, &g);
	s = fmtstrflush(&f);
	e = dtgunpack(s, &h);
	REQUIRE(e != nil && h != nil, "dtgunpack of %s: %r", s);
	CHECK(*e == 0 || *e == '\n', "left: %s", e);
	CHECK(h->nact == 2 && h->acts[1].size == 32 && h->pred != nil && h->pred->n == 2 && h->pred->b[1] == one[1], "another group");
	fmtstrinit(&f);
	dtgpack(&f, h);
	t = fmtstrflush(&f);
	CHECK(strcmp(s, t) == 0, "packed again:\n%s\n%s", s, t);
	h = nil;
	CHECK(dtgunpack("nonsense", &h) == nil, "nonsense was unpacked");
	s[strlen(s)/2] = 0;
	CHECK(dtgunpack(s, &h) == nil, "half of it was unpacked");
}

static Atfcase cases[] = {
	{"alu", "each instruction", alu},
	{"verify", "programs that are refused", verify},
	{"chan", "probes, predicates, a full buffer", chan},
	{"pack", "dtgpack, dtgunpack", pack},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
