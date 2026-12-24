#include	"u.h"
#include	"../port/lib.h"
#include	"mem.h"
#include	"dat.h"
#include	"fns.h"

#define	MAXCONF 64
static char *confname[MAXCONF];
static char *confval[MAXCONF];
static int nconf;
static char maxmem[256];
static int cpus;
static char ncpu[256];
static char timebase[32];

/*
 * the harts the kernel can run on: /cpus/cpu@N nodes not "disabled"
 * (PolarFire's E51 monitor core is), with an mmu ("mmu-type": the
 * kernel pages) and the D extension (riscv,isa's letters before the
 * first '_', or riscv,isa-extensions: every process has the fpu, fpu.c).
 * The monitor cores are rv64imac: the VisionFive 2's S7, hart 0, which
 * u-boot's own device tree leaves "okay" and even gives an mmu-type
 * (started, it traps in OpenSBI). A node without either isa property
 * counts. reg, status, mmu-type and the isa come in any order, a node is
 * done when the next one starts.
 */
static int harts[MAXMACH];
static int nharts;
static struct {
	char	path[64];
	int	hart;
	int	off;
	int	mmu;
	int	nofpu;	/* an isa property without d */
} cpunode = { "", -1, 0, 0, 0 };

static void
cpunodeend(void)
{
	if(cpunode.hart >= 0 && !cpunode.off && cpunode.mmu && !cpunode.nofpu
	&& nharts < nelem(harts))
		harts[nharts++] = cpunode.hart;
	cpunode.path[0] = 0;
	cpunode.hart = -1;
	cpunode.off = 0;
	cpunode.mmu = 0;
	cpunode.nofpu = 0;
}

/* riscv,isa ("rv64imafdc_zicsr..."): d among the single letters */
static int
isahasd(char *s, int len)
{
	int i;

	if(len < 4 || strncmp(s, "rv", 2) != 0)
		return 1;	/* not understood: as before */
	for(i = 4; i < len && s[i] != '_' && s[i] != 0; i++)
		if(s[i] == 'd')
			return 1;
	return 0;
}

/* a device tree string list (NUL-separated) holds the string x */
static int
strlisthas(char *s, int len, char *x)
{
	char *e;

	for(e = s+len; s < e; s += strlen(s)+1)
		if(strcmp(s, x) == 0)
			return 1;
	return 0;
}

/* the i'th hart of the device tree, -1 after the last */
int
dthart(int i)
{
	if(i < 0 || i >= nharts)
		return -1;
	return harts[i];
}

/* the device tree from the firmware (l.s); its /chosen/bootargs */
uintptr dtbpa;
static char cmdline[4*KiB];

static int
findconf(char *k)
{
	int i;

	for(i = 0; i < nconf; i++)
		if(cistrcmp(confname[i], k) == 0)
			return i;
	return -1;
}

static void
addconf(char *k, char *v)
{
	int i;

	i = findconf(k);
	if(i < 0){
		if(nconf >= MAXCONF)
			return;
		i = nconf++;
		confname[i] = k;
	}
	confval[i] = v;
}

static void
plan9iniinit(char *s, int cmdline)
{
	char *toks[MAXCONF];
	int i, c, n;
	char *v;

	if((c = *s) < ' ' || c >= 0x80)
		return;
	if(cmdline)
		n = tokenize(s, toks, MAXCONF);
	else
		n = getfields(s, toks, MAXCONF, 1, "\n");
	for(i = 0; i < n; i++){
		if(toks[i][0] == '#')
			continue;
		v = strchr(toks[i], '=');
		if(v == nil)
			continue;
		*v++ = '\0';
		addconf(toks[i], v);
	}
}

/* the sys pin controller's phandle and the gpios references to pins (devtreeprop) */
static u32int syspinph;
static struct {
	u32int	ph;
	u32int	pin;
} pinref[32];
static int npinref;

static void
pinrefsend(void)
{
	int i;

	for(i = 0; i < npinref; i++)
		if(syspinph != 0 && pinref[i].ph == syspinph && pinref[i].pin < 64)
			soc.pinbusy |= 1ULL << pinref[i].pin;
}

typedef struct Devtree Devtree;
struct Devtree
{
	uchar	*base;
	uchar	*end;
	char	*stab;
	char	path[1024];
};

enum {
	DtHeader	= 0xd00dfeed,
	DtBeginNode	= 1,
	DtEndNode	= 2,
	DtProp		= 3,
	DtEnd		= 9,
};

static u32int
beget4(uchar *p)
{
	return (u32int)p[0]<<24 | (u32int)p[1]<<16 | (u32int)p[2]<<8 | (u32int)p[3];
}

