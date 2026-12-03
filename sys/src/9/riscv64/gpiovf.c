/*
 * 9space: the VisionFive 2's gpio pins for #γ (../port/devpin.c,
 * gpio(3)): the JH7110's sys pin controller's 64 (jh7110pin.c), those
 * free of the board's devices (jhpinfree), driven, read, or an
 * interrupt by an edge or a level. The controller's interrupt is the
 * device tree's (soc.syspinirq): 91 on the board's u-boot's, where the
 * specification (from another device tree) says 86; without one in the
 * device tree no interrupt register is touched.  Order: the interrupts
 * masked and their latches cleared here, the handler in when event is
 * first opened (devpin.c), then the block on (vfon).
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
static schar trig[Npin];	/* its interrupt: Gpioedge, Gpiolevel; -1 none */
static uchar pol[Npin];		/* Gpiohigh, Gpiolow, Gpioboth */

static int
vfvalid(Gpioctlr*, int pin)
{
	return pin < Npin && (mine[pin] || jhpinfree(pin));
}

/* an input with an interrupt, masked until watched */
static int
vfintr(Gpioctlr*, int pin, int t, int p)
{
	if(!mine[pin] && !jhpinfree(pin))
		return -1;
	if(t == Gpiolevel && p == Gpioboth)
		return -1;
	jhpinmask(pin, 0);
	jhpinin(pin);
	/* jhpintrigger's polarity: 1 rising or high, 0 falling or low, 2 both */
	if(jhpintrigger(pin, t == Gpioedge, p == Gpioboth? 2: p == Gpiohigh) < 0)
		return -1;
	mine[pin] = 1;
	trig[pin] = t;
	pol[pin] = p;
	return 0;
}

static int
vfout(Gpioctlr*, int pin, int v)
{
	if(!mine[pin] && !jhpinfree(pin))
		return -1;
	jhpinmask(pin, 0);
	trig[pin] = -1;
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
	jhpinmask(pin, 0);
	trig[pin] = -1;
	jhpinin(pin);
	mine[pin] = 1;
	return 0;
}

/* not driven, as at the board's start */
static void
vfoff(Gpioctlr*, int pin)
{
	if(mine[pin]){
		jhpinmask(pin, 0);
		jhpinin(pin);
	}
	mine[pin] = 0;
	trig[pin] = -1;
}

static void
vfmask(Gpioctlr*, int pin, int on)
{
	if(mine[pin] && trig[pin] >= 0)
		jhpinmask(pin, on);
}

static void
vfpending(Gpioctlr*, uchar *pend)
{
	uvlong sts;
	int pin;

	sts = jhpinpending();
	for(pin = 0; pin < Npin; pin++)
		if(sts & 1ULL<<pin)
			pend[pin/8] |= 1<<pin%8;
}

static void
vfon(Gpioctlr*)
{
	jhpinintron();
}

static char*
vfstate(Gpioctlr*, char *s, char *e, int pin)
{
	static char *pols[] = { "high", "low", "both" };

	if(trig[pin] < 0)
		return seprint(s, e, "none none %d %#.8ux", jhpinget(pin), jhpinreg(pin));
	return seprint(s, e, "%s %s %d %#.8ux", trig[pin] == Gpiolevel? "level": "edge",
		pols[pol[pin]], jhpinget(pin), jhpinreg(pin));
}

static Gpioctlr vf = { "jh7110" };

void
gpiovflink(void)
{
	memset(trig, -1, sizeof trig);
	vf.npin = Npin;
	vf.irq = -1;
	vf.tbdf = BUSUNKNOWN;
	if(soc.syspinirq > 0){
		jhpinintrinit();
		vf.irq = soc.syspinirq;
		vf.on = vfon;
	}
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
