/*
 * 9space: the JH7110's sys pin controller (sys iomux and gpio, the
 * device tree's gpio@13040000), its 64 gpio pins: each pin's output
 * (a signal or a level) and output enable, the peripherals' inputs'
 * pins, the pads' settings and the pins' levels.  Used by socvf.c
 * (PCI Express's PERST#), gpiovf.c (gpio(3)) and vout.c (the hdmi
 * pins, jhpinmux); the clocks and resets are jh7110crg.c's.
 *
 * The layout as FreeBSD's sys/riscv/starfive/jh7110_gpio.c (BSD-2,
 * Copyright (c) 2023 Jari Sihvola, 2025-2026 The FreeBSD Foundation),
 * OpenBSD's sys/arch/riscv64/dev/stfpinctrl.c (ISC, Copyright (c) 2022
 * Mark Kettenis) and NetBSD's sys/arch/riscv/starfive/jh7110_pinctrl.c
 * (BSD-2, The NetBSD Foundation) have it, written here by hand:
 *	0x000	output enable, a byte a pin (6 bits): 0 driven, 1 not,
 *		else a peripheral's enable signal
 *	0x040	output, a byte a pin (7 bits): 0 low, 1 high, else a
 *		peripheral's signal
 *	0x080	the peripherals' inputs, a byte each (7 bits): the pin
 *		+ 2 (0 and 1 the levels), up to 0x0dc
 *	0x0dc	the gpio interrupts' enable, bit 0
 *	0x0e0	a bit a pin, two words each (pins 0-31, 32-63): edge (1) or
 *		level (0); 0x0e8 the edge latches' clear (on the bit's 0 to
 *		1); 0x0f0 both edges; 0x0f8 the polarity (rising or low: 1);
 *		0x100 enabled; 0x108 raw status; 0x110 enabled status
 *	0x118	the pins' levels, a bit a pin (two words)
 *	0x120	pin n's pad at 0x120 + 4n: input enable bit 0, drive
 *		strength 2:1, pull up 3, pull down 4, slew 5, schmitt 6
 *
 * A pin is the user's (gpio(3)) only when nothing drives it: not in
 * soc.pinbusy, whatever its registers say (the board's own lines,
 * socvf.c; the device tree's pin groups of this controller and the pins
 * its gpios properties name, bootargs.c: u-boot's uart0, the sd card
 * and emmc, PCI Express, hdmi, i2c, the board's restart; audiovf.c's
 * pins), its output enable not a peripheral's, and when driven (enable
 * 0) its output a level, not a peripheral's signal. The crossbar's
 * state after reset routes peripherals' signals to most pins (the
 * header's among them: GPIO60 output 94, enable 1, two inputs taken
 * from it, seen on the board): a pin not driven whose output select or
 * inputs name a peripheral that the device tree does not use is free.
 *
 * Checked against a specification of the controller written from the
 * reference drivers in a clean room (9space-3b's, outside the tree):
 * the same layout; clock 112 and reset 2 of syscrg; the board's lines.
 * The interrupts' registers, their trigger table and acknowledge are
 * that specification's alone (none of the BSD drivers has them).
 */
#include	"u.h"
#include	"../port/lib.h"
#include	"mem.h"
#include	"dat.h"
#include	"fns.h"
#include	"io.h"

enum {
	Npin		= 64,

	Doen		= 0x000/4,
	Dout		= 0x040/4,
	Gpi		= 0x080/4,
	Gpiend		= 0x0dc/4,
	Gpioen		= 0x0dc/4,
	Gpiois		= 0x0e0/4,	/* edge 1, level 0 */
	Gpioic		= 0x0e8/4,	/* edge latch clear */
	Gpioibe		= 0x0f0/4,	/* both edges */
	Gpioiev		= 0x0f8/4,	/* edge: rising 1; level: low 1 */
	Gpioie		= 0x100/4,	/* enabled */
	Gpiomis		= 0x110/4,	/* enabled status */
	Gpioin		= 0x118/4,
	Pad		= 0x120/4,
	 Padie		= 1<<0,
	 Padpu		= 1<<3,
	 Padpd		= 1<<4,
	 Padsmt		= 1<<6,

