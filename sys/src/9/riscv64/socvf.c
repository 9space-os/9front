/*
 * StarFive VisionFive 2 (JH7110; the device tree jh7110.dtsi, GPL-2.0 OR MIT): harts 1-4
 * (U74, the CIP-1200 erratum as the FU740), hart 0 the S7 monitor core
 * with a machine context only; ram from 0x40000000 (the CONF's
 * #physdram). The console is uart0, DesignWare's 16550 with 32-bit
 * registers 4 apart on a 24MHz clock. OpenSBI and u-boot (the board's
 * flash) start the kernel (9vf.u, sys/src/boot/vf); sd card and emmc
 * through sddwmmc.c, the two ethernets etherdwmac.c.
 */
#include "u.h"
#include "../port/lib.h"
#include "../port/error.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "io.h"
#include "../port/i2c.h"

/* by position: new fields of Soc (dat.h) go only at its end */
Soc soc = {
	"starfive visionfive 2",
	0x0C000000, 137, 0, 2,	/* hart h (1-4)'s supervisor context 2h */
	0x10000000, 2, 4, 32, 0,	/* uart0: u-boot set its divisor */
	{ 0x16030000, 0x16040000 },	/* gmac0, gmac1 (DesignWare, etherdwmac.c) */
	{ 7, 78 },
	0,
	0, 0,			/* no sdhci */
	1,			/* CIP-1200 */
	1,			/* DesignWare uart */
	{ 0x16020000, 0x16010000 },	/* mmc1 the sd card slot, mmc0 emmc (dw_mmc) */
	{ 75, 74 },
	50000000,		/* their card clock (the device tree's assigned rate) */
	{ { 1500, 1500, 6 },	/* phy0, phy1: visionfive-2-v1.3b.dts */
	  { 300, 0, 2 } },
	{ 0 },			/* etherea: the device tree's */
	{ 0, 0 },		/* dwmmcfifo: the device tree's */
	0x13040000,		/* the sys pin controller (jh7110pin.c) */
	/*
	 * its board lines, never gpio(3)'s, whether or not the device tree
	 * names them (bootargs.c adds its pin groups and gpios): PCI Express's
	 * PERST# 26 and 28 and port 0's CLKREQ 27, the board's restart 35,
	 * the sd card's card detect 41, the emmc's reset 62
	 */
	1ULL<<26 | 1ULL<<27 | 1ULL<<28 | 1ULL<<35 | 1ULL<<41 | 1ULL<<62,
};


/*
 * the JH7110's clock and reset generators (syscrg, aoncrg), after
 * NetBSD's jh7110_clkc.c: a clock's register at 4*id, its gate bit 31
 * (the dividers and muxes stay as u-boot set them); resets as bits of
 * assert words (released at 0), syscrg's from 0x2f8, aoncrg's from
 * 0x38, and of status words (1 once released), syscrg's from 0x308,
 * aoncrg's at 0x3c. The ids are the device tree's (dt-bindings starfive,jh7110-crg.h).
 * Both blocks are below 1 GB: vmap maps them directly (no lock, no
 * allocation), so this is safe on exit's path too.
 */
enum {
	Syscrg		= 0x13020000,
	Sysrst		= 0x2f8,
	Sysrststat	= 0x308,
	Aoncrg		= 0x17000000,
	Aonrst		= 0x38,
	Aonrststat	= 0x3c,
	Clken		= 1u<<31,
	Clkmux		= 0x3F<<24,	/* a mux clock's parent */
};

void
clkon(uintptr crg, int id)
{
	volatile u32int *r;	/* volatile: device registers */

	r = vmap(crg, 0x400);
	r[id] |= Clken;
	coherence();
}

/* release reset id; -1 if its status word does not say so within 1ms */
int
rstoff(uintptr crg, int assert, int status, int id)
{
	volatile u32int *r;	/* volatile: device registers */
	int i;

	r = vmap(crg, 0x400);
	r[assert/4 + id/32] &= ~(1u<<(id%32));
	coherence();
	for(i = 0; i < 1000 && (r[status/4 + id/32] & 1u<<(id%32)) == 0; i++)
		microdelay(1);
	if(i == 1000){
		if(!active.exiting)	/* not on exit's path (socreset) */
			print("jh7110: reset %d of %#p not released (its clock off?)\n", id, crg);
		return -1;
	}
	return 0;
}

