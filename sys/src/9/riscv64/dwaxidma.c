/*
 * 9space: the JH7110's DMA controller (Synopsys DesignWare AXI DMA, the
 * device tree's dma-controller@16050000), for the devices that have no
 * DMA of their own: a channel per user, from memory to a peripheral's
 * register, as a cyclic ring of periods (audiovf.c's PWM-DAC). From a
 * specification written in a clean room from the reference drivers
 * (9space-3b's, outside the tree); none of the BSDs has a driver.
 *
 *	base 0x16050000, interrupt 73 (one for all channels), 4 channels;
 *	common: 0x10 CFG (EN bit 0, INT_EN bit 1), 0x18 CHEN (bit c a
 *	channel's enable, bit c+8 its write enable);
 *	channel c at 0x100 + 0x100c: 0x20/0x24 CFG low/high (the CFG2
 *	layout), 0x28/0x2c LLP, 0x30 STATUS, 0x80 INTSTATUS_ENA,
 *	0x88 INTSTATUS, 0x90 INTSIGNAL_ENA, 0x98 INTCLEAR;
 *	its clocks stgcrg 27 and 28, its resets stgcrg 5 and 6.
 *
 * A ring is a circle of linked-list items, one per period, each marked
 * the transfer's last: the channel stops after each period and the
 * interrupt arms the next item again and restarts it (the reference's
 * way; a ring that does not stop is the other way, if this one leaves
 * gaps). Memory is coherent with the controller (no cache maintenance);
 * a fence goes before each enable. The controller's address width is
 * not in the specification: the ring and its items are kept below 4GB.
 */
#include	"u.h"
#include	"../port/lib.h"
#include	"mem.h"
#include	"dat.h"
#include	"fns.h"
#include	"io.h"
#include	"../port/error.h"

enum {
	Base		= 0x16050000,
	Size		= 0x10000,
	Irq		= 73,
	Nchan		= 4,

	Cfg		= 0x10/4,
	 Dmacen		= 1<<0,
	 Intren		= 1<<1,
	Chen		= 0x18/4,

	/* a channel's registers, from its base */
	Chcfglo		= 0x20/4,
	 Llsrc		= 3<<0,		/* multi-block type: linked list */
	 Lldst		= 3<<2,
	 Dstper		= 11,		/* destination's handshake */
	Chcfghi		= 0x24/4,
	 Memtoper	= 1<<0,		/* flow: memory to peripheral, the controller's */
	 Prio		= 15,
	Chllplo		= 0x28/4,
	Chllphi		= 0x2c/4,
	Chstatus	= 0x30/4,
	Chstatena	= 0x80/4,
	Chintstat	= 0x88/4,
	Chsigena	= 0x90/4,
	Chintclr	= 0x98/4,
	 Blockdone	= 1<<0,
	 Trfdone	= 1<<1,
	 Errors		= 0x7FE0 | 0x3F0000,	/* bits 5-14, 16-21 */
	 Suspended	= 1<<29,

	/* an item's control, low word */
	Dstfixed	= 1<<6,		/* source increments */
	Srcwidth	= 8,		/* 0 8 bit, 1 16, 2 32, 3 64 */
	Dstwidth	= 11,
	Srcmsize	= 14,		/* 1: 4 items a burst */
	Dstmsize	= 18,
	/* high word */
	Arlenen		= 1<<6,
	Arlen		= 7,
	Awlenen		= 1<<15,
	Awlen		= 16,
	Lllast		= 1<<30,
	Llvalid		= 1u<<31,

	Llsize		= 64,
	Maxitems	= 65536,	/* a block's items */
};

typedef struct Lli Lli;
struct Lli {
	u32int	sar[2];
	u32int	dar[2];
	u32int	ts[2];		/* items - 1 */
	u32int	llp[2];
	u32int	ctl[2];
	u32int	sstat;
	u32int	dstat;
	u32int	stat[2];
	u32int	rsvd[2];
};

struct Dmachan {
	int	n;		/* the channel */
	int	hs;		/* its peripheral's handshake */
	volatile u32int	*r;

	uchar	*buf;		/* the ring, below 4GB */
	ulong	len;
	ulong	period;
	int	nlli;
	Lli	*lli;		/* in memory: the controller clears valid in them, coherent; a fence before each enable */

	int	running;
	int	stuck;		/* did not stop: its memory never freed */
	int	pos;		/* the item it fetches next */
	void	(*done)(void*, int);
	void	*arg;
};

