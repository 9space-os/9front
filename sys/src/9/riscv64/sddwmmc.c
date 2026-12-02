/*
 * DesignWare mobile storage host (dw_mmc, "synopsys dwc sdio"):
 * the VisionFive 2's sd card slot and emmc socket (JH7110 mmc1, mmc0).
 * The controllers where the machine has them (soc.dwmmc, soc.dwmmcirq,
 * the card clock soc.dwmmcclk; plan9.ini *dwmmcclk= overrides); the
 * registers as in Geoff Collyer's sddwc.c (9k), which did not get
 * past CMD8: the first command must send the 80 initialisation
 * clocks (Sendinit). Programmed i/o: the interrupt moves the data
 * through the fifo; or, with *dwmmcdma= (r: reads, rw: reads and
 * writes), the internal dma (idmac) after OpenBSD's dwmmc.c
 * (ISC, Mark Kettenis): a ring of descriptors, 4KB each, 64-bit
 * descriptors where the host has them (Hcon bit 27; not the
 * JH7110's: its hcon 0xc43cc1), else below 4GB: a buffer above it, or
 * not 8-byte aligned, is copied through a bounce buffer below 4GB.
 * Only whole 512-byte blocks go by dma (the small reads, scr and
 * switch, stay in the fifo). With dma the card runs at high speed's
 * 50MHz (programmed i/o: 25MHz, see dwmmcbus). The dma is coherent
 * (dmaflush).
 * No card detect (the board's is a gpio): a card is assumed.
 */
#include "u.h"
#include "../port/lib.h"
#include "../port/error.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "io.h"
#include "../port/sd.h"

enum {					/* registers, by u32int index */
	Ctrl	= 0x00/4,
	Pwren	= 0x04/4,
	Clkdiv	= 0x08/4,
	Clksrc	= 0x0C/4,
	Clkena	= 0x10/4,
	Tmout	= 0x14/4,
	Ctype	= 0x18/4,
	Blksiz	= 0x1C/4,
	Bytcnt	= 0x20/4,
	Intmask	= 0x24/4,
	Cmdarg	= 0x28/4,
	Cmd	= 0x2C/4,
	Resp0	= 0x30/4,
	Resp1	= 0x34/4,
	Resp2	= 0x38/4,
	Resp3	= 0x3C/4,
	Mintsts	= 0x40/4,
	Rintsts	= 0x44/4,
	Status	= 0x48/4,
	Fifoth	= 0x4C/4,
	Verid	= 0x6C/4,
	Hcon	= 0x70/4,
	Uhsreg	= 0x74/4,
	Rstn	= 0x78/4,
	Bmod	= 0x80/4,
	Pldmnd	= 0x84/4,
	Dbaddr	= 0x88/4,	/* 64-bit idmac: low, high (0x8C) */
	Idsts32	= 0x8C/4,
	Idsts64	= 0x90/4,
	Idinten64 = 0x94/4,
	Idinten32 = 0x90/4,
};

enum {
	/* Ctrl */
	Reset		= 1<<0,
	Fiforeset	= 1<<1,
	Dmareset	= 1<<2,
	Intenable	= 1<<4,
	Dmaenable	= 1<<5,
	Idmacenable	= 1<<25,

	/* Cmd */
	Start		= 1<<31,
	Holdreg		= 1<<29,
	Updclk		= 1<<21,
	Sendinit	= 1<<15,
	Stopabort	= 1<<14,
	Prvdatwait	= 1<<13,
	Wr		= 1<<10,
	Dataexp		= 1<<9,
	Respcrc		= 1<<8,
	Resplong	= 1<<7,
	Respexp		= 1<<6,

