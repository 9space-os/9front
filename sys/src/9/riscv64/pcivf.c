/*
 * PCI Express on the StarFive JH7110 (VisionFive 2): PLDA's XpressRICH
 * root port. Port 0 carries the board's VL805 (xhci), port 1 the M.2
 * slot. The register facts are from NetBSD's
 * sys/arch/riscv/starfive/jh7110_pcie.c and jh7110_pciephy.c and
 * OpenBSD's sys/arch/riscv64/dev/stfpcie.c and stfpciephy.c (BSD/ISC),
 * the addresses, interrupts and windows from the device tree
 * (jh7110.dtsi, jh7110-common.dtsi; GPL-2.0 OR MIT). The frame (config
 * access, the interrupt vectors, pcicfginit) is pcivirt.c's.
 *
 * The controller is no ECAM host by itself: its address translation
 * table 0 turns the "cfg" window into configuration requests, tables 1
 * and up pass the memory windows. INTA-D arrive as bits of one local
 * interrupt (the plic's source 56, port 1: 57). No MSI yet (the
 * controller has 32 vectors of its own, Imsiaddr/Istatusmsi).
 *
 * One port only (Port0): port/pci.c has one root and one bus number
 * space; the second port needs its buses after the first's (see README).
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "io.h"
#include "../port/pci.h"

typedef struct Intvec Intvec;
typedef struct Port Port;

struct Intvec {
	Pcidev *p;
	void (*f)(Ureg*, void*);
	void *a;
};

struct Port {
	uvlong	cfg;		/* the device tree's reg "cfg" */
	uvlong	cfgsize;
	uintptr	apb;		/* reg "apb": the controller's registers */
	int	stg;		/* this port's words in the stg syscon */
	uvlong	mem;		/* 32-bit memory window (pci address = cpu address) */
	uvlong	memsize;
	uvlong	pmem;		/* 64-bit prefetchable window */
	uvlong	pmemsize;
	int	irq;
	int	n;		/* for socpcieon: clocks, resets, phy, PERST# */
};

static Port ports[] = {
	{ 0x940000000ULL, 0x1000000, 0x2B000000, 0x48,
	  0x30000000, 0x08000000, 0x900000000ULL, 0x40000000, 56, 0 },
	{ 0x9C0000000ULL, 0x1000000, 0x2C000000, 0x1F8,
	  0x38000000, 0x08000000, 0x980000000ULL, 0x40000000, 57, 1 },
};

enum {
	Port0		= 0,		/* the VL805's */

	Stgsyscon	= 0x10240000,

	/* the controller's registers (words) */
	Gen		= 0x80/4,
		Rp		= 1<<0,		/* root port */
	Pciids		= 0x9C/4,		/* revision 7:0, class code 31:8 */
	Misc		= 0xB4/4,
		Phyfuncdis	= 1<<15,
	Winrom		= 0xFC/4,
		Pref64		= 1<<3,
	Imask		= 0x180/4,
	Istatus		= 0x184/4,
		Intx		= 0xF<<24,	/* INTA..INTD */
		Msi		= 1<<28,
	Imsiaddr	= 0x190/4,
	Istatusmsi	= 0x194/4,
	Pmsgrx		= 0x3F0/4,
		Ltr		= 1<<2,
	Win0param	= 0x600/4,		/* pci to cpu (dma): table 0 */
		Win0size	= 0x25<<1,
	Win0src		= 0x604/4,
	Atr		= 0x800/4,		/* cpu to pci: table n at Atr + 8*n words */
		Aparam		= 0,		/* cpu address low | size<<1 | Impl */
		Asrchi		= 1,
		Atrsllo		= 2,		/* pci address */
		Atrslhi		= 3,
		Atrslparam	= 4,
		Impl		= 1<<0,
		Trslmem		= 0,
		Trslcfg		= 1,

	/* the stg syscon's words of a port (bytes from Port.stg) */
	Arfun		= 0x78,
		Arslvl		= 0x7FFF<<8,	/* bits 22:8 */
		Arphyfunc	= 17,		/* bits 20:17 */
	Awfun		= 0x7C,
		Awslvl		= 0x7FFF<<0,	/* bits 14:0 */
		Awphyfunc	= 9,		/* bits 12:9 */
		Ckrefsrc	= 3<<18,
		Ckrefsrc2	= 2<<18,
		Clkreq		= 1<<22,
	Rpnep		= 0xE8,
		Krpnep		= 1<<8,
	Lnksta		= 0x170,
		Linkactive	= 1<<5,

	Nbus		= 16,			/* a megabyte of the cfg window each */
};

static volatile u32int *apb;	/* volatile: device registers */
static volatile u32int *stg;
static volatile uchar *ecam;	/* volatile: configuration registers */
static int linkup;
static Intvec vec[32];
static Lock veclock;