/*
 * the gmacs' clocks and resets (the device tree's ethernet nodes),
 * which u-boot turns off when it is done with its network: else the
 * whole register block reads 0. gmac0 is in the always-on domain.
 * The transmit clock's parent is rmii_rtx (parent 1 of the tx mux, not
 * gtxclk), for every speed: the board's device tree for v1.3b
 * (assigned-clock-parents, starfive,tx-use-rgmii-clk), which OpenBSD's
 * if_dwqe_fdt.c follows by setting no tx rate for the link's speed.
 * u-boot left gmac1 on gtxclk at its own 1000 Mbps: at 100 nothing went
 * out.
 */
/* a gmac's tx clock (id in crg) from rmii_rtx, its mux's parent 1 */
static void
txparent(uintptr crg, int id)
{
	volatile u32int *r;	/* volatile: device registers */

	r = vmap(crg, 0x400);
	r[id] = (r[id] & ~Clkmux) | 1<<24;
	coherence();
}

void
socetheron(int ctlrno)
{
	switch(ctlrno){
	case 0:
		clkon(Aoncrg, 2);	/* gmac0_ahb */
		clkon(Aoncrg, 3);	/* gmac0_axi */
		clkon(Aoncrg, 5);	/* gmac0_tx */
		clkon(Syscrg, 108);	/* gmac0_gtxclk */
		clkon(Syscrg, 109);	/* gmac0_ptp */
		clkon(Syscrg, 110);	/* gmac_phy */
		clkon(Syscrg, 111);	/* gmac0_gtxc */
		txparent(Aoncrg, 5);	/* gmac0_tx */
		rstoff(Aoncrg, Aonrst, Aonrststat, 0);	/* gmac0 axi */
		rstoff(Aoncrg, Aonrst, Aonrststat, 1);	/* gmac0 ahb */
		break;
	case 1:
		clkon(Syscrg, 97);	/* gmac1_ahb */
		clkon(Syscrg, 98);	/* gmac1_axi */
		clkon(Syscrg, 102);	/* gmac1_ptp */
		clkon(Syscrg, 105);	/* gmac1_tx */
		clkon(Syscrg, 107);	/* gmac1_gtxc */
		txparent(Syscrg, 105);	/* gmac1_tx */
		rstoff(Syscrg, Sysrst, Sysrststat, 66);	/* gmac1 axi */
		rstoff(Syscrg, Sysrst, Sysrststat, 67);	/* gmac1 ahb */
		break;
	}
}

/*
 * the sd card's and emmc's hosts (soc.dwmmc 0: sdio1, 1: sdio0, the
 * device tree's mmc nodes): their bus and card clocks, their reset
 */
void
socmmcon(int n)
{
	switch(n){
	case 0:
		clkon(Syscrg, 92);	/* sdio1_ahb */
		clkon(Syscrg, 94);	/* sdio1_sdcard */
		rstoff(Syscrg, Sysrst, Sysrststat, 65);	/* sdio1 ahb */
		break;
	case 1:
		clkon(Syscrg, 91);	/* sdio0_ahb */
		clkon(Syscrg, 93);	/* sdio0_sdcard */
		rstoff(Syscrg, Sysrst, Sysrststat, 64);	/* sdio0 ahb */
		break;
	}
}

/*
 * PCI Express (pcivf.c): its clocks, resets, the phy's tuning and PERST#.
 * The ids from dt-bindings starfive,jh7110-crg.h, stgcrg's reset words
 * from NetBSD's jh7110_clkc.c (assert 0x74, status the next word), the phy's two tuning words from
 * NetBSD's jh7110_pciephy.c and OpenBSD's stfpciephy.c, PERST#'s pins
 * from jh7110-common.dtsi (perst-gpios sysgpio 26 and 28, active low),
 * driven by jh7110pin.c.
 */
enum {
	Stgcrg		= 0x10230000,
	Stgrst		= 0x74,
	Stgrststat	= 0x78,
};

static uintptr pciephy[] = { 0x10210000, 0x10220000 };	/* pciephy0, pciephy1 (jh7110.dtsi) */
static int perstpin[] = { 26, 28 };

/* PERST# of port n: asserted is low */
void
socpcieperst(int n, int assert)
{
	jhpinout(perstpin[n], !assert);
}

/*
 * port n's clocks (the device tree's noc, tl, axi_mst0, apb), its six
 * resets, and the phy's tuning
 */