	/* Intmask, Mintsts, Rintsts */
	Ebe		= 1<<15,	/* end bit error */
	Sbe		= 1<<13,	/* start bit error */
	Hle		= 1<<12,	/* hardware locked write */
	Frun		= 1<<11,	/* fifo under/overrun */
	Hto		= 1<<10,	/* data starvation by host */
	Drto		= 1<<9,		/* data read timeout */
	Rto		= 1<<8,		/* response timeout */
	Dcrc		= 1<<7,
	Rcrc		= 1<<6,
	Rxdr		= 1<<5,		/* fifo above the receive watermark */
	Txdr		= 1<<4,		/* fifo below the transmit watermark */
	Dto		= 1<<3,		/* data transfer over */
	Cdone		= 1<<2,		/* command done */
	Re		= 1<<1,		/* response error */

	Cmderr		= Re|Rcrc|Rto|Hle,
	Dataerr		= Drto|Dcrc|Hto|Sbe|Ebe|Frun,

	/* Status */
	Busy		= 1<<9,		/* data[0] low: the card is busy */
	Fifoshift	= 17,		/* fifo count, in fifo words */
	Fifomask	= 0x1FFF,

	/* Ctype */
	Width4		= 1<<0,
	Width8		= 1<<16,

	/* Hcon */
	Hdatashift	= 7,		/* fifo width: 0 16, 1 32, 2 64 bits */
	Hdma64		= 1<<27,	/* 64-bit idmac descriptors */

	/* Bmod */
	Bmodswr		= 1<<0,
	Bmodfb		= 1<<1,
	Bmodde		= 1<<7,

	/* Idsts */
	Idti		= 1<<0,		/* transmit done */
	Idri		= 1<<1,		/* receive done */
	Idfbe		= 1<<2,		/* fatal bus error */
	Iddu		= 1<<4,		/* descriptor unavailable */
	Idces		= 1<<5,		/* card error summary */
	Idais		= 1<<9,
	Iderr		= Idfbe|Iddu|Idces|Idais,

	/* descriptor word 0 */
	Desown		= 1u<<31,
	Deser		= 1<<5,		/* end of ring */
	Desch		= 1<<4,		/* chained */
	Desfs		= 1<<3,
	Desld		= 1<<2,
	Desdic		= 1<<1,

	Dessegsz	= 4096,
	Ndesc		= SDmaxio/Dessegsz,	/* devsd's largest request in one chain */
	Ringsz		= Ndesc*32,	/* room for 64-bit descriptors */
};

typedef struct Ctlr Ctlr;
struct Ctlr {
	Lock;
	volatile u32int	*regs;	/* volatile: device registers */
	int	irq;
	int	fifo;			/* the data register's index */
	int	fifow;			/* bytes per fifo word, 4 or 8 */
	int	fifodepth;		/* in fifo words */
	ulong	clk;			/* the card clock (ciu) */
	ulong	maxhz;			/* the card's clock at most (dwmmcbus) */

	Rendez	r;
	u32int	sts;			/* interrupts seen since the command */
	u32int	waitmsk;

	/* idmac */
	int	dmarw;			/* *dwmmcdma: 1 reads, 3 reads and writes */
	int	dma64;
	u32int	*desc;			/* Ndesc descriptors, 8 or 4 words each (Ringsz) */
	int	dma;			/* this command's data by dma */
	uchar	*dmabuf;
	u32int	*dmalast;		/* its last descriptor */
	uchar	*bounce;		/* SDmaxio below 4GB, for !dma64 */
	uchar	*bounced;		/* the caller's buffer while bounce holds its data */

	/* the data of the command */
	int	write;
	uchar	*buf;
	int	len;			/* still to move */
	int	bsize;
	int	bcount;
};

static Ctlr dwmmcctlr[nelem(soc.dwmmc)];

#define rd(c, r)	(((volatile u32int*)(c)->regs)[r])
#define wr(c, r, v)	(((volatile u32int*)(c)->regs)[r] = (v))