static int
log2of(uvlong v)
{
	int n;

	for(n = 0; v > 1; v >>= 1)
		n++;
	return n;
}

/*
 * The root port (bus 0) and the link's other end (bus 1) hold one
 * device each; the controller answers for every device number there
 * (NetBSD's conf_ok, OpenBSD's bus_maxdevs). Nothing behind the root
 * port may be asked while the link is down.
 */
static volatile void*
cfgaddr(int tbdf, int rno)
{
	int bno, dno;

	bno = BUSBNO(tbdf);
	dno = BUSDNO(tbdf);
	if(ecam == nil || bno >= Nbus)
		return nil;
	if(bno < 2 && dno != 0)
		return nil;
	if(bno > 0 && !linkup)
		return nil;
	return ecam + (bno<<20 | dno<<15 | BUSFNO(tbdf)<<12) + rno;
}

/*
 * TO VERIFY on the board: the root port's own BAR0/BAR1. If they read
 * as a (large) memory BAR, pcibusmap would give the bridge itself a
 * piece of the window; then they are hidden here (read 0, writes
 * dropped). NetBSD writes 0 to them (apb + 0x1010, 0x1014).
 */
static int
hidden(int tbdf, int rno)
{
	return BUSBNO(tbdf) == 0 && (rno == PciBAR0 || rno == PciBAR1);
}

int
pcicfgrw32(int tbdf, int rno, int data, int read)
{
	volatile u32int *p;	/* volatile: configuration registers */

	rno &= ~3;
	if((p = cfgaddr(tbdf, rno)) == nil)
		return -1;
	if(hidden(tbdf, rno))
		return read ? 0 : data;
	if(read)
		data = *p;
	else
		*p = data;
	return data;
}

/*
 * Both BSD drivers read and write whole words only; narrower accesses
 * are made from them here. A write into the word of the command
 * register must not write the status bits back (they clear by writing 1).
 */
static int
cfgrwpart(int tbdf, int rno, int data, int read, int size)
{
	int x, shift;
	u32int mask;

	shift = (rno & 3) * 8;
	mask = (size == 1 ? 0xFF : 0xFFFF) << shift;
	x = pcicfgrw32(tbdf, rno, 0, 1);
	if(read){
		if(cfgaddr(tbdf, rno & ~3) == nil)
			return -1;
		return (x & mask) >> shift;
	}
	if(cfgaddr(tbdf, rno & ~3) == nil)
		return -1;
	if((rno & ~3) == PciPCR)
		x &= 0xFFFF;
	x = (x & ~mask) | ((data << shift) & mask);
	pcicfgrw32(tbdf, rno, x, 0);
	return data;
}

int
pcicfgrw16(int tbdf, int rno, int data, int read)
{
	return cfgrwpart(tbdf, rno & ~1, data, read, 2);
}

int
pcicfgrw8(int tbdf, int rno, int data, int read)
{
	return cfgrwpart(tbdf, rno, data, read, 1);
}

/*
 * INTx are level interrupts: the handlers first, then the acknowledge
 * (as both BSD drivers). All four pins call every handler: the vectors
 * are few and the handlers check their own device.
 */
static void
pciinterrupt(Ureg *ureg, void*)
{
	u32int status;
	Intvec *v;
	int i;

	status = apb[Istatus];
	if(status == 0)
		return;
	if(status & Intx)
		for(i = 0; i < nelem(vec); i++){
			v = &vec[i];
			if(v->f != nil)
				v->f(ureg, v->a);
		}
	apb[Istatus] = status;
	coherence();
}

void
pciintrenable(int tbdf, void (*f)(Ureg*, void*), void *a)
{
	Pcidev *p;
	Intvec *v;
	int i;

	if(apb == nil)
		return;
	if((p = pcimatchtbdf(tbdf)) == nil){
		print("pciintrenable: %T: unknown device\n", tbdf);
		return;
	}
	ilock(&veclock);
	for(i = 0; i < nelem(vec); i++){
		v = &vec[i];
		if(v->f == nil){
			v->p = p;
			v->a = a;
			v->f = f;
			break;
		}
	}
	iunlock(&veclock);
	if(i == nelem(vec))
		print("pciintrenable: %T: no vector free\n", tbdf);
}

void
pciintrdisable(int tbdf, void (*f)(Ureg*, void*), void *a)
{
	Pcidev *p;
	Intvec *v;
	int i;

	if(apb == nil)
		return;
	if((p = pcimatchtbdf(tbdf)) == nil){
		print("pciintrdisable: %T: unknown device\n", tbdf);
		return;
	}
	ilock(&veclock);
	for(i = 0; i < nelem(vec); i++){
		v = &vec[i];
		if(v->p == p && v->f == f && v->a == a)
			v->f = nil;
	}
	iunlock(&veclock);
}