void
socpcieon(int n)
{
	volatile u32int *phy;	/* volatile: device registers */
	int i;

	clkon(Syscrg, 96);		/* noc_bus_stg_axi */
	clkon(Stgcrg, 10 + 3*n);	/* pcieN_tl */
	clkon(Stgcrg, 8 + 3*n);		/* pcieN_axi_mst0 */
	clkon(Stgcrg, 9 + 3*n);		/* pcieN_apb */
	for(i = 0; i < 6; i++)		/* mst0, slv0, slv, brg, core, apb */
		rstoff(Stgcrg, Stgrst, Stgrststat, 11 + 6*n + i);

	phy = vmap(pciephy[n], 0x1000);
	phy[0x28/4] = 0x91;		/* kvco level: fine tune */
	phy[0x80/4] = 0x0C;		/* kvco tune signals */
	coherence();
}

/*
 * the JH7110's true random number generator (the device tree's rng,
 * at 0x1600c000): its output for port/random.c's hwrandbuf, as pc's
 * rdrand (random.c mixes it into the seed and encrypts what is read).
 * After NetBSD's jh7110_trng.c (BSD-2-Clause, The NetBSD Foundation;
 * its registers from StarFive's JH7110 TRM): clocks sec_ahb and
 * sec_misc_ahb of the stg crg (15, 16), its reset 3 there; 256-bit
 * mode, a reseed from the ring oscillators, then 32 bytes per
 * randomize. Polled: the interrupt (30) is not used, each step is
 * microseconds.
 */
enum {
	Trng		= 0x1600C000,
	Trngctl		= 0x00/4,
	 Trngrandomize	= 1,
	 Trngreseed	= 2,
	Trngstat	= 0x04/4,
	 Trngseeded	= 1<<9,
	Trngmode	= 0x08/4,
	 Trngr256	= 1<<3,
	Trngien		= 0x10/4,
	Trngistat	= 0x14/4,
	 Trngseeddone	= 1<<1,
	 Trngrandrdy	= 1<<0,
	Trngdata	= 0x20/4,	/* 8 words */
};

static volatile u32int *trng;	/* volatile: device registers */
static Lock trnglk;

/* wait up to 10 ms for interrupt status bit; clear it */
static int
trngwait(u32int bit)
{
	int i;

	for(i = 0; i < 10000 && (trng[Trngistat] & bit) == 0; i++)
		microdelay(1);
	if((trng[Trngistat] & bit) == 0)
		return -1;
	trng[Trngistat] = bit;
	coherence();
	return 0;
}

static int
trngreseed(void)
{
	trng[Trngctl] = Trngreseed;
	coherence();
	return trngwait(Trngseeddone);
}

static void
trngbuf(void *p, ulong n)
{
	static int said;
	u32int w[8];
	uchar *b;
	int i, m;

	b = p;	/* random.c's reader's buffer, maybe a user page: filled outside the lock (it may fault) */
	while(n > 0){
		lock(&trnglk);
		if((trng[Trngstat] & Trngseeded) == 0 && trngreseed() < 0){
			unlock(&trnglk);
			break;
		}
		trng[Trngctl] = Trngrandomize;
		coherence();
		if(trngwait(Trngrandrdy) < 0){
			unlock(&trnglk);
			break;
		}
		for(i = 0; i < 8; i++)
			w[i] = trng[Trngdata+i];
		unlock(&trnglk);
		m = n < sizeof w ? n : sizeof w;
		memmove(b, w, m);
		b += m;
		n -= m;
	}
	memset(w, 0, sizeof w);
	if(n > 0 && hwrandbuf != nil && !said++)	/* random.c's chacha still covers the bytes not filled */
		print("jh7110: trng: no data\n");
}

static void
trnginit(void)
{
	u32int w[2];

	clkon(Syscrg, 96);	/* noc_bus_stg_axi: the stg domain's bus */
	clkon(Stgcrg, 15);	/* sec_ahb */
	clkon(Stgcrg, 16);	/* sec_misc_ahb */
	if(rstoff(Stgcrg, Stgrst, Stgrststat, 3) < 0)
		return;
	trng = vmap(Trng, 0x1000);
	trng[Trngien] = 0;
	trng[Trngistat] = ~0;
	trng[Trngmode] = Trngr256;
	coherence();
	if(trngreseed() < 0){
		print("jh7110: trng: no seed from its ring oscillators\n");
		return;
	}
	trngbuf(w, sizeof w);
	if(w[0] == 0 && w[1] == 0 || w[0] == ~0 && w[1] == ~0){
		print("jh7110: trng: its output looks stuck\n");
		return;
	}
	memset(w, 0, sizeof w);
	hwrandbuf = trngbuf;
	print("jh7110: trng seeded\n");
}

