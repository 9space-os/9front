/*
 * 9space: the JH7110's sys pin controller (sys iomux and gpio, the
 * device tree's gpio@13040000), its 64 gpio pins: each pin's output
 * (a signal or a level) and output enable, the peripherals' inputs'
 * pins, the pads' settings and the pins' levels.  Used by socvf.c
 * (PCI Express's PERST#) and gpiovf.c (gpio(3)); the other drivers set
 * their pins here too once the clock, reset and pin driver comes
 * (visionfive2.md, step 4; vout.c's hdmi pins are still its own).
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
 *	0x0dc	the gpio interrupts' enable (FreeBSD clears it and the
 *	0x100	pins' enables at 0x100 and 0x104 at attach; their trigger
 *		registers are in none of the three)
 *	0x118	the pins' levels, a bit a pin (two words)
 *	0x120	pin n's pad at 0x120 + 4n: input enable bit 0, drive
 *		strength 2:1, pull up 3, pull down 4, slew 5, schmitt 6
 *
 * A pin is the user's (gpio(3)) only when nothing else has it: its
 * output a level and its output enable 0 or 1 (no peripheral's), no
 * peripheral's input on it, and not in soc.pinbusy, whatever its
 * registers say: the board's own lines (socvf.c), the device tree's pin
 * groups of this controller and the pins its gpios properties name
 * (bootargs.c: u-boot's uart0, the sd card and emmc, PCI Express,
 * hdmi, i2c, the board's restart).
 *
 * Checked against a specification of the controller written from the
 * reference drivers in a clean room (9space-3b's, outside the tree):
 * the same layout; clock 112 and reset 2 of syscrg; the board's lines.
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
	Gpioie		= 0x100/4,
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
jhpininit(uintptr crg, int clk, int assert, int status, int rst)
{
	volatile u32int *r;	/* volatile: device registers */

	r = vmap(crg, 0x400);	/* below 1 GB: no allocation */
	if(r[assert/4 + rst/32] & 1u<<(rst%32))
		rstoff(crg, assert, status, rst);
	if((r[clk] & 1u<<31) == 0)
		clkon(crg, clk);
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
	int i, j, x;

	if(pin < 0 || pin >= Npin || soc.pinbusy & 1ULL<<pin)
		return 0;
	pinregs();
	ilock(&pinlk);
	x = field(Doen, pin, Doenmask) > 1 || field(Dout, pin, Doutmask) > 1;
	/* the words of the inputs' selects (regs is u32int*: 0x80/4 to 0xdc/4), four a word */
	for(i = Gpi; !x && i < Gpiend; i++)
		for(j = 0; j < 4; j++)
			if((regs[i]>>8*j & Gpimask) == pin+2)
				x = 1;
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
