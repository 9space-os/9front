/*
 * 9space: the VisionFive 2's audio jack for audio(3): the JH7110's
 * PWM-DAC (0x100B0000), alone, no codec: its two outputs on GPIO33
 * (left) and GPIO34 (right), RC filters on the board make the analog
 * signal of them. From a specification written in a clean room from the
 * reference drivers (9space-3b's, outside the tree); none of the BSDs
 * has a driver.
 *
 *	0x00 WDATA	a frame a write, left in bits 15:0, right in 31:16
 *	0x04 CTRL	ENABLE 0, SHIFT 1 (0: 8 bit), DUTY_CYCLE 3:2 (2
 *			centre), CNT_N 12:4 (each sample CNT_N+1 times),
 *			DATA_CHANGE 13, DATA_MODE 14 (1: signed samples),
 *			DATA_SHIFT 17:15
 *
 * It has no interrupt and no fifo level: the samples come by DMA
 * (dwaxidma.c, handshake 22), a ring of periods the writer fills ahead
 * of it; each period it has played is zeroed, so that it plays silence,
 * not old samples, when the writer falls behind.
 *
 * Its core clock (syscrg 158) is rate x 256 x (CNT_N+1), its divider set
 * against its parent audio_root (syscrg 16) as found, from pll2: neither
 * is written (audio_root also clocks mclk_inner, the I2S's and HDMI's),
 * so the rate is that near (on the board audio_root is pll2's 1188 MHz
 * by 2: 44100 plays at 43779, 48000 at 48339, measured), and refused
 * when more than 1% off. The clocks written are
 * 157 (its bus clock), 158 (its core clock) and its reset 96.
 *
 * No volume in the hardware: master and audio scale the samples, 0 is
 * silence.
 */
#include	"u.h"
#include	"../port/lib.h"
#include	"mem.h"
#include	"dat.h"
#include	"fns.h"
#include	"io.h"
#include	"../port/audioif.h"
#include	"../port/error.h"

typedef struct Ctlr Ctlr;

enum {
	Base		= 0x100B0000,
	Wdata		= 0x00/4,
	Ctrl		= 0x04/4,
	 Enable		= 1<<0,
	 Duty		= 2,		/* centre */
	 Cntn		= 4,
	 Datamode	= 1<<14,	/* signed samples */

	Handshake	= 22,
	Pinl		= 33,
	Pinr		= 34,
	Sigl		= 28,		/* the crossbar's PWMDAC_LEFT, PWMDAC_RIGHT */
	Sigr		= 29,
	Padmask		= 0x7F,		/* input, drive, pulls, slew, schmitt */

	Ckapb		= 157,
	Ckcore		= 158,
	Ckroot		= 16,
	Rst		= 96,
	Clkdiv		= 0xFFFFFF,
	Clken		= 1u<<31,

	Syssyscon	= 0x13030000,	/* pll2 */

	Nring		= 64*1024,
	Period		= 4*1024,
	Byteps		= 4,		/* a frame: two 16-bit samples */
};

static struct {
	int	rate;
	int	count;		/* CNT_N + 1 */
} rates[] = {
	8000,	3,
	11025,	2,
	16000,	3,
	22050,	1,
	32000,	1,
	44100,	1,
	48000,	1,
};

struct Ctlr {
	Lock	lk;
	Rendez	wait;
	volatile u32int	*r;
	Dmachan	*dma;
	uchar	*buf;

	uvlong	wpos;		/* bytes written, played: positions in the ring */
	uvlong	rpos;
	uvlong	drainto;	/* close: played up to here, the period after the last samples */
	int	running;
	int	failed;		/* the DMA's error */
	int	vol[2];		/* master, 0-100 */
	int	avol[2];	/* audio, 0-100 */
	int	div;		/* the core clock's divider for adev->speed */
	int	count;
	uchar	part[Byteps];	/* the last write's incomplete frame */
	int	npart;
};

static volatile u32int *pll;

/* pll2's rate as it runs (read only) */
static uvlong
pll2hz(void)
{
	u32int a, b, c;
	uvlong hz, fb, pre;

	if(pll == nil)
		pll = vmap(Syssyscon, 0x1000);
	a = pll[0x2C/4];
	b = pll[0x30/4];
	c = pll[0x34/4];
	fb = a>>17 & 0xFFF;
	pre = c & 0x3F;
	if(pre == 0)
		pre = 1;
	hz = 24000000ULL * fb << 24;
	if((a & (1<<15|1<<16)) == 0)	/* fraction mode */
		hz += 24000000ULL * (b & 0xFFFFFF);
	hz >>= 24;
	return hz / pre >> (b>>28 & 3);
}