/*
 * the JH7110's temperature sensor (the device tree's sfctemp at
 * 0x120e0000) as #P/cputemp (arch(3): "reading±resolution" in degrees
 * Celsius). After NetBSD's jh71x0_temp.c (BSD-2-Clause, The NetBSD
 * Foundation): clocks temp_apb and temp_core (syscrg 129, 130), their
 * resets (123, 124); powered down, up in reset, reset released, run;
 * then the 12-bit reading in bits 16-27, in milli-degrees
 * dout*237500/4094 - 81100.
 */
enum {
	Tempsensor	= 0x120E0000,
	 Temprstn	= 1<<0,
	 Temppd		= 1<<1,
	 Temprun	= 1<<2,
};

static volatile u32int *tempsensor;	/* volatile: device registers */

/* the sensor's reading in milli-degrees */
static long
tempmc(void)
{
	return ((tempsensor[0] >> 16) & 0xFFF) * 237500L / 4094 - 81100;
}

static long
cputempread(Chan*, void *a, long n, vlong off)
{
	char buf[32];
	long t;

	t = tempmc();
	snprint(buf, sizeof buf, "%ld±1\n", (t + (t < 0 ? -500 : 500)) / 1000);
	return readstr(off, a, n, buf);
}

static void
tempinit(void)
{
	clkon(Syscrg, 129);	/* temp_apb */
	clkon(Syscrg, 130);	/* temp_core */
	if(rstoff(Syscrg, Sysrst, Sysrststat, 123) < 0
	|| rstoff(Syscrg, Sysrst, Sysrststat, 124) < 0)
		return;
	tempsensor = vmap(Tempsensor, 0x1000);
	tempsensor[0] = Temppd;
	coherence();
	microdelay(1);
	tempsensor[0] = 0;
	coherence();
	microdelay(60);
	tempsensor[0] = Temprstn;
	coherence();
	microdelay(1);
	tempsensor[0] = Temprstn | Temprun;
	coherence();
	addarchfile("cputemp", 0444, cputempread, nil);
}

/*
 * i2c5 (the device tree's i2c@12050000, DesignWare: ../pc/i2cdw.c) with
 * the board's pmic, an X-Powers AXP15060 at 0x36 (jh7110-common.dtsi):
 * its clock i2c5_apb (syscrg 143) on, its reset (81) released; u-boot
 * leaves the block at its reset values, the timings those of a faster
 * ic_clk, so slower than asked: standard mode, the device tree's
 * 100kHz. The pins are u-boot's (its spl reads the pmic). The bus is
 * i2c(3)'s i2c5, without devices: the pmic is the kernel's only (its
 * regulators by the device tree's values, no file for 0x36). Its
 * registers (NetBSD's axppmic.c, axp15060_ctrls): dcdc2, the cpu's
 * vdd_cpu, at 0x14 bits 6:0, 500mV + 10mV each up to 1200mV, then
 * 1220mV + 20mV each.
 */
static I2Cdev pmic;

/*
 * pmic register r, -1 on an error: through i2cbusio, which holds the
 * bus against i2c(3)'s users of i2c5 and the other callers here (vfopp's
 * kproc, pmctl) and spins for it before userinit (socinit runs without
 * up); i2cdw.c's io returns -1 rather than error()
 */
static int
pmicread(int r)
{
	uchar pkt[3];

	if(pmic.bus == nil)
		return -1;
	pkt[0] = pmic.addr<<1;
	pkt[1] = r;
	if(i2cbusio(&pmic, pkt, 2, 1) != 3)
		return -1;
	return pkt[2];
}

/* pmic register r <- v; -1 on an error */
static int
pmicwrite(int r, int v)
{
	uchar pkt[3];

	if(pmic.bus == nil)
		return -1;
	pkt[0] = pmic.addr<<1;
	pkt[1] = r;
	pkt[2] = v;
	if(i2cbusio(&pmic, pkt, 3, 0) != 3)
		return -1;
	return 0;
}

