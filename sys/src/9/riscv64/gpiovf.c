/*
 * 9space: the VisionFive 2's gpio pins for #γ (../port/devpin.c,
 * gpio(3)): the JH7110's sys pin controller's 64 (jh7110pin.c), those
 * free of the board's devices (jhpinfree), driven or read.  No
 * interrupts: their trigger registers are in none of the BSD drivers
 * the controller's layout is taken from.
 */
#include	"u.h"
#include	"../port/lib.h"
#include	"mem.h"
#include	"dat.h"
#include	"fns.h"
#include	"io.h"
#include	"../port/gpio.h"

enum {
	Npin	= 64,
};

static uchar mine[Npin];	/* set up by gpio(3) */

static int
vfvalid(Gpioctlr*, int pin)
{
	return pin < Npin && (mine[pin] || jhpinfree(pin));
}

static int
vfintr(Gpioctlr*, int, int, int)
{
	return -1;
}

static int
vfout(Gpioctlr*, int pin, int v)
{
	if(!mine[pin] && !jhpinfree(pin))
		return -1;
	jhpinout(pin, v);
	jhpinpadin(pin, 1);	/* its level in ctl's line */
	mine[pin] = 1;
	return 0;
}

static int
vfin(Gpioctlr*, int pin)
{
	if(!mine[pin] && !jhpinfree(pin))
		return -1;
	jhpinin(pin);
	mine[pin] = 1;
	return 0;
}

/* not driven, as at the board's start */
static void
vfoff(Gpioctlr*, int pin)
{
	if(mine[pin])
		jhpinin(pin);
	mine[pin] = 0;
}

static void
vfmask(Gpioctlr*, int, int)
{
}

static void
vfpending(Gpioctlr*, uchar*)
{
}

static char*
vfstate(Gpioctlr*, char *s, char *e, int pin)
{
	return seprint(s, e, "none none %d %#.8ux", jhpinget(pin), jhpinreg(pin));
}

static Gpioctlr vf = { "jh7110" };

void
gpiovflink(void)
{
	vf.npin = Npin;
	vf.irq = -1;
	vf.valid = vfvalid;
	vf.intr = vfintr;
	vf.out = vfout;
	vf.in = vfin;
	vf.off = vfoff;
	vf.mask = vfmask;
	vf.pending = vfpending;
	vf.state = vfstate;
	addgpioctlr(&vf);
}
