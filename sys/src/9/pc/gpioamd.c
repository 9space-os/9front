/*
 * 9space: AMD's GPIO controller (AMDI0030, AMD0030, the FCH's) for #γ
 * (../port/devpin.c, gpio(3)), found in ACPI at boot (archacpi.c:
 * enumgpio calls amdgpioinit), 184 pins, the registers and the interrupt
 * as OpenBSD's amdgpio drives them (sys/dev/acpi/amdgpio.c,v 1.12):
 *
 * Copyright (c) 2016 Mark Kettenis
 * Copyright (c) 2019 James Hastings
 *
 * Permission to use, copy, modify, and distribute this software for any
 * purpose with or without fee is hereby granted, provided that the above
 * copyright notice and this permission notice appear in all copies.
 *
 * THE SOFTWARE IS PROVIDED "AS IS" AND THE AUTHOR DISCLAIMS ALL WARRANTIES
 * WITH REGARD TO THIS SOFTWARE INCLUDING ALL IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS. IN NO EVENT SHALL THE AUTHOR BE LIABLE FOR
 * ANY SPECIAL, DIRECT, INDIRECT, OR CONSEQUENTIAL DAMAGES OR ANY DAMAGES
 * WHATSOEVER RESULTING FROM LOSS OF USE, DATA OR PROFITS, WHETHER IN AN
 * ACTION OF CONTRACT, NEGLIGENCE OR OTHER TORTIOUS ACTION, ARISING OUT OF
 * OR IN CONNECTION WITH THE USE OR PERFORMANCE OF THIS SOFTWARE.
 */
#include	"u.h"
#include	"../port/lib.h"
#include	"mem.h"
#include	"dat.h"
#include	"fns.h"
#include	"io.h"
#include	"../port/error.h"
#include	"../port/gpio.h"

enum {
	/* a pin's register, at pin*4 */
	ConfLevel	= 1<<8,
	ConfActlo	= 1<<9,
	ConfActboth	= 1<<10,
	ConfPolmask	= 3<<9,
	ConfIntEn	= 1<<11,
	ConfIntMask	= 1<<12,
	ConfRxstate	= 1<<16,
	ConfTxstate	= 1<<22,
	ConfTxstateEn	= 1<<23,
	ConfIntSts	= 1<<28,

	IrqMaster	= 0xfc,		/* pin 63's place */
	IrqMasterEoi	= 1<<29,
	IrqSts		= 0x2f8,	/* a bit for four pins, 46 of them */
	IrqBits		= 46,

	Npins		= 184,
};

static volatile u32int	*regs;	/* GCC port: volatile, device registers */

static u32int
rd(int pin)
{
	return regs[pin];
}

static void
wr(int pin, u32int v)
{
	regs[pin] = v;
}

static int
amdvalid(Gpioctlr*, int pin)
{
	return pin != IrqMaster/4;
}

static void
amdmask(Gpioctlr*, int pin, int on)
{
	u32int v;

	v = rd(pin);
	if(on)
		v |= ConfIntEn|ConfIntMask;
	else
		v &= ~(ConfIntEn|ConfIntMask);
	wr(pin, v);
}

/* as amdgpio_intr_establish; masked until acked */
static int
amdintr(Gpioctlr*, int pin, int trig, int pol)
{
	u32int v;

	v = rd(pin);
	v &= ~(ConfPolmask|ConfLevel|ConfTxstateEn|ConfIntEn|ConfIntMask);
	if(trig == Gpiolevel)
		v |= ConfLevel;
	if(pol == Gpiolow)
		v |= ConfActlo;
	else if(pol == Gpioboth)
		v |= ConfActboth;
	wr(pin, v | ConfIntSts);	/* a status of before cleared */
	return 0;
}

static int
amdout(Gpioctlr*, int pin, int on)
{
	u32int v;

	v = rd(pin) | ConfTxstateEn;
	if(on)
		v |= ConfTxstate;
	else
		v &= ~ConfTxstate;
	wr(pin, v);
	return 0;
}

static void
amdoff(Gpioctlr*, int pin)
{
	wr(pin, rd(pin) & ~(ConfIntEn|ConfIntMask|ConfTxstateEn));
}

static void
amdpending(Gpioctlr*, uchar *pend)
{
	uvlong sts;
	u32int v;
	int i, j, pin;

	sts = (uvlong)regs[(IrqSts+4)/4] << 32 | regs[IrqSts/4];
	for(i = 0; i < IrqBits; i++){
		if((sts & 1ULL<<i) == 0)
			continue;
		for(j = 0; j < 4; j++){
			pin = i*4 + j;
			if(pin >= Npins || pin == IrqMaster/4)
				continue;
			v = rd(pin);
			if((v & ConfIntSts) == 0)
				continue;
			/* masked until a reader acks it, the status cleared */
			pend[pin/8] |= 1<<pin%8;
			wr(pin, v & ~(ConfIntEn|ConfIntMask));
		}
	}
	v = regs[IrqMaster/4];
	regs[IrqMaster/4] = v | IrqMasterEoi;
}

static char*
amdstate(Gpioctlr*, char *s, char *e, int pin)
{
	u32int v;

	v = rd(pin);
	return seprint(s, e, "%s %s %d %#.8ux",
		v & ConfLevel ? "level" : "edge",
		(v & ConfPolmask) == ConfActboth ? "both" : v & ConfActlo ? "low" : "high",
		(v & ConfRxstate) != 0, v);
}

static Gpioctlr amd = { "amd" };

/* called by archacpi.c for AMDI0030 at boot: its registers and interrupt */
void
amdgpioinit(uvlong pa, ulong len, int irq)
{
	if(regs != nil || len < Npins*4)
		return;
	if((regs = vmap(pa, len)) == nil){
		print("gpio: can't map %#llux\n", pa);
		return;
	}
	amd.npin = Npins;
	amd.irq = irq;
	amd.tbdf = BUSUNKNOWN;
	amd.valid = amdvalid;
	amd.intr = amdintr;
	amd.out = amdout;
	amd.off = amdoff;
	amd.mask = amdmask;
	amd.pending = amdpending;
	amd.state = amdstate;
	addgpioctlr(&amd);
	print("gpio: amd %#llux irq %d, %d pins\n", pa, irq, Npins);
}