/* audio_root's rate, the core clock's parent (read only) */
static uvlong
roothz(void)
{
	ulong d;

	d = jhclkget(Crgsys, Ckroot) & Clkdiv;
	if(d == 0)
		d = 1;
	return pll2hz() / d;
}

/*
 * the divider and count for rate; -1 if not within 1%. The core clock
 * wanted is rate x 256 x count (the specification's 2.3), asked for 64
 * Hz above it as the reference does (2.3: else its divider rounds
 * down), the divider the nearest integer to parent / wanted (3.1),
 * clamped to 1-256. With pll2 at 1188 MHz and audio_root undivided:
 * 48000 -> 97, 47841 (-0.33%); 44100 -> 105, 44196 (+0.22%), the
 * values of the specification's table 3.2 (it rounds 47841.5 up).
 */
static int
ratediv(int rate, int *count, uvlong *got)
{
	uvlong p, want, n, hz;
	int i;

	for(i = 0; i < nelem(rates); i++)
		if(rates[i].rate == rate)
			break;
	if(i == nelem(rates))
		return -1;
	*count = rates[i].count;
	p = roothz();
	want = (uvlong)rate * 256 * *count + 64;
	n = (p + want/2) / want;
	if(n < 1)
		n = 1;
	if(n > 256)
		n = 256;
	hz = p / n / 256 / *count;
	if(got != nil)
		*got = hz;
	if(hz*100 > (uvlong)rate*101 || hz*100 < (uvlong)rate*99)
		return -1;
	return n;
}

/* from the DMA's interrupt: n periods played, or its error */
static void
played(void *a, int n)
{
	Ctlr *ctlr = a;
	ulong o;

	ilock(&ctlr->lk);
	if(n < 0){
		ctlr->failed = 1;
		ctlr->running = 0;
	} else while(n-- > 0){
		o = ctlr->rpos % Nring;
		memset(ctlr->buf + o, 0, Period);
		ctlr->rpos += Period;
		if(ctlr->wpos < ctlr->rpos)	/* fell behind: what it missed is gone */
			ctlr->wpos = ctlr->rpos;
	}
	iunlock(&ctlr->lk);
	wakeup(&ctlr->wait);
}

static void
pwmstop(Ctlr *ctlr)
{
	Dmachan *d;

	/*
	 * the DMA first, then the block (the reference's order, 2.2): the
	 * block off first leaves the channel in a burst it never ends, for
	 * the block asks for no more, and it does not stop (seen)
	 */
	dmastop(ctlr->dma);
	ctlr->r[Ctrl] &= ~Enable;
	coherence();
	ilock(&ctlr->lk);
	d = ctlr->dma;
	ctlr->dma = nil;
	ctlr->running = 0;
	ctlr->buf = nil;
	ctlr->wpos = ctlr->rpos = 0;
	ctlr->npart = 0;
	iunlock(&ctlr->lk);
	dmafree(d);
}

/* a ring and its channel, the first time after a stop */
static void
pwmring(Ctlr *ctlr)
{
	if(ctlr->dma != nil)
		return;
	if((ctlr->dma = dmaalloc(Handshake, Nring, Period)) == nil)
		error("pwmdac: no dma channel");
	ctlr->buf = dmabuf(ctlr->dma);
	ctlr->wpos = ctlr->rpos = 0;
	ctlr->failed = 0;
}

/* CTRL with the block off, the clock, the DMA, then the block on */
static void
pwmstart(Ctlr *ctlr)
{
	if(ctlr->count == 0)	/* no rate set (speed refused) */
		error("pwmdac: no rate");
	ctlr->r[Ctrl] = Duty<<2 | (ctlr->count-1)<<Cntn | Datamode;
	coherence();
	jhclkset(Crgsys, Ckcore, Clkdiv, ctlr->div);
	ilock(&ctlr->lk);
	ctlr->running = 1;
	iunlock(&ctlr->lk);
	if(dmacyclic(ctlr->dma, Base + Wdata*4, Byteps, played, ctlr) < 0){
		ctlr->running = 0;
		error("pwmdac: dma does not start");
	}
	ctlr->r[Ctrl] |= Enable;
	coherence();
}

static long
buffered(Ctlr *ctlr)
{
	return ctlr->wpos - ctlr->rpos;
}