/*
 * #P/pmctl, 9front's interface for it (fshalt halts the file servers,
 * then scram writes "power off"): the pmic switches its outputs off and
 * the board stays off until its power comes back. The power-disable
 * bit (bit 7 of register 0x32: NetBSD's and OpenBSD's axppmic.c) set by
 * reading the register and writing it back, its other bits kept. From
 * cpu0 once the other harts have stopped (cpushutdown, as reboot does:
 * on cpu0 the clock does not exit, which would reset the board instead);
 * the bus is polled (i2cdw.c), no interrupt needed. Should the board
 * still run, a reset. Reading: the pmic's chip id (register 3).
 */
enum {
	Pmicid		= 0x03,
	Pmicpower	= 0x32,
	Pmicoff		= 1<<7,
};

static long
pmctlread(Chan*, void *a, long n, vlong off)
{
	char buf[48];
	int v;

	if((v = pmicread(Pmicid)) < 0)
		snprint(buf, sizeof buf, "pmic AXP15060: no answer\n");
	else
		snprint(buf, sizeof buf, "pmic AXP15060 id %#.2ux\n", v);
	return readstr(off, a, n, buf);
}

static long
pmctlwrite(Chan*, void *a, long n, vlong)
{
	Cmdbuf *cb;
	uchar pkt[3];
	int v;

	cb = parsecmd(a, n);
	if(cb->nf != 2 || strcmp(cb->f[0], "power") != 0 || strcmp(cb->f[1], "off") != 0){
		free(cb);
		error(Ebadctl);
	}
	free(cb);
	if((v = pmicread(Pmicpower)) < 0)
		error("pmic: no answer");
	while(m->machno != 0){
		procwired(up, 0);
		sched();
	}
	print("pmctl: power off\n");
	cpushutdown();
	/*
	 * the other harts are gone, maybe one in the middle of a transfer
	 * with the bus's qlock (vfopp's kproc): the bus's io itself, at
	 * splhi, as nothing else runs now. Should the qlock be held, the
	 * controller first set up anew by the bus's init (i2cdw.c's disables
	 * it, which ends what was left; its io with no packet does nothing),
	 * so that the write does not run into a half-finished transfer; once
	 * more so should the write fail.
	 */
	splhi();
	if(!canqlock(&pmic.bus->QLock))
		(*pmic.bus->init)(pmic.bus);
	pkt[0] = pmic.addr<<1;
	pkt[1] = Pmicpower;
	pkt[2] = v | Pmicoff;
	if((*pmic.bus->io)(&pmic, pkt, 3, 0) != 3){
		(*pmic.bus->init)(pmic.bus);
		(*pmic.bus->io)(&pmic, pkt, 3, 0);
	}
	delay(1000);
	print("pmctl: still on: reset\n");
	exit(0);
	return n;
}

/* a dcdc's millivolts from its register's value */
static int
dcdcmv(int v)
{
	v &= 0x7F;
	return v <= 70? 500 + 10*v: 1220 + 20*(v-71);
}

static void
i2c5init(void)
{
	int v;

	clkon(Syscrg, 143);
	if(rstoff(Syscrg, Sysrst, Sysrststat, 81) < 0)
		return;
	i2cdwinit("i2c5", 0x12050000, 0x10000, 50, 100000);
	if((pmic.bus = i2cbus("i2c5")) == nil)
		return;
	pmic.addr = 0x36;
	if((v = pmicread(0x14)) < 0){
		print("pmic: no answer\n");
		return;
	}
	print("pmic: vdd_cpu %d mV\n", dcdcmv(v));
	addarchfile("pmctl", 0664, pmctlread, pmctlwrite);
}

/*
 * *vfopp=1: the cpu's clock as the device tree's operating points have
 * it (Linux's jh7110.dtsi cpu_opp: 375, 500, 750 MHz at 0.8V, 1500 MHz
 * at 1.04V; jh7110-common.dtsi: pll0 1500 MHz, the points cpu_core ÷4
 * ÷3 ÷2 ÷1), from u-boot's pll0 at 1000 MHz, cpu_core ÷1. Step 1 of
 * three (the pmic's voltage and ÷1 to come): pll0 to 1500 MHz with
 * cpu_core ÷2, 750 MHz at u-boot's 0.9V. pll0 (FreeBSD's
 * jh7110_clk_pll.c, BSD-2: sys_syscon dacpd 0x18 bit 24, dsmpd bit 25,
 * fbdiv 0x1c, postdiv1 0x20 bits 29:28, prediv 0x24 bits 5:0; 1000 MHz
 * prediv 3, 1500 MHz prediv 2, fbdiv 125, postdiv1 1, dacpd dsmpd 1).
 * Every other clock on pll0 (Linux's clk-starfive-jh7110-sys.c: the
 * dividers below; perh_root may be on pll0 but u-boot puts it on pll2)
 * gets its divider ×1.5 first, so no clock is ever faster than it was;
 * cpu_root runs from the oscillator while pll0 changes (as Linux's
 * pll0 notifier does). Only from the state u-boot leaves, else nothing.
 */