static void
stgrmw(int off, u32int clr, u32int set)
{
	stg[off/4] = (stg[off/4] & ~clr) | set;
	coherence();
}

/* a translation table: 2^(size field + 1) bytes from cpu to pci (see README on the field) */
static void
atr(int n, uvlong cpu, uvlong pci, uvlong size, int kind)
{
	volatile u32int *t;	/* volatile: device registers */

	t = apb + Atr + 8*n;
	t[Aparam] = (u32int)cpu | (log2of(size)-1)<<1 | Impl;
	t[Asrchi] = cpu>>32;
	t[Atrsllo] = (u32int)pci;
	t[Atrslhi] = pci>>32;
	t[Atrslparam] = kind;
}

static int
pcieinit(Port *pt)
{
	int i;

	apb = vmap(pt->apb, 0x100000);
	stg = vmap(Stgsyscon, 0x1000);
	ecam = vmap(pt->cfg, Nbus<<20);
	if(apb == nil || stg == nil || ecam == nil){
		apb = nil;
		ecam = nil;
		return -1;
	}

	/* the order is NetBSD's and OpenBSD's attach */
	stgrmw(pt->stg + Rpnep, 0, Krpnep);
	stgrmw(pt->stg + Awfun, Ckrefsrc, Ckrefsrc2);
	stgrmw(pt->stg + Awfun, 0, Clkreq);

	socpcieon(pt->n);		/* clocks, resets, the phy's tuning (socvf.c) */
	socpcieperst(pt->n, 1);		/* PERST# asserted */

	/* mask and acknowledge everything */
	apb[Imask] = 0;
	apb[Istatus] = ~0;

	/* the functions 1-3 of the phy off */
	for(i = 1; i < 4; i++){
		stgrmw(pt->stg + Arfun, Arslvl, i<<Arphyfunc);
		stgrmw(pt->stg + Awfun, Awslvl, i<<Awphyfunc);
		apb[Misc] |= Phyfuncdis;
		coherence();
	}
	stgrmw(pt->stg + Arfun, Arslvl, 0);
	stgrmw(pt->stg + Awfun, Awslvl, 0);

	apb[Gen] |= Rp;
	apb[Pciids] = (apb[Pciids] & 0xFF) | 0x060400<<8;	/* a pci-pci bridge */
	apb[Winrom] |= Pref64;
	apb[Pmsgrx] &= ~Ltr;

	atr(0, pt->cfg, 0, pt->cfgsize, Trslcfg);
	atr(1, pt->mem, pt->mem, pt->memsize, Trslmem);
	atr(2, pt->pmem, pt->pmem, pt->pmemsize, Trslmem);

	/* devices reach all of memory (NetBSD: 2^38 from 0) */
	apb[Win0param] |= Win0size;
	apb[Win0src] = 0;
	coherence();

	/*
	 * PERST# stays asserted 100ms after power and clock are there
	 * (the BSDs' reasoning), then the link trains.
	 */
	delay(100);
	socpcieperst(pt->n, 0);
	for(i = 0; i < 500; i++){
		if(stg[(pt->stg + Lnksta)/4] & Linkactive)
			break;
		delay(1);
	}
	linkup = i < 500;
	if(!linkup){
		print("pcie%d: no link\n", pt->n);
		return 0;	/* the root port alone is still scanned */
	}
	delay(100);		/* before the first configuration request (PCIe: 100ms after training) */
	return 0;
}

static void
pcicfginit(Port *pt)
{
	char *p;
	Pcidev *pciroot;
	ulong ioa;
	uvlong base;

	fmtinstall('T', tbdffmt);

	pcimaxdno = 31;	/* the last device number: pciscan runs to it inclusive, MKBUS masks 32 to 0 */
	if(p = getconf("*pcimaxdno"))
		pcimaxdno = strtoul(p, 0, 0);

	pciscan(0, &pciroot, nil);
	if(pciroot == nil)
		return;

	intrenable(pt->irq, pciinterrupt, nil, BUSUNKNOWN, "pci");
	apb[Imask] = Intx;
	coherence();

	/* no i/o space; memory from the 32-bit window */
	ioa = 0;
	base = pt->mem;
	pcibusmap(pciroot, &base, &ioa, 1);
	if(base > pt->mem + pt->memsize)
		print("pcie%d: memory window too small: %#llux\n", pt->n, base - pt->mem);

	if(getconf("*pcihinv"))
		pcihinv(pciroot);
}

void
pcivflink(void)
{
	Port *pt;

	if(getconf("*nopci"))
		return;
	pt = &ports[Port0];
	if(pcieinit(pt) < 0){
		print("pcie%d: can't map registers\n", pt->n);
		return;
	}
	pcicfginit(pt);
}