static void
devtreeprop(char *path, char *key, void *val, int len)
{
	uvlong addr;
	uchar *p = val;
	char *q;
	int i;

	if((strncmp(path, "/memory", 7) == 0 || strncmp(path, "/memory@0", 9) == 0)
	&& strcmp(key, "reg") == 0){
		if(findconf("*maxmem") < 0 && len == 16){
			/* #address-cells and #size-cells 2: base and size, high words first */
			addr = (uvlong)beget4(p)<<32 | beget4(p+4);
			addr += (uvlong)beget4(p+8)<<32 | beget4(p+12);
			snprint(maxmem, sizeof(maxmem), "%#llux", addr);
			addconf("*maxmem", maxmem);
		}
		return;
	}
	/*
	 * the interrupts of the machine's devices (soc), from their nodes
	 * (name@address): the same registers on a board and in qemu's
	 * model, but other interrupts (FU740's uart0 39, FU540's 4)
	 */
	if(strcmp(key, "interrupts") == 0 && len >= 4 && (q = strrchr(path, '@')) != nil){
		addr = strtoull(q+1, nil, 16);
		if(addr == soc.uart)
			soc.uartirq = beget4(p);
		for(i = 0; i < nelem(soc.ether); i++)
			if(addr != 0 && addr == soc.ether[i])
				soc.etherirq[i] = beget4(p);
		if(addr != 0 && addr == (soc.sdhc & ~0xFFF))
			soc.sdhcirq = beget4(p);
		for(i = 0; i < nelem(soc.dwmmc); i++)
			if(addr != 0 && addr == soc.dwmmc[i])
				soc.dwmmcirq[i] = beget4(p);
		if(addr != 0 && addr == soc.syspin)
			soc.syspinirq = beget4(p);
		return;
	}
	/*
	 * the sd hosts' fifo depth (dwmmc): Fifoth's reset value tells it
	 * too, but u-boot has changed Fifoth by then
	 */
	if(strcmp(key, "fifo-depth") == 0 && len == 4 && (q = strrchr(path, '@')) != nil){
		addr = strtoull(q+1, nil, 16);
		for(i = 0; i < nelem(soc.dwmmc); i++)
			if(addr != 0 && addr == soc.dwmmc[i])
				soc.dwmmcfifo[i] = beget4(p);
		return;
	}
	/* the ethernets' addresses u-boot puts in at bootm (its ethaddr, eth1addr) */
	if(strcmp(key, "local-mac-address") == 0 && len == 6 && (q = strrchr(path, '@')) != nil){
		addr = strtoull(q+1, nil, 16);
		for(i = 0; i < nelem(soc.ether); i++)
			if(addr != 0 && addr == soc.ether[i])
				memmove(soc.etherea[i], p, 6);
		return;
	}
	/*
	 * the pins of the sys pin controller's groups (jh7110pin.c: not
	 * gpio(3)'s): pinmux cells of its nodes, the pin in bits 7:0
	 * (FreeBSD's jh7110_gpio.c)
	 */
	if(soc.syspin != 0 && strncmp(path, "/soc/gpio@", 10) == 0 && strtoull(path+10, &q, 16) == soc.syspin){
		if(*q == '/' && strcmp(key, "pinmux") == 0){
			for(i = 0; i+4 <= len; i += 4)
				if(p[i+3] < 64)
					soc.pinbusy |= 1ULL << p[i+3];
		} else if(*q == 0 && strcmp(key, "phandle") == 0 && len == 4)
			syspinph = beget4(p);
		return;
	}
	/*
	 * the pins other nodes name in their gpios properties (gpio-restart,
	 * a card detect): phandle, pin, flags; taken once the controller's
	 * phandle is known (pinrefsend), as a reference may come first
	 */
	if(soc.syspin != 0 && (strcmp(key, "gpios") == 0 || (q = strstr(key, "-gpios")) != nil && q[6] == 0)){
		for(i = 0; i+12 <= len && npinref < nelem(pinref); i += 12){
			pinref[npinref].ph = beget4(p+i);
			pinref[npinref].pin = beget4(p+i+4);
			npinref++;
		}
		return;
	}
	/* the plic's sources (plic.c): FU540 53, FU740 69, the icicle 186 */
	if(strcmp(key, "riscv,ndev") == 0 && len == 4){
		soc.nirq = beget4(p) + 1;
		return;
	}
	/* the time csr's frequency (clock.c): 10MHz on qemu's virt, 1MHz on the icicle */
	if(strcmp(path, "/cpus") == 0 && strcmp(key, "timebase-frequency") == 0 && len == 4){
		if(findconf("*timebase") < 0){
			snprint(timebase, sizeof(timebase), "%ud", beget4(p));
			addconf("*timebase", timebase);
		}
		return;
	}
	if(strncmp(path, "/cpus/cpu@", 10) == 0 && strchr(path+10, '/') == nil){
		if(strcmp(path, cpunode.path) != 0){
			cpunodeend();
			strncpy(cpunode.path, path, sizeof(cpunode.path)-1);
		}
		if(strcmp(key, "reg") == 0 && len >= 4)
			cpunode.hart = beget4(p);
		else if(strcmp(key, "status") == 0)
			cpunode.off = strcmp(val, "disabled") == 0;
		else if(strcmp(key, "mmu-type") == 0)
			cpunode.mmu = 1;
		else if(strcmp(key, "riscv,isa") == 0)
			cpunode.nofpu = !isahasd(val, len);
		else if(strcmp(key, "riscv,isa-extensions") == 0)
			cpunode.nofpu = !strlisthas(val, len, "d");
		return;
	}
	if(strncmp(path, "/chosen", 7) == 0 && strcmp(key, "bootargs") == 0){
		if(len >= sizeof(cmdline))
			len = sizeof(cmdline)-1;
		memmove(cmdline, val, len);
		cmdline[len] = 0;
		plan9iniinit(cmdline, 1);
		return;
	}
}