static struct {
	int	id;	/* syscrg's */
	int	div;	/* u-boot's divider at pll0 1000 MHz */
} pll0users[] = {
	22,	20,	/* gclk0 (of pll0_div2) */
	72,	2,	/* wave511_vce */
	89,	10,	/* qspi_ref_src */
	95,	8,	/* usb_125m */
	99,	2,	/* gmac_src: gmac_phy, gmac0/1_ptp */
	100,	8,	/* gmac1_gtxclk */
	108,	8,	/* gmac0_gtxclk */
};

enum {
	Syssyscon	= 0x13030000,
	Clkdiv		= 0xFFFFFF,
};

/*
 * step 3: the operating points by load, from a kproc (once it can
 * watch; until then the cpu stays at 750 MHz): 1500 MHz at 1.04V when a
 * hart is busy (above half of the last second), 375 MHz (cpu_core ÷4)
 * at 0.8V when every hart has been mostly idle (below a fifth) for 3 s;
 * both points of the device tree's table. The voltage goes up before
 * the clock, the clock down before the voltage; a pmic write that does
 * not read back keeps the higher voltage (allowed at every point). At
 * 85C the slow point until below 75C, said on the console.
 */
enum {
	Vfast	= 54,	/* dcdc2: 500mV + 54 × 10mV = 1040mV, the 1500 MHz point */
	Vslow	= 30,	/* 800mV, the 375 to 750 MHz points */
};

static int cpumhz;		/* the measured clock (#P/cputype) */
static int measuremhz(void);

static void
coreclock(int div)
{
	volatile u32int *crg;	/* volatile: device registers */

	crg = vmap(Syscrg, 0x400);
	crg[1] = (crg[1] & ~Clkdiv) | div;
	coherence();
	cpumhz = measuremhz();
}

/* vdd_cpu to dcdc2 value v (bit 7 kept), read back after 10ms; -1 if not */
static int
setvdd(int v)
{
	int old;

	if((old = pmicread(0x14)) < 0)
		return -1;
	v |= old & 0x80;
	if(pmicwrite(0x14, v) < 0)
		return -1;
	tsleep(&up->sleep, return0, nil, 10);
	return pmicread(0x14) == v? 0: -1;
}

/* the busiest hart's busy percent over about the last second */
static int
busiest(void)
{
	Mach *mp;
	int i, b, max;

	max = 0;
	for(i = 0; i < conf.nmach; i++){
		mp = MACHP(i);
		if(mp == nil || mp->PMach.perf.period == 0)
			continue;
		b = 100 - (uvlong)mp->PMach.perf.avg_inidle*100/mp->PMach.perf.period;
		if(b > max)
			max = b;
	}
	return max;
}

/* the first change each way says the clock and the voltage read back */
static void
oppsay(int fast)
{
	static int said[2];
	int v;

	if(said[fast]++)
		return;
	v = pmicread(0x14);
	print("vfopp: %s: cpu clock %d MHz, vdd_cpu %d mV\n",
		fast? "busy": "idle", cpumhz, v < 0? -1: dcdcmv(v));
}

static void
oppproc(void*)
{
	long t;
	int fast, hot, quiet, busy;

	/*
	 * cpu_core ÷2 at 1.04V, step 1 and 2; should this first pmic write
	 * not read back, the cpu stays there (750 MHz at the boot voltage),
	 * never going to 375 MHz before it has been fast once
	 */
	fast = 0;
	if(setvdd(Vfast) == 0){
		coreclock(1);
		fast = 1;
	}
	print("vfopp: cpu clock %d MHz, by load from now\n", cpumhz);
	hot = quiet = 0;
	for(;;){
		tsleep(&up->sleep, return0, nil, 1000);
		t = tempsensor != nil? tempmc(): 0;
		if(!hot && t >= 85000){
			hot = 1;
			if(fast){
				coreclock(4);
				setvdd(Vslow);
				fast = 0;
			}
			print("vfopp: %ld.%ldC: cpu clock %d MHz\n", t/1000, t%1000/100, cpumhz);
			continue;
		}
		if(hot){
			if(t >= 75000)
				continue;
			hot = 0;
			print("vfopp: %ld.%ldC: the clock by load again\n", t/1000, t%1000/100);
		}
		busy = busiest();
		if(busy >= 50){
			quiet = 0;
			if(!fast && setvdd(Vfast) == 0){
				coreclock(1);
				fast = 1;
				oppsay(1);
			}
		}else if(busy < 20){
			if(fast && ++quiet >= 3){
				coreclock(4);
				setvdd(Vslow);
				fast = 0;
				quiet = 0;
				oppsay(0);
			}
		}else
			quiet = 0;
	}
}