/* the fifo: a word to or from the buffer, the last maybe short */
static void
fiforead(Ctlr *c)
{
	int n, k;
	u32int w[2];

	while(c->len > 0){
		n = (rd(c, Status) >> Fifoshift) & Fifomask;
		if(n == 0)
			break;
		for(; n > 0 && c->len > 0; n--){
			if(c->fifow == 8){
				w[0] = rd(c, c->fifo);
				w[1] = rd(c, c->fifo+1);
			}else
				w[0] = rd(c, c->fifo);
			k = c->fifow;
			if(k > c->len)
				k = c->len;
			memmove(c->buf, w, k);
			c->buf += k;
			c->len -= k;
		}
	}
}

static void
fifowrite(Ctlr *c)
{
	int n, k;
	u32int w[2];

	while(c->len > 0){
		n = c->fifodepth - ((rd(c, Status) >> Fifoshift) & Fifomask);
		if(n <= 0)
			break;
		for(; n > 0 && c->len > 0; n--){
			k = c->fifow;
			if(k > c->len)
				k = c->len;
			w[0] = w[1] = 0;
			memmove(w, c->buf, k);
			if(c->fifow == 8){
				wr(c, c->fifo, w[0]);
				wr(c, c->fifo+1, w[1]);
			}else
				wr(c, c->fifo, w[0]);
			c->buf += k;
			c->len -= k;
		}
	}
}

static void
dwmmcinterrupt(Ureg*, void *arg)
{
	Ctlr *c;
	u32int pend;

	c = arg;
	ilock(c);
	pend = rd(c, Mintsts);
	if(pend == 0){
		iunlock(c);
		return;
	}
	wr(c, Rintsts, pend);
	if(c->buf != nil){
		if(c->write){
			if(pend & Txdr)
				fifowrite(c);
		}else if(pend & (Rxdr|Dto))
			fiforead(c);
	}
	c->sts |= pend;
	if(c->sts & c->waitmsk)
		wakeup(&c->r);
	iunlock(c);
}

static int
waitcond(void *arg)
{
	Ctlr *c = arg;

	return (c->sts & c->waitmsk) != 0;
}

/* wait for one of mask (or an error of errs); the interrupts seen */
static u32int
intrwait(Ctlr *c, u32int mask, u32int errs, int tmo)
{
	u32int sts;

	ilock(c);
	c->waitmsk = mask | errs;
	iunlock(c);
	do {
		if(!waserror()){
			tsleep(&c->r, waitcond, c, 100);
			poperror();
		}
		dwmmcinterrupt(nil, c);	/* in case its interrupt is lost */
		if(waitcond(c))
			break;
		tmo -= 100;
	} while(tmo > 0);
	ilock(c);
	c->waitmsk = 0;
	sts = c->sts;
	iunlock(c);
	return sts;
}

static int
waitbits(Ctlr *c, int reg, u32int bits, int ms)
{
	int i;

	for(i = 0; i < 200 && (rd(c, reg) & bits) != 0; i++)
		microdelay(1);	/* resets and clock updates: microseconds, not a tick */
	while(rd(c, reg) & bits){
		if(ms-- <= 0)
			return -1;
		if(up != nil)
			tsleep(&up->sleep, return0, nil, 1);
		else
			delay(1);
	}
	return 0;
}

static void
ctlrreset(Ctlr *c, u32int bits)
{
	wr(c, Ctrl, rd(c, Ctrl) | bits);
	if(waitbits(c, Ctrl, bits, 500) < 0)
		print("dwmmc: reset %ux timed out\n", bits);
}

/* the card clock's new divisor (or gating) to the card */
static void
updateclock(Ctlr *c)
{
	wr(c, Cmd, Start | Updclk | Prvdatwait);
	if(waitbits(c, Cmd, Start, 500) < 0)
		print("dwmmc: clock update timed out\n");
}

static void
setclock(Ctlr *c, uint hz)
{
	uint div;

	if(hz >= c->clk)
		div = 0;	/* bypass */
	else
		div = (c->clk + 2*hz - 1) / (2*hz);
	waitbits(c, Status, Busy, 500);
	wr(c, Clkena, 0);
	updateclock(c);
	wr(c, Clksrc, 0);
	wr(c, Clkdiv, div);
	updateclock(c);
	wr(c, Clkena, 1);
	updateclock(c);
}