static uchar*
devtreenode(Devtree *t, uchar *p, char *cp)
{
	uchar *e = (uchar*)t->stab;
	char *s;
	int n;

	if(p+4 > e || beget4(p) != DtBeginNode)
		return nil;
	p += 4;
	if((s = memchr((char*)p, 0, e - p)) == nil)
		return nil;
	n = s - (char*)p;
	cp += n;
	if(cp >= &t->path[sizeof(t->path)])
		return nil;
	memmove(cp - n, (char*)p, n);
	*cp = 0;
	p += (n + 4) & ~3;
	while(p+12 <= e && beget4(p) == DtProp){
		n = beget4(p+4);
		if(p + 12 + n > e)
			return nil;
		s = t->stab + beget4(p+8);
		if(s < t->stab || s >= (char*)t->end
		|| memchr(s, 0, (char*)t->end - s) == nil)
			return nil;
		devtreeprop(t->path, s, p+12, n);
		p += 12 + ((n + 3) & ~3);
	}
	while(p+4 <= e && beget4(p) == DtBeginNode){
		*cp = '/';
		p = devtreenode(t, p, cp+1);
		if(p == nil)
			return nil;
	}
	if(p+4 > e || beget4(p) != DtEndNode)
		return nil;
	return p+4;
}

static int
parsedevtree(uchar *base, uintptr len)
{
	Devtree t[1];
	u32int total;

	if(len < 28 || beget4(base) != DtHeader)
		return -1;
	total = beget4(base+4);
	if(total < 28 || total > len)
		return -1;
	t->base = base;
	t->end = t->base + total;
	t->stab = (char*)base + beget4(base+12);
	if(t->stab >= (char*)t->end)
		return -1;
	devtreenode(t, base + beget4(base+8), t->path);
	cpunodeend();
	pinrefsend();
	cpus = nharts;
	return  0;
}

void
bootargsinit(void)
{
	void *va;
	uintptr len;

	/* plan9.ini first, the command line's settings over it */
	BOOTARGS[BOOTARGSLEN-1] = 0;
	plan9iniinit(BOOTARGS, 0);
	if(dtbpa == 0 || (len = cankaddr(dtbpa)) == 0)
		return;
	va = KADDR(dtbpa);
	/*
	 * the firmware puts the tree near the end of the ram, l.s maps
	 * only the first 4 GB and meminit the rest later, from the tree
	 */
	if(dtbpa >= PHYSDRAM){
		kmapram(dtbpa, dtbpa+8);	/* magic, size */
		if(beget4(va) == DtHeader)
			kmapram(dtbpa, dtbpa+beget4((uchar*)va+4));
	}
	if(parsedevtree(va, len) == 0){
		/* user can provide fewer ncpu */
		if(findconf("*ncpu") < 0){
			snprint(ncpu, sizeof(ncpu), "%d", cpus);
			addconf("*ncpu", ncpu);
		}
	}
}

char*
getconf(char *name)
{
	int i;

	if((i = findconf(name)) < 0)
		return nil;
	return confval[i];
}

void
setconfenv(void)
{
	int i;

	if(nconf < 0){
		/* use defaults when there was no configuration */
		ksetenv("console", "0", 1);
		return;
	}

	for(i = 0; i < nconf; i++){
		if(confname[i][0] != '*')
			ksetenv(confname[i], confval[i], 0);
		ksetenv(confname[i], confval[i], 1);
	}
}

void
writeconf(void)
{
	char *p, *q;
	int n;

	p = getconfenv();
	if(waserror()) {
		free(p);
		nexterror();
	}

	/* convert to name=value\n format */
	for(q=p; *q; q++) {
		q += strlen(q);
		*q = '=';
		q += strlen(q);
		*q = '\n';
	}
	n = q - p + 1;
	if(n >= BOOTARGSLEN)
		error("kernel configuration too large");
	memmove(BOOTARGS, p, n);
	memset(BOOTARGS+n, 0, BOOTARGSLEN-n);
	poperror();
	free(p);
}