	Doenmask	= 0x3F,
	Doutmask	= 0x7F,
	Gpimask		= 0x7F,
};

static volatile u32int *regs;	/* volatile: device registers */
static Lock pinlk;

static volatile u32int*
pinregs(void)
{
	if(regs == nil)
		regs = vmap(soc.syspin, 0x1000);	/* below 1 GB: no allocation */
	return regs;
}

/*
 * from socinit: the controller's reset released, then its clock on
 * (crg's clock clk, its reset rst: the device tree's 112 and 2), read
 * first and written only when not so already (u-boot leaves both so).
 * Never asserted: a reset would undo u-boot's pin setup, the console's
 * pins among it.
 */
void
jhpininit(int crg, int clk, int rst)
{
	if(jhrstison(crg, rst))
		jhrstoff(crg, rst);
	if(!jhclkison(crg, clk))
		jhclkon(crg, clk);
	pinregs();
}

static int
field(int base, int pin, int mask)
{
	return regs[base + pin/4] >> 8*(pin%4) & mask;
}

static void
setfield(int base, int pin, int mask, int v)
{
	int s;

	s = 8*(pin%4);
	regs[base + pin/4] = (regs[base + pin/4] & ~(mask<<s)) | (v & mask)<<s;
}

/* whether pin is free for gpio(3) (see above) */
int
jhpinfree(int pin)
{
	int oe, x;

	if(pin < 0 || pin >= Npin || soc.pinbusy & 1ULL<<pin)
		return 0;
	pinregs();
	ilock(&pinlk);
	oe = field(Doen, pin, Doenmask);
	x = oe > 1 || oe == 0 && field(Dout, pin, Doutmask) > 1;
	iunlock(&pinlk);
	return !x;
}

/* drive pin low or high (its pad as it is) */
void
jhpinout(int pin, int v)
{
	if(pin < 0 || pin >= Npin)
		return;
	pinregs();
	ilock(&pinlk);
	setfield(Dout, pin, Doutmask, v != 0);
	setfield(Doen, pin, Doenmask, 0);
	coherence();
	iunlock(&pinlk);
}

/*
 * pin's pad: its input (the level readable, a driven pin's too) on or
 * off, no pull up or down and no schmitt trigger when on
 */
void
jhpinpadin(int pin, int on)
{
	if(pin < 0 || pin >= Npin)
		return;
	pinregs();
	ilock(&pinlk);
	if(on)	/* as FreeBSD's output: no bias, no schmitt; the input kept */
		regs[Pad + pin] = (regs[Pad + pin] & ~(Padpu|Padpd|Padsmt)) | Padie;
	else
		regs[Pad + pin] &= ~Padie;
	coherence();
	iunlock(&pinlk);
}

/* pin as an input: not driven, its pad's input and schmitt trigger on */
void
jhpinin(int pin)
{
	if(pin < 0 || pin >= Npin)
		return;
	pinregs();
	ilock(&pinlk);
	regs[Pad + pin] |= Padie|Padsmt;
	setfield(Doen, pin, Doenmask, 1);
	coherence();
	iunlock(&pinlk);
}

/* pin's level */
int
jhpinget(int pin)
{
	if(pin < 0 || pin >= Npin)
		return 0;
	pinregs();
	return regs[Gpioin + pin/32] >> pin%32 & 1;
}

/* pin's registers for gpio(3)'s ctl: its pad, output enable << 8, output << 16 */
u32int
jhpinreg(int pin)
{
	u32int v;

	if(pin < 0 || pin >= Npin)
		return 0;
	pinregs();
	ilock(&pinlk);
	v = regs[Pad + pin] & 0xFF;
	v |= field(Doen, pin, Doenmask) << 8;
	v |= field(Dout, pin, Doutmask) << 16;
	iunlock(&pinlk);
	return v;
}

/* pin's bit in a pair of interrupt registers; pinlk held */
static void
setbit(int base, int pin, int on)
{
	if(on)
		regs[base + pin/32] |= 1u<<(pin%32);
	else
		regs[base + pin/32] &= ~(1u<<(pin%32));
}