/*
 * the receive interrupt comes above the watermark: one below a block
 * (64 bytes of SWITCH_FUNC) would never come
 */
static void
setwatermark(Ctlr *c, int bsize)
{
	int half, rx;

	half = c->fifodepth/2;
	rx = bsize / c->fifow;
	if(rx > half)
		rx = half;
	if(rx < 1)
		rx = 1;
	wr(c, Fifoth, 2<<28 | (rx-1)<<16 | half);
}

/* the idmac's reset; programmed i/o until the next dma setup */
static void
dmaoff(Ctlr *c)
{
	wr(c, Bmod, rd(c, Bmod) | Bmodswr);
	waitbits(c, Bmod, Bmodswr, 100);
	wr(c, Ctrl, rd(c, Ctrl) & ~(Dmaenable|Idmacenable));
	ctlrreset(c, Dmareset|Fiforeset);
	wr(c, Bmod, 0);
	wr(c, c->dma64? Idsts64: Idsts32, ~0);
	c->dma = 0;
}

/*
 * the descriptors for len bytes at buf, chained in the ring, the
 * idmac on; 0 if the transfer must go by programmed i/o
 */
static int
dmasetup(Ctlr *c, int write, uchar *buf, int bsize, int len)
{
	uvlong pa, ring;
	u32int *d, flags;
	int i, n, k;

	if(c->dmarw == 0 || (write && (c->dmarw & 2) == 0))
		return 0;
	/*
	 * devsd's requests (sdbio, the raw sdrio) come in kernel buffers of
	 * at most SDmaxio, one chain; anything else (a user address, a
	 * larger transfer) goes by programmed i/o, as do the small reads
	 * (scr, switch) that stay in the fifo
	 */
	if((uintptr)buf < KZERO || len > Ndesc*Dessegsz || bsize != 512)
		return 0;
	c->bounced = nil;
	if(((uintptr)buf & 7) != 0 || !c->dma64 && PADDR(buf) + len > 1ULL<<32){
		if(c->bounce == nil)
			return 0;
		if(write)
			memmove(c->bounce, buf, len);
		c->bounced = buf;
		buf = c->bounce;
	}
	pa = PADDR(buf);
	ring = PADDR(c->desc);
	n = (len + Dessegsz-1) / Dessegsz;
	k = c->dma64? 8: 4;
	memset(c->desc, 0, Ringsz);
	flags = Desown | Desfs | Desch | Desdic;
	for(i = 0; i < n; i++){
		d = c->desc + i*k;
		if(i == n-1){
			flags |= Desld;
			flags &= ~Desdic;
		}
		if(c->dma64){
			d[2] = len - i*Dessegsz < Dessegsz? len - i*Dessegsz: Dessegsz;
			d[4] = pa + i*Dessegsz;
			d[5] = (pa + i*Dessegsz) >> 32;
			d[6] = ring + (i+1)*k*4;
			d[7] = (ring + (i+1)*k*4) >> 32;
		}else{
			d[1] = len - i*Dessegsz < Dessegsz? len - i*Dessegsz: Dessegsz;
			d[2] = pa + i*Dessegsz;
			d[3] = ring + (i+1)*k*4;
		}
		d[0] = flags;
		flags &= ~Desfs;
	}
	c->desc[(Ndesc-1)*k] |= Deser;
	dmaflush(1, c->desc, Ringsz);
	dmaflush(1, buf, len);

	wr(c, Bmod, rd(c, Bmod) | Bmodswr);
	waitbits(c, Bmod, Bmodswr, 100);
	if(c->dma64){
		wr(c, Idsts64, ~0);
		wr(c, Idinten64, 0);	/* polled after Dto */
		wr(c, Dbaddr, ring);
		wr(c, Dbaddr+1, ring>>32);
	}else{
		wr(c, Idsts32, ~0);
		wr(c, Idinten32, 0);
		wr(c, Dbaddr, ring);
	}
	wr(c, Ctrl, rd(c, Ctrl) | Dmaenable | Idmacenable);
	wr(c, Bmod, Bmodfb | Bmodde);
	wr(c, Pldmnd, 1);
	c->dma = 1;
	c->dmabuf = buf;
	c->dmalast = c->desc + (n-1)*k;
	return 1;
}