static void
oppkprocs(void)
{
	kproc("vfopp", oppproc, nil);
}

/*
 * step 2: vdd_cpu (the pmic's dcdc2) from u-boot's 900mV to the 1500
 * MHz point's 1040mV (54: 500mV + 54 × 10mV; bit 7 kept as read), the
 * cpu still at 750 MHz (pll0 1500 ÷2): voltage before frequency. Read
 * back after 10ms; on a mismatch or an i2c error the old value again.
 */
static void
vddcpu(void)
{
	int old, v, rb;

	if((old = pmicread(0x14)) < 0){
		print("vfopp: no pmic: vdd_cpu left alone\n");
		return;
	}
	v = (old & 0x80) | 54;
	if(pmicwrite(0x14, v) == 0){
		microdelay(10000);
		if((rb = pmicread(0x14)) == v && dcdcmv(rb) == 1040){
			print("vfopp: vdd_cpu %d mV\n", dcdcmv(rb));
			addkprocinit(oppkprocs);	/* step 3, once the kproc can watch */
			return;
		}
	}else
		rb = -1;
	pmicwrite(0x14, old);
	microdelay(10000);
	print("vfopp: vdd_cpu read back %#ux, not %#ux: put back to %#ux, now %#ux\n",
		rb, v, old, pmicread(0x14));
}

static void
vfopp(void)
{
	volatile u32int *ss, *crg;	/* volatile: device registers */
	int i;

	ss = vmap(Syssyscon, 0x1000);
	crg = vmap(Syscrg, 0x400);
	if((ss[0x24/4] & 0x3F) != 3 || (ss[0x1C/4] & 0xFFF) != 125 || (ss[0x18/4]>>24 & 3) != 3
	|| (ss[0x20/4]>>28 & 3) != 0 || (crg[0] & Clkmux) != 1<<24 || (crg[1] & Clkdiv) != 1
	|| (crg[4] & Clkmux) != 1<<24){
		print("vfopp: clocks not as u-boot leaves them: left alone\n");
		return;
	}
	for(i = 0; i < nelem(pll0users); i++)
		if((crg[pll0users[i].id] & Clkdiv) != pll0users[i].div){
			print("vfopp: clock %d divides by %d, not %d: left alone\n",
				pll0users[i].id, crg[pll0users[i].id] & Clkdiv, pll0users[i].div);
			return;
		}
	crg[1] = (crg[1] & ~Clkdiv) | 2;	/* cpu_core ÷2: 500 MHz */
	for(i = 0; i < nelem(pll0users); i++)
		crg[pll0users[i].id] = (crg[pll0users[i].id] & ~Clkdiv) | pll0users[i].div*3/2;
	coherence();
	crg[0] &= ~Clkmux;			/* cpu_root: the oscillator */
	coherence();
	ss[0x24/4] = (ss[0x24/4] & ~0x3F) | 2;	/* pll0: 24 MHz × 125 / 2 */
	coherence();
	microdelay(1000);
	crg[0] = (crg[0] & ~Clkmux) | 1<<24;	/* cpu_root: pll0 */
	coherence();
	if((ss[0x24/4] & 0x3F) != 2 || (crg[0] & Clkmux) != 1<<24 || (crg[1] & Clkdiv) != 2){
		print("vfopp: pll0 %#ux cpu_root %#ux cpu_core %#ux after the change\n",
			ss[0x24/4], crg[0], crg[1]);
		return;
	}
	vddcpu();
}

/*
 * the cpu's clock, measured: its cycle counter over 10 ms of the time
 * csr (u-boot sets the clock; nothing here changes it), as #P/cputype
 * ("name MHz", as pc's)
 */
static long
cputyperead(Chan*, void *a, long n, vlong off)
{
	char buf[64];

	snprint(buf, sizeof buf, "U74 %d\n", cpumhz);
	return readstr(off, a, n, buf);
}