/* the edge latch of pin cleared: the bit to 0, then to 1; pinlk held */
static void
ack(int pin)
{
	setbit(Gpioic, pin, 0);
	setbit(Gpioic, pin, 1);
}

/*
 * the interrupts: all masked, the edge latches cleared. The
 * specification's initialisation writes the clear registers all ones
 * only; here 0 first, as the clear acts on a bit's change from 0 to 1
 * (the acknowledge's sequence), which ones already there would not
 * make. The block itself goes on later, once the interrupt's handler is
 * in (jhpinintron).
 */
void
jhpinintrinit(void)
{
	pinregs();
	ilock(&pinlk);
	regs[Gpioie] = 0;
	regs[Gpioie+1] = 0;
	regs[Gpioic] = 0;
	regs[Gpioic+1] = 0;
	regs[Gpioic] = ~0;
	regs[Gpioic+1] = ~0;
	coherence();
	iunlock(&pinlk);
}

/* the interrupt block on (its pins' interrupts stay masked until jhpinmask) */
void
jhpinintron(void)
{
	pinregs();
	ilock(&pinlk);
	regs[Gpioen] = 1;
	coherence();
	iunlock(&pinlk);
}

/*
 * pin's interrupt: an edge (edge 1) rising, falling or both (pol 1, 0,
 * 2), or a level (edge 0) high or low (pol 1, 0); left masked, its
 * latch cleared. -1 for a level both ways.
 */
int
jhpintrigger(int pin, int edge, int pol)
{
	if(pin < 0 || pin >= Npin || !edge && pol == 2)
		return -1;
	pinregs();
	ilock(&pinlk);
	setbit(Gpioie, pin, 0);
	setbit(Gpiois, pin, edge);
	setbit(Gpioibe, pin, edge && pol == 2);
	setbit(Gpioiev, pin, edge? pol == 1: pol == 0);
	ack(pin);
	coherence();
	iunlock(&pinlk);
	return 0;
}

/* pin's interrupt enabled or masked */
void
jhpinmask(int pin, int on)
{
	if(pin < 0 || pin >= Npin)
		return;
	pinregs();
	ilock(&pinlk);
	setbit(Gpioie, pin, on);
	coherence();
	iunlock(&pinlk);
}

/*
 * from the interrupt: the pins whose interrupt came (enabled status),
 * each masked and its latch cleared
 */
uvlong
jhpinpending(void)
{
	uvlong sts;
	int pin;

	pinregs();
	ilock(&pinlk);
	sts = (uvlong)regs[Gpiomis+1] << 32 | regs[Gpiomis];
	for(pin = 0; pin < Npin; pin++)
		if(sts & 1ULL<<pin){
			setbit(Gpioie, pin, 0);
			ack(pin);
		}
	coherence();
	iunlock(&pinlk);
	return sts;
}

/*
 * pin's output select, output-enable select and pad (the bits of padmask
 * to pad), and when sig >= 0 the peripheral's input sig from it, in that
 * order; -1 if they do not read back so
 */
int
jhpinmux(int pin, int dout, int doen, int padmask, int pad, int sig)
{
	int r;

	if(pin < 0 || pin >= Npin)
		return -1;
	pinregs();
	ilock(&pinlk);
	setfield(Dout, pin, Doutmask, dout);
	setfield(Doen, pin, Doenmask, doen);
	regs[Pad + pin] = (regs[Pad + pin] & ~padmask) | pad;
	if(sig >= 0)
		setfield(Gpi, sig, Gpimask, pin+2);
	coherence();
	r = field(Dout, pin, Doutmask) == dout && field(Doen, pin, Doenmask) == doen
		&& (regs[Pad + pin] & padmask) == pad
		&& (sig < 0 || field(Gpi, sig, Gpimask) == pin+2)? 0: -1;
	iunlock(&pinlk);
	return r;
}

/* for register dumps: the controller's address, and its word at byte offset off */
uintptr
jhpinpa(void)
{
	return soc.syspin;
}

u32int
jhpinword(int off)
{
	return pinregs()[off/4];
}