static int
room(void *a)
{
	Ctlr *ctlr = a;

	return ctlr->failed || buffered(ctlr) < Nring;
}

static int
drained(void *a)
{
	Ctlr *ctlr = a;

	/*
	 * its last samples and the period after them (zeros) played; not
	 * against wpos, which follows rpos when the ring runs empty
	 */
	return ctlr->failed || !ctlr->running || ctlr->rpos >= ctlr->drainto;
}

/* frames from p to the ring at wpos, scaled; m bytes, frames whole */
static void
put(Ctlr *ctlr, uchar *p, long m)
{
	short *d, *e;
	int l, r;

	memmove(ctlr->buf + ctlr->wpos % Nring, p, m);
	l = ctlr->vol[0] * ctlr->avol[0];
	r = ctlr->vol[1] * ctlr->avol[1];
	if(l == 100*100 && r == 100*100)
		return;
	d = (short*)(ctlr->buf + ctlr->wpos % Nring);
	e = d + m/2;
	for(; d < e; d += 2){
		d[0] = d[0]*l/(100*100);
		d[1] = d[1]*r/(100*100);
	}
}

static long
pwmwrite(Audio *adev, void *a, long n, vlong)
{
	Ctlr *ctlr = adev->ctlr;
	uchar *p, *e;
	long m;

	p = a;
	e = p + n;
	pwmring(ctlr);
	/* the last write's incomplete frame first */
	if(ctlr->npart > 0){
		while(ctlr->npart < Byteps && p < e)
			ctlr->part[ctlr->npart++] = *p++;
		if(ctlr->npart < Byteps)
			return n;
		while(!room(ctlr))
			sleep(&ctlr->wait, room, ctlr);
		put(ctlr, ctlr->part, Byteps);
		ilock(&ctlr->lk);
		ctlr->wpos += Byteps;
		iunlock(&ctlr->lk);
		ctlr->npart = 0;
	}
	while(e - p >= Byteps){
		if(ctlr->failed)
			error("pwmdac: dma error");
		ilock(&ctlr->lk);
		m = Nring - buffered(ctlr);
		iunlock(&ctlr->lk);
		if(m <= 0){
			if(!ctlr->running)
				pwmstart(ctlr);
			sleep(&ctlr->wait, room, ctlr);
			continue;
		}
		if(m > Nring - ctlr->wpos % Nring)
			m = Nring - ctlr->wpos % Nring;
		if(m > e - p)
			m = e - p;
		m &= ~(Byteps-1);
		put(ctlr, p, m);
		coherence();
		ilock(&ctlr->lk);
		ctlr->wpos += m;
		iunlock(&ctlr->lk);
		p += m;
		if(!ctlr->running && buffered(ctlr) >= 2*Period)
			pwmstart(ctlr);
	}
	while(p < e)
		ctlr->part[ctlr->npart++] = *p++;
	return n;
}

static void
pwmclose(Audio *adev, int mode)
{
	Ctlr *ctlr = adev->ctlr;
	int i;

	if(mode != OWRITE && mode != ORDWR)
		return;
	if(ctlr->dma == nil)
		return;
	if(!waserror()){
		if(!ctlr->running && buffered(ctlr) > 0 && !ctlr->failed)
			pwmstart(ctlr);
		ilock(&ctlr->lk);
		ctlr->drainto = ctlr->wpos + Period;
		iunlock(&ctlr->lk);
		/* at most the ring's time and a second: a stalled channel is stopped all the same */
		for(i = 0; i < 20*(1 + Nring/(Byteps*8000)) && !drained(ctlr); i++)
			tsleep(&ctlr->wait, drained, ctlr, 50);
		if(!drained(ctlr))
			print("pwmdac: not drained at close (played %llud of %llud)\n", ctlr->rpos, ctlr->drainto);
		poperror();
	}
	pwmstop(ctlr);
}

static long
pwmbuffered(Audio *adev)
{
	return buffered(adev->ctlr);
}

enum {
	Vmaster,
	Vaudio,
	Vspeed,
	Vdelay,
	Nvol,
};

static Volume voltab[] = {
	[Vmaster] "master", 0, 100, Stereo, 0,
	[Vaudio] "audio", 0, 100, Stereo, 0,
	[Vspeed] "speed", 0, 0, Absolute, 0,
	[Vdelay] "delay", 0, 0, Absolute, 0,
	0
};