/*
 * wait up to 100 ms for the idmac's end of a transfer: its last
 * descriptor given back (Desown clear; this host's idsts stays 0 with
 * its interrupts off, so it is not the sign); -1 on an error
 */
static int
dmawait(Ctlr *c, int write)
{
	u32int sts;
	int i, r;

	r = c->dma64? Idsts64: Idsts32;
	for(i = 0; i < 2000+100; i++){
		sts = rd(c, r);
		if(sts & Iderr)
			break;
		dmaflush(0, c->dmalast, 16);	/* the idmac's write, not our cached line */
		if((((volatile u32int*)c->dmalast)[0] & Desown) == 0){
			wr(c, r, sts);
			return 0;
		}
		if(i < 2000)
			microdelay(1);	/* the fifo's last words: microseconds after Dto */
		else if(up != nil)
			tsleep(&up->sleep, return0, nil, 1);
		else
			delay(1);
	}
	print("dwmmc: dma %s: idsts %ux ctrl %ux bmod %ux dbaddr %ux dscaddr %ux bufaddr %ux des %ux %ux %ux %ux status %ux intmask %ux tcbcnt %ux fifoth %ux; programmed i/o from now\n",
		write? "write": "read", rd(c, r), rd(c, Ctrl), rd(c, Bmod), rd(c, Dbaddr),
		rd(c, c->dma64? 0x98/4: 0x94/4), rd(c, c->dma64? 0xA0/4: 0x98/4),
		c->desc[0], c->desc[1], c->desc[2], c->desc[3], rd(c, Status), rd(c, Intmask), rd(c, 0x5C/4), rd(c, Fifoth));
	c->dmarw = 0;	/* the next transfers by programmed i/o, */
	if(c->maxhz > 25000000){	/* which loses data at 50MHz (dwmmcbus) */
		c->maxhz = 25000000;
		setclock(c, c->maxhz);
	}
	return -1;
}

static int
dwmmcinit(SDio *io)
{
	static int n;
	Ctlr *c;
	char *p;
	ulong ver;

	if(n >= nelem(soc.dwmmc) || soc.dwmmc[n] == 0)
		return -1;
	c = &dwmmcctlr[n];
	socmmcon(n);	/* its clocks and reset (socvf.c) */
	c->regs = vmap(soc.dwmmc[n], 0x1000);
	if(c->regs == nil)
		return -1;
	c->irq = soc.dwmmcirq[n];
	c->clk = soc.dwmmcclk;
	if((p = getconf("*dwmmcclk")) != nil)
		c->clk = strtoul(p, nil, 0);
	if(c->clk == 0)
		c->clk = 50000000;
	c->maxhz = 25000000;
	if((p = getconf("*dwmmcmaxhz")) != nil)
		c->maxhz = strtoul(p, nil, 0);
	ver = rd(c, Verid) & 0xFFFF;
	c->fifo = (ver >= 0x240A? 0x200: 0x100)/4;
	c->fifow = ((rd(c, Hcon) >> Hdatashift) & 7) == 2? 8: 4;
	c->fifodepth = ((rd(c, Fifoth) >> 16) & 0xFFF) + 1;
	if(c->fifodepth < 8)
		c->fifodepth = 32;	/* the device tree's */
	if((p = getconf("*dwmmcdma")) != nil && (c->desc = mallocalign(Ringsz, BY2PG, 0, 0)) != nil){
		c->dmarw = strcmp(p, "rw") == 0? 3: 1;
		c->dma64 = (rd(c, Hcon) & Hdma64) != 0;
		if(!c->dma64){
			c->bounce = xspanalloc(SDmaxio, BY2PG, 0);
			if(c->bounce == nil || PADDR(c->bounce) + SDmaxio > 1ULL<<32
			|| PADDR(c->desc) + Ringsz > 1ULL<<32){
				print("dwmmc: no dma memory below 4GB\n");
				c->dmarw = 0;
			}
		}
		if(c->dmarw){
			c->maxhz = 50000000;	/* high speed: the dma keeps up */
			if((p = getconf("*dwmmcmaxhz")) != nil)
				c->maxhz = strtoul(p, nil, 0);
		}
	}
	io->aux = c;
	print("%s%d: %#p version %#lux hcon %#lux fifo %dx%d irq %d clock %lud%s\n",
		io->name, n, soc.dwmmc[n], ver, (ulong)rd(c, Hcon), c->fifodepth, c->fifow, c->irq, c->clk,
		c->dmarw == 0? "": c->dmarw == 3? (c->dma64? " dma64 rw": " dma32 rw"): (c->dma64? " dma64 r": " dma32 r"));
	n++;
	return n < nelem(soc.dwmmc) && soc.dwmmc[n] != 0;
}

