/*
 * 9space: the JH7110's clock and reset generators, once, for socvf.c,
 * vout.c and jh7110pin.c: sys, aon, stg and vout.  After NetBSD's
 * jh7110_clkc.c (BSD-2): a clock's register at 4*id (the device tree's
 * ids, dt-bindings starfive,jh7110-crg.h), its gate bit 31, a mux's
 * parent in bits 29:24, a divider in the low bits; resets as bits of
 * assert words (released at 0) and of status words (1 once released),
 * a bit an id from the first word on.  The vout block's offsets from
 * StarFive's documentation of DOM VOUT CRG (vout.c).
 *
 * All four are below 1 GB: vmap maps them directly (no lock, no
 * allocation), so these are safe before userinit and on exit's path
 * (socreset).
 *
 * No lock, as before these were gathered here: a clock's register is
 * its own (the gate, parent and divider of one clock), written by its
 * device's attach or, for the cpu's (0, 1) and pll0's users, by vfopp
 * (from socinit, then its kproc alone); the reset words are shared by
 * 32 resets each, but released only by the attaches, one after another
 * at boot, and by socreset on the way out.
 */
#include	"u.h"
#include	"../port/lib.h"
#include	"mem.h"
#include	"dat.h"
#include	"fns.h"
#include	"io.h"

enum {
	Clken		= 1u<<31,
};

static struct {
	uintptr	pa;
	ulong	size;		/* mapped: above every clock's and reset word's offset */
	int	assert;		/* the reset assert words' offset */
	int	status;		/* the reset status words' */
	char	*name;
	volatile u32int	*r;	/* volatile: device registers */
} crgs[] = {	/* in the order of Crgsys, Crgaon, Crgstg, Crgvout (io.h) */
	0x13020000,	0x1000,	0x2f8,	0x308,	"syscrg",	nil,
	0x17000000,	0x1000,	0x38,	0x3c,	"aoncrg",	nil,
	0x10230000,	0x1000,	0x74,	0x78,	"stgcrg",	nil,
	0x295C0000,	0x1000,	0x48,	0x4c,	"voutcrg",	nil,
};

static volatile u32int*
crg(int c)
{
	if(crgs[c].r == nil)
		crgs[c].r = vmap(crgs[c].pa, crgs[c].size);
	return crgs[c].r;
}

/* clock id's gate on */
void
jhclkon(int c, int id)
{
	volatile u32int *r;

	r = crg(c);
	r[id] |= Clken;
	coherence();
}

int
jhclkison(int c, int id)
{
	return (crg(c)[id] & Clken) != 0;
}

/* clock id's register: its gate, parent, divider */
u32int
jhclkget(int c, int id)
{
	return crg(c)[id];
}

/* the bits of mask in clock id's register to v */
void
jhclkset(int c, int id, u32int mask, u32int v)
{
	volatile u32int *r;

	r = crg(c);
	r[id] = (r[id] & ~mask) | (v & mask);
	coherence();
}

/* release reset id; -1 if its status word does not say so within 1ms */
int
jhrstoff(int c, int id)
{
	volatile u32int *r;
	int i;

	r = crg(c);
	r[crgs[c].assert/4 + id/32] &= ~(1u<<(id%32));
	coherence();
	for(i = 0; i < 1000 && (r[crgs[c].status/4 + id/32] & 1u<<(id%32)) == 0; i++)
		microdelay(1);
	if(i == 1000){
		if(!active.exiting)	/* not on exit's path (socreset) */
			print("jh7110: reset %d of %#p not released (its clock off?)\n", id, crgs[c].pa);
		return -1;
	}
	return 0;
}

/* whether reset id is released, by its status word */
int
jhrstisoff(int c, int id)
{
	return (crg(c)[crgs[c].status/4 + id/32] & 1u<<(id%32)) != 0;
}

/* whether reset id is asserted, by its assert word */
int
jhrstison(int c, int id)
{
	return (crg(c)[crgs[c].assert/4 + id/32] & 1u<<(id%32)) != 0;
}

/* the reset status word of reset id, for messages */
u32int
jhrststatus(int c, int id)
{
	return crg(c)[crgs[c].status/4 + id/32];
}

/* for register dumps: the block's address, and its word at byte offset off */
uintptr
jhcrgpa(int c)
{
	return crgs[c].pa;
}

u32int
jhcrgword(int c, int off)
{
	return crg(c)[off/4];
}