static struct {
	Lock;
	QLock	initlk;
	int	init;
	volatile u32int	*r;	/* volatile: device registers */
	Dmachan	*chan[Nchan];
} dma;

static void dmaintr(Ureg*, void*);

static void
chen(int n, int on)
{
	u32int v;

	v = dma.r[Chen];
	v |= 1<<(n+8);
	if(on)
		v |= 1<<n;
	else
		v &= ~(1<<n);
	coherence();
	dma.r[Chen] = v;
}

/*
 * once, on the first channel (not at boot: a system without a user
 * never touches the controller): resets released, clocks on, every
 * channel off, the interrupt in
 */
static int
dmainit(void)
{
	volatile u32int *c;
	int n;

	qlock(&dma.initlk);
	if(dma.init){
		qunlock(&dma.initlk);
		return dma.init > 0? 0: -1;
	}
	dma.init = -1;
	if(jhrstoff(Crgstg, 5) < 0 || jhrstoff(Crgstg, 6) < 0){
		qunlock(&dma.initlk);
		return -1;
	}
	jhclkon(Crgstg, 27);
	jhclkon(Crgstg, 28);
	dma.r = vmap(Base, Size);
	dma.r[Cfg] |= Dmacen;
	coherence();
	dma.r[Cfg] |= Intren;
	for(n = 0; n < Nchan; n++){
		c = dma.r + (0x100 + 0x100*n)/4;
		c[Chstatena] = 0;
		chen(n, 0);
	}
	intrenable(Irq, dmaintr, nil, BUSUNKNOWN, "dwaxidma");
	dma.init = 1;
	qunlock(&dma.initlk);
	return 0;
}

/*
 * a channel for the peripheral with handshake hs, and its ring: len
 * bytes in periods of period bytes, both multiples of 4; nil if none is
 * free or there is no memory below 4GB for it
 */
Dmachan*
dmaalloc(int hs, ulong len, ulong period)
{
	Dmachan *c;
	int n;

	if(period == 0 || period % 4 || len % period || period/4 > Maxitems)
		return nil;
	c = mallocz(sizeof *c, 1);
	if(c == nil)
		return nil;
	c->hs = hs;
	c->len = len;
	c->period = period;
	c->nlli = len / period;
	c->buf = mallocalign(len, BY2PG, 0, 0);
	c->lli = mallocalign(c->nlli * Llsize, Llsize, 0, 0);
	if(c->buf == nil || c->lli == nil
	|| PADDR(c->buf) + len > 1ULL<<32 || PADDR(c->lli) + c->nlli*Llsize > 1ULL<<32){
		print("dwaxidma: no memory below 4GB\n");
		goto bad;
	}
	memset(c->buf, 0, len);
	if(dmainit() < 0)
		goto bad;
	ilock(&dma);
	for(n = 0; n < Nchan; n++)
		if(dma.chan[n] == nil)
			break;
	if(n == Nchan){
		iunlock(&dma);
		goto bad;
	}
	c->n = n;
	c->r = dma.r + (0x100 + 0x100*n)/4;
	dma.chan[n] = c;
	iunlock(&dma);
	return c;
bad:
	free(c->buf);
	free(c->lli);
	free(c);
	return nil;
}

uchar*
dmabuf(Dmachan *c)
{
	return c->buf;
}

/*
 * the ring to the peripheral's register dst (dwidth bytes a write, 2 or
 * 4); done(arg, n) from the interrupt after each n periods, n -1 on an
 * error, after which the channel is stopped
 */