static int
pwmvolget(Audio *adev, int x, int a[2])
{
	Ctlr *ctlr = adev->ctlr;

	switch(x){
	case Vmaster:
		a[0] = ctlr->vol[0];
		a[1] = ctlr->vol[1];
		break;
	case Vaudio:
		a[0] = ctlr->avol[0];
		a[1] = ctlr->avol[1];
		break;
	case Vspeed:
		a[0] = adev->speed;
		break;
	case Vdelay:
		a[0] = adev->delay;
		break;
	}
	return 0;
}

static int
pwmvolset(Audio *adev, int x, int a[2])
{
	Ctlr *ctlr = adev->ctlr;
	int d, c;

	switch(x){
	case Vmaster:
		ctlr->vol[0] = a[0];
		ctlr->vol[1] = a[1];
		break;
	case Vaudio:
		ctlr->avol[0] = a[0];
		ctlr->avol[1] = a[1];
		break;
	case Vspeed:
		if(ctlr->running)
			error(Einuse);
		if((d = ratediv(a[0], &c, nil)) < 0)
			error("rate not supported or more than 1% off");
		ctlr->div = d;
		ctlr->count = c;
		adev->speed = a[0];
		break;
	case Vdelay:
		adev->delay = a[0];
		break;
	}
	return 0;
}

static long
pwmvolread(Audio *adev, void *a, long n, vlong)
{
	return genaudiovolread(adev, a, n, 0, voltab, pwmvolget, 0);
}

static long
pwmvolwrite(Audio *adev, void *a, long n, vlong)
{
	return genaudiovolwrite(adev, a, n, 0, voltab, pwmvolset, 0);
}

static long
pwmstatus(Audio *adev, void *a, long n, vlong)
{
	Ctlr *ctlr = adev->ctlr;
	uvlong got;
	char *s, *e;
	int c;

	s = a;
	e = s + n;
	got = 0;
	ratediv(adev->speed, &c, &got);
	s = seprint(s, e, "pwmdac rate %d div %d count %d real %llud pll2 %llud root %#.8ux core %#.8ux ctrl %#.8ux\n",
		adev->speed, ratediv(adev->speed, &c, nil), c, got, pll2hz(), jhclkget(Crgsys, Ckroot), jhclkget(Crgsys, Ckcore), ctlr->r[Ctrl]);
	s = seprint(s, e, "ring %ld buffered running %d failed %d\n",
		buffered(ctlr), ctlr->running, ctlr->failed);
	s = dmadump(ctlr->dma, s, e);
	return s - (char*)a;
}

static int
pwmprobe(Audio *adev)
{
	Ctlr *ctlr;

	if(adev->ctlrno > 0)
		return -1;
	/* its pins only when nothing else has them; then gpio(3)'s no more */
	if(!jhpinfree(Pinl) || !jhpinfree(Pinr)){
		print("pwmdac: gpio %d or %d in use: no audio\n", Pinl, Pinr);
		return -1;
	}
	ctlr = mallocz(sizeof(Ctlr), 1);
	if(ctlr == nil)
		return -1;
	soc.pinbusy |= 1ULL<<Pinl | 1ULL<<Pinr;
	/*
	 * the crossbar's signal on each, always driven (DOEN 0); the pads
	 * 0: input off, 2 mA, no pull up or down, slow slew, no schmitt
	 */
	if(jhpinmux(Pinl, Sigl, 0, Padmask, 0, -1) < 0 || jhpinmux(Pinr, Sigr, 0, Padmask, 0, -1) < 0)
		print("pwmdac: pins %d, %d do not read back\n", Pinl, Pinr);
	jhclkon(Crgsys, Ckapb);
	jhclkon(Crgsys, Ckcore);
	if(jhrstoff(Crgsys, Rst) < 0){
		free(ctlr);
		return -1;
	}
	ctlr->r = vmap(Base, 0x1000);
	ctlr->r[Ctrl] = 0;
	ctlr->vol[0] = ctlr->vol[1] = 100;
	ctlr->avol[0] = ctlr->avol[1] = 100;
	ctlr->count = 0;	/* until speed sets a rate */
	adev->ctlr = ctlr;
	adev->speed = 44100;
	adev->delay = 1764;
	adev->write = pwmwrite;
	adev->close = pwmclose;
	adev->buffered = pwmbuffered;
	adev->volread = pwmvolread;
	adev->volwrite = pwmvolwrite;
	adev->status = pwmstatus;
	print("pwmdac: %#ux, gpio %d %d, audio_root %llud Hz\n", Base, Pinl, Pinr, roothz());
	return 0;
}

void
audiovflink(void)
{
	addaudiocard("pwmdac", pwmprobe);
}