static int
dwmmcinquiry(SDio*, char *inquiry, int inqlen)
{
	return snprint(inquiry, inqlen, "DesignWare MMC Host Controller");
}

static void
dwmmcenable(SDio *io)
{
	Ctlr *c = io->aux;

	ctlrreset(c, Reset|Fiforeset|Dmareset);
	wr(c, Ctrl, rd(c, Ctrl) & ~(Dmaenable|Idmacenable));
	wr(c, Bmod, 0);
	wr(c, Pwren, 1);
	delay(10);
	wr(c, Rstn, 1);
	wr(c, Tmout, ~0);
	wr(c, Rintsts, ~0);
	setwatermark(c, 512);
	wr(c, Ctype, 0);
	setclock(c, 400000);
	wr(c, Intmask, Cmderr|Dataerr|Cdone|Dto|Txdr|Rxdr);
	intrenable(c->irq, dwmmcinterrupt, c, BUSUNKNOWN, io->name);
	wr(c, Ctrl, rd(c, Ctrl) | Intenable);
}

static int
dwmmccmd(SDio *io, SDiocmd *iocmd, u32int arg, u32int *resp)
{
	Ctlr *c = io->aux;
	u32int cmd, sts;

	cmd = Start | Holdreg | iocmd->index;
	switch(iocmd->resp){
	case 0:
		break;
	case 2:
		cmd |= Respexp | Resplong | Respcrc;
		break;
	case 3:
		cmd |= Respexp;		/* R3 (ocr) has no crc */
		break;
	default:
		cmd |= Respexp | Respcrc;
		break;
	}
	if(iocmd->index == 0)
		cmd |= Sendinit;	/* 80 clocks first, the card's power up */
	if(iocmd->index == 12 && iocmd->data == 0)
		cmd |= Stopabort;
	else
		cmd |= Prvdatwait;
	if(iocmd->data){
		cmd |= Dataexp;
		if((iocmd->data & 1) == 0)
			cmd |= Wr;
	}

	if(waitbits(c, Cmd, Start, 500) < 0)
		error(Eio);
	ilock(c);
	c->sts = 0;
	if((cmd & Dataexp) == 0)
		c->buf = nil;
	wr(c, Cmdarg, arg);
	wr(c, Cmd, cmd);
	iunlock(c);

	sts = intrwait(c, Cdone, Cmderr, 1000);
	if((sts & Cdone) == 0 || (sts & Cmderr) != 0){
		if(sts & Hle)
			print("%s: cmd %d: hardware locked\n", io->name, iocmd->index);
		if(cmd & Dataexp){
			if(c->dma)
				dmaoff(c);
			ctlrreset(c, Fiforeset);
			c->buf = nil;
		}
		error(Eio);
	}
	switch(iocmd->resp){
	case 0:
		resp[0] = 0;
		break;
	case 2:
		resp[0] = rd(c, Resp0);
		resp[1] = rd(c, Resp1);
		resp[2] = rd(c, Resp2);
		resp[3] = rd(c, Resp3);
		break;
	default:
		resp[0] = rd(c, Resp0);
		break;
	}
	if(iocmd->busy && waitbits(c, Status, Busy, 3000) < 0)
		error(Eio);
	return 0;
}