/* this hart's cycles over 10 ms of the time csr, at splhi: the same hart throughout */
static int
measuremhz(void)
{
	uvlong hz, t0, c0, c1;
	int s;

	s = splhi();
	fastticks(&hz);
	t0 = vcycles();
	c0 = cpucycles();
	while(vcycles() - t0 < hz/100)
		;
	c1 = cpucycles();
	splx(s);
	return (c1 - c0 + 5000) / 10000;
}

static void
cpuclock(void)
{
	cpumhz = measuremhz();
	print("cpu clock %d MHz\n", cpumhz);
	addarchfile("cputype", 0444, cputyperead, nil);
}

/*
 * the board's reset: the JH7110's watchdog, as sbi's system reset (OpenSBI
 * 1.2 of the board's flash) returns nothing and resets nothing. After
 * NetBSD's jh7110_wdt.c: its clocks wdt_apb and wdt_core (122, 123) on,
 * its resets (109, 110) released; unlocked, reset enabled, loaded,
 * started by its interrupt enable. It counts down from the load value
 * twice on the 24MHz oscillator before it resets: in ms milliseconds
 * (at most 357 s); a later call shortens it, never lengthens it.
 */
enum {
	Wdt		= 0x13070000,
	Wdtload		= 0x000/4,
	Wdtctl		= 0x008/4,
	 Wdtinten	= 1<<0,
	 Wdtresen	= 1<<1,
	Wdtintclr	= 0x00c/4,
	Wdtlock		= 0xc00/4,
	 Wdtunlock	= 0x1ACCE551,
};

static Lock wdtlk;
static uvlong wdtuntil;	/* the reset exit armed: its time, 0 none */
static volatile u32int *wdt;	/* volatile: device registers */

/* the watchdog's clocks on, its resets released, armed for ms; wdtlk held */
static void
wdtarm(int ms)
{
	clkon(Syscrg, 122);
	clkon(Syscrg, 123);
	rstoff(Syscrg, Sysrst, Sysrststat, 109);
	rstoff(Syscrg, Sysrst, Sysrststat, 110);
	wdt = vmap(Wdt, 0x1000);
	wdt[Wdtlock] = Wdtunlock;
	wdt[Wdtctl] = Wdtresen;
	wdt[Wdtintclr] = 1;
	wdt[Wdtload] = (uvlong)24000*ms/2;	/* counted down twice */
	wdt[Wdtctl] = Wdtresen | Wdtinten;
	wdt[Wdtlock] = 1;
	coherence();
}

void
socreset(int ms)
{
	uvlong now, hz, t;

	/* the harts exit together: one at a time, and never later than armed */
	now = fastticks(&hz);
	t = now + (uvlong)ms*hz/1000;
	lock(&wdtlk);
	if(wdtuntil == 0 || t < wdtuntil){
		wdtuntil = t;
		wdtarm(ms);
	}
	unlock(&wdtlk);
}

/*
 * *watchdog=seconds in plan9.ini: the watchdog runs from the boot on and
 * the clock kicks it each second (its interrupt clear starts the count
 * again): a kernel stuck at splhi or without its clock resets the board.
 * Not kicked once the machine exits: exit's socreset then decides.
 */
static void
wdtkick(void)
{
	if(active.exiting || !canlock(&wdtlk))
		return;
	if(wdtuntil == 0){
		wdt[Wdtlock] = Wdtunlock;
		wdt[Wdtintclr] = 1;
		wdt[Wdtlock] = 1;
		coherence();
	}
	unlock(&wdtlk);
}

void
socinit(void)
{
	char *p;
	int s;

	if((p = getconf("*watchdog")) != nil && (s = strtol(p, 0, 0)) > 0){
		if(s > 300)
			s = 300;	/* its count: 32 bits of 12MHz */
		lock(&wdtlk);
		wdtarm(s*1000);
		unlock(&wdtlk);
		addclock0link(wdtkick, 1000);
		print("watchdog: resets after %d s without the clock\n", s);
	}
	jhpininit(Syscrg, 112, Sysrst, Sysrststat, 2);	/* the sys pin controller's clock and reset */
	i2c5init();
	if(getconf("*vfopp") != nil)
		vfopp();
	trnginit();
	tempinit();
	cpuclock();
	voutinit();	/* *vout=: the display domain (vout.c), after the watchdog */
}