int
dmacyclic(Dmachan *c, uintptr dst, int dwidth, void (*done)(void*, int), void *arg)
{
	Lli *l;
	uintptr pa;
	int i, dw;

	dw = dwidth == 2? 1: 2;
	for(i = 0; i < c->nlli; i++){
		l = &c->lli[i];
		pa = PADDR(c->buf) + i*c->period;
		l->sar[0] = pa;
		l->sar[1] = pa>>32;
		l->dar[0] = dst;
		l->dar[1] = (uvlong)dst>>32;
		l->ts[0] = c->period/4 - 1;
		l->ts[1] = 0;
		pa = PADDR(&c->lli[(i+1) % c->nlli]);
		l->llp[0] = pa;
		l->llp[1] = pa>>32;
		l->ctl[0] = Dstfixed | 2<<Srcwidth | dw<<Dstwidth | 1<<Srcmsize | 1<<Dstmsize;
		l->ctl[1] = Arlenen | 15<<Arlen | Awlenen | 15<<Awlen | Lllast | Llvalid;
		l->sstat = l->dstat = 0;
		l->stat[0] = l->stat[1] = 0;
	}
	ilock(&dma);
	if(c->running || dma.r[Chen] & 1<<c->n){
		iunlock(&dma);
		return -1;
	}
	c->done = done;
	c->arg = arg;
	c->pos = 0;
	c->r[Chcfglo] = Llsrc | Lldst | c->hs<<Dstper;
	/*
	 * the destination's handshake hardware (bit 4 0); the source's bit
	 * (3) left 0 too: the specification names only the destination's,
	 * and memory, the source, has no handshake
	 */
	c->r[Chcfghi] = Memtoper | c->n<<Prio;
	pa = PADDR(&c->lli[0]);
	c->r[Chllplo] = pa;
	c->r[Chllphi] = pa>>32;
	c->r[Chsigena] = Trfdone | Errors;
	c->r[Chstatena] = Trfdone | Errors | Suspended;
	c->running = 1;
	chen(c->n, 1);
	iunlock(&dma);
	return 0;
}

/* the channel off; dma held */
static void
halt(Dmachan *c)
{
	int i;

	c->running = 0;
	chen(c->n, 0);
	for(i = 0; i < 50 && dma.r[Chen] & 1<<c->n; i++)
		microdelay(1000);
	if(i == 50){
		print("dwaxidma: channel %d does not stop\n", c->n);
		c->stuck = 1;
	}
	c->r[Chstatena] = 0;
	c->r[Chintclr] = ~0;
}

void
dmastop(Dmachan *c)
{
	if(c == nil)
		return;
	ilock(&dma);
	if(c->running)
		halt(c);
	iunlock(&dma);
}

void
dmafree(Dmachan *c)
{
	if(c == nil)
		return;
	dmastop(c);
	if(c->stuck)	/* it may still read them: channel, ring and items kept */
		return;
	ilock(&dma);
	dma.chan[c->n] = nil;
	iunlock(&dma);
	free(c->buf);
	free(c->lli);
	free(c);
}

static void
dmaintr(Ureg*, void*)
{
	Dmachan *c;
	uvlong llp;
	u32int sts;
	int n, i, k;

	ilock(&dma);
	dma.r[Cfg] &= ~Intren;
	for(n = 0; n < Nchan; n++){
		if((c = dma.chan[n]) == nil)
			continue;
		sts = c->r[Chintstat];
		if(sts == 0)
			continue;
		c->r[Chintclr] = sts;
		if(!c->running)
			continue;
		if(sts & Errors){
			print("dwaxidma: channel %d error %#ux status %#ux\n", n, sts, c->r[Chstatus]);
			halt(c);
			if(c->done != nil)
				c->done(c->arg, -1);
			continue;
		}
		if((sts & Trfdone) == 0)
			continue;
		/* the item it fetches next, armed again; the periods since */
		llp = (uvlong)c->r[Chllphi]<<32 | c->r[Chllplo];
		i = (llp - PADDR(&c->lli[0])) / Llsize;
		if(llp < PADDR(&c->lli[0]) || i >= c->nlli){
			print("dwaxidma: channel %d: llp %#llux not in its ring\n", n, llp);
			halt(c);
			if(c->done != nil)
				c->done(c->arg, -1);
			continue;
		}
		c->lli[i].ctl[1] |= Llvalid;
		k = (i - c->pos + c->nlli) % c->nlli;
		if(k == 0)
			k = c->nlli;
		c->pos = i;
		if(dma.r[Chen] & 1<<n)	/* still on: no restart */
			print("dwaxidma: channel %d still on after its block\n", n);
		else
			chen(n, 1);
		if(c->done != nil)
			c->done(c->arg, k);
	}
	dma.r[Cfg] |= Intren;
	iunlock(&dma);
}

/* the channel's state, for a device's status file */
char*
dmadump(Dmachan *c, char *s, char *e)
{
	if(c == nil || !dma.init)
		return s;
	return seprint(s, e, "dma ch %d run %d pos %d chen %#ux cfg %#.8ux %#.8ux llp %#.8ux status %#.8ux int %#.8ux\n",
		c->n, c->running, c->pos, dma.r[Chen], c->r[Chcfglo], c->r[Chcfghi],
		c->r[Chllplo], c->r[Chstatus], c->r[Chintstat]);
}