static void
dwmmciosetup(SDio *io, int write, void *buf, int bsize, int bcount)
{
	Ctlr *c = io->aux;

	if(bsize == 0 || (bsize & 3) != 0)
		error(Egreg);
	if(c->dma)
		dmaoff(c);
	ctlrreset(c, Fiforeset);
	setwatermark(c, bsize);
	wr(c, Blksiz, bsize);
	wr(c, Bytcnt, bsize*bcount);
	if(dmasetup(c, write, buf, bsize, bsize*bcount))
		buf = nil;	/* the interrupt leaves the fifo alone */
	ilock(c);
	c->write = write;
	c->buf = buf;
	c->len = bsize*bcount;
	c->bsize = bsize;
	c->bcount = bcount;
	iunlock(c);
}

static void
dwmmcio(SDio *io, int write, uchar*, int len)
{
	Ctlr *c = io->aux;
	u32int sts;

	if(len != c->bsize*c->bcount)
		error(Egreg);
	if(c->dma){
		sts = intrwait(c, Dto, Dataerr, 3000 + len/1024);
		if((sts & Dto) == 0 || (sts & Dataerr) != 0 || dmawait(c, write) < 0){
			print("%s: dma %s: sts %ux\n", io->name, write? "write": "read", sts);
			dmaoff(c);
			error(Eio);
		}
		if(!write){
			dmaflush(0, c->dmabuf, len);
			if(c->bounced != nil)
				memmove(c->bounced, c->bounce, len);
		}
		dmaoff(c);
		if(write && waitbits(c, Status, Busy, 3000) < 0)
			error(Eio);
		return;
	}
	if(write){
		ilock(c);
		fifowrite(c);	/* the first words, Txdr the rest */
		iunlock(c);
	}
	sts = intrwait(c, Dto, Dataerr, 3000 + len/1024);
	ilock(c);
	if(!write)
		fiforead(c);	/* the words below the watermark */
	len = c->len;
	c->buf = nil;
	iunlock(c);
	if((sts & Dto) == 0 || (sts & Dataerr) != 0 || len != 0){
		print("%s: data %s: sts %ux left %d\n", io->name,
			write? "write": "read", sts, len);
		ctlrreset(c, Fiforeset);
		error(Eio);
	}
	if(write && waitbits(c, Status, Busy, 3000) < 0)
		error(Eio);
}

static void
dwmmcbus(SDio *io, int width, int speed)
{
	Ctlr *c = io->aux;

	switch(width){
	case 1:
		wr(c, Ctype, 0);
		break;
	case 4:
		wr(c, Ctype, Width4);
		break;
	case 8:
		wr(c, Ctype, Width8);
		break;
	}
	/*
	 * at most 25MHz (default speed): with programmed i/o the fifo fills
	 * while the interrupt drains it, the host stops the card clock
	 * inside a block, and at high speed's 50MHz (the JH7110's 49.5MHz:
	 * pll2 1188MHz /3 /8) the reads after a stop come with data crc
	 * errors (Rintsts bit 7; gefs after a ream). With *dwmmcdma= the
	 * internal dma moves the blocks and the limit is 50MHz; *dwmmcmaxhz=
	 * overrides.
	 */
	if(speed > c->maxhz)
		speed = c->maxhz;
	if(speed)
		setclock(c, speed);
}

void
sddwmmclink(void)
{
	static SDio io = {
		"dwmmc",
		dwmmcinit,
		dwmmcenable,
		dwmmcinquiry,
		dwmmccmd,
		dwmmciosetup,
		dwmmcio,
		dwmmcbus,
	};
	addmmcio(&io);
}
