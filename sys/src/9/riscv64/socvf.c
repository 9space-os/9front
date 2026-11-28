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
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "io.h"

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
};

/* no pci (yet): plic.c's intrenable sees no BusPCI devices */
void
pciintrenable(int, void (*)(Ureg*, void*), void*)
{
}

void
pciintrdisable(int, void (*)(Ureg*, void*), void*)
{
}

/*
 * the board's reset: the JH7110's watchdog, as sbi's system reset (OpenSBI
 * 1.2 of the board's flash) returns nothing and resets nothing. The
 * registers after NetBSD's jh7110_wdt.c and jh7110_clkc.c: syscrg's
 * gates wdt_apb and wdt_core (clocks 122, 123, bit 31), its resets 109
 * and 110 (assert word 3, bits 13 and 14) released; the watchdog
 * unlocked, reset enabled, loaded, started by its interrupt enable. It
 * counts down from the load value twice on the 24MHz oscillator before
 * it resets. Both blocks are below 1 GB: vmap maps them directly, safe
 * on exit's path.
 */
enum {
	Syscrg		= 0x13020000,
	Clkwdtapb	= 122*4,
	Clkwdtcore	= 123*4,
	Clken		= 1<<31,
	Rstassert3	= 0x2f8 + 3*4,
	Rstwdt		= 1<<13 | 1<<14,

	Wdt		= 0x13070000,
	Wdtload		= 0x000/4,
	Wdtctl		= 0x008/4,
	 Wdtinten	= 1<<0,
	 Wdtresen	= 1<<1,
	Wdtintclr	= 0x00c/4,
	Wdtlock		= 0xc00/4,
	 Wdtunlock	= 0x1ACCE551,
};

void
socreset(void)
{
	volatile u32int *crg, *wdt;	/* volatile: device registers */

	crg = vmap(Syscrg, 0x400);
	wdt = vmap(Wdt, 0x1000);
	if(crg == nil || wdt == nil)
		return;
	crg[Clkwdtapb/4] |= Clken;
	crg[Clkwdtcore/4] |= Clken;
	crg[Rstassert3/4] &= ~Rstwdt;
	coherence();
	wdt[Wdtlock] = Wdtunlock;
	wdt[Wdtctl] = Wdtresen;
	wdt[Wdtintclr] = 1;
	wdt[Wdtload] = 24000000/10;	/* twice: 0.2 s */
	wdt[Wdtctl] = Wdtresen | Wdtinten;
	wdt[Wdtlock] = 1;
	coherence();
}
