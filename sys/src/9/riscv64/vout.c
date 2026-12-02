/*
 * StarFive VisionFive 2 (JH7110): the display output domain (VOUT) for
 * HDMI. Written from 9space's clean-room description of the JH7110's
 * HDMI path, the register values read from the board and the public
 * timing standards; no driver source was read.
 *
 * Step 1: power, clocks, resets, the vout syscon and the HDMI pins,
 * each step read back. Then the picture: the transmitter's phy (its
 * pll is the pixel clock of the dc8200's output 0, which drives HDMI),
 * output 0 in a fixed mode scanning a test pattern out of the memory
 * *fbmem= kept (mmu.c), the transmitter on; then the kernel's console
 * and devdraw's screen (screen.c) on that memory. In plan9.ini:
 *	*vout=on	step 1 only: the registers dumped as found, the domain
 *			brought up, dumped again
 *	*vout=hdmi	and the picture, the transmitter in HDMI mode
 *	*vout=dvi	the same in DVI mode (no infoframes)
 *	*voutmode=WxH	with dvi or hdmi: a mode of the table (1920x1080,
 *			1280x720, 1280x1024 at 60 Hz) instead of the monitor's
 *	*voutdebug=1	the registers dumped at each step
 * (the picture needs *fbmem=8388608). Without *voutmode the monitor's
 * EDID chooses: its preferred size if the table has it, else the
 * largest mode below it, else (no EDID) the first. Once on, a clock link
 * says when a monitor comes or goes; for one that comes the kproc vout
 * reads its EDID and, without *voutmode, changes the mode and the
 * screen's size (rio follows). blankscreen (screen.c) powers the
 * transmitter off and on again.
 * u-boot's bootm leaves the domain powered off (its resets held), so
 * the kernel brings it up from power-off and the second dump shows the
 * blocks' reset values.
 * Called from socinit, after the watchdog is armed: a register read that
 * hangs the bus then resets the board.
 */
#include "u.h"
#include "../port/lib.h"
#include "mem.h"
#include "dat.h"
#include "fns.h"
#include "io.h"

#define	Image	IMAGE
#include <draw.h>
#include <memdraw.h>
#include <cursor.h>
#include "screen.h"

enum {
	/* power management unit */
	Pmu		= 0x17030000,
	 Pmuon		= 0x0C/4,	/* software turn-on mask */
	 Pmucmd		= 0x44/4,	/* software command */
	 Pmustate	= 0x80/4,	/* current power state */
	 Pdvout		= 1<<4,

	/* system clock and reset generator */
	Syscrg		= 0x13020000,
	 Sysrst		= 0x2F8,	/* reset assert words; status from 0x308 */
	 Sysrststat	= 0x308,
	 Ckvoutsrc	= 58,		/* clocks, by id */
	 Ckvoutaxi	= 59,
	 Cknocdisp	= 60,
	 Ckvoutahb	= 61,
	 Ckvouttopaxi	= 62,
	 Ckhdmimclk	= 63,
	 Ckmipiref	= 64,
	 Rsnocdisp	= 26,		/* resets, by id */
	 Rsvouttop	= 43,
	Clken		= 1u<<31,
	Clksel		= 0xF<<24,	/* a clock's parent select */

	/* sys syscon: pll2, the vout domain's source */
	Syssyscon	= 0x13030000,

	/* sys iomux and gpio */
	Sysiomux	= 0x13040000,
	 Doen		= 0x000/4,	/* output-enable select, a byte a pin */
	 Dout		= 0x040/4,	/* output select, a byte a pin */
	 Din		= 0x080/4,	/* input signal's pin, a byte a signal */
	 Gpioin		= 0x118/4,	/* input levels, a bit a pin */
	 Pad		= 0x120/4,	/* pad of pin n */
	  Padie		= 1<<0,
	  Padup		= 1<<3,
	  Paddown	= 1<<4,

	/* vout domain */
	Voutsys		= 0x295B0000,	/* vout syscon */
	 Panelmux0	= 1<<20,	/* in word 0x04: output 1 */
	 Panelmux1	= 1<<3,		/* in word 0x08: output 1 */
	Voutcrg		= 0x295C0000,
	 Voutrst	= 0x48,		/* reset assert; status 0x4C */
	 Voutrststat	= 0x4C,
	 Ckdcaxi	= 0x10/4,	/* clocks, by id (register offset/4) */
	 Ckdccore	= 0x14/4,
	 Ckdcahb	= 0x18/4,
	 Ckdcpix0	= 0x1C/4,
	 Ckdcpix1	= 0x20/4,
	 Cklcd		= 0x24/4,
	 Cktxmclk	= 0x3C/4,
	 Cktxbclk	= 0x40/4,
	 Cktxsys	= 0x44/4,
	 Rsdcaxi	= 0,		/* resets, by bit */
	 Rsdcahb	= 1,
	 Rsdccore	= 2,
	 Rshdmitx	= 9,
	Dc		= 0x29400000,	/* dc8200 display controller */
	Hdmitx		= 0x29590000,	/* HDMI transmitter: byte registers 4 apart */

	/* dc8200 registers (word index); those of output/plane n at +n */
	Dcintr		= 0x0010/4,	/* vertical sync of output n: bit n; read clears */
	Dcintren	= 0x0014/4,	/* its enables, bit n: the status latches only while set */
	Dcfbaddr	= 0x1400/4,
	Dcfbstride	= 0x1408/4,
	Dcdither	= 0x1410/4,
	Dcpanel		= 0x1418/4,	/* panel configuration */
	 Paneldeon	= 1<<0,
	 Paneldataon	= 1<<4,
	 Panelclkon	= 1<<8,
	 Panelrun	= 1<<12,
	 Panelyuv	= 1<<16,
	Dchsize		= 0x1430/4,
	Dchsync		= 0x1438/4,
	Dcvsize		= 0x1440/4,
	Dcvsync		= 0x1448/4,
	 Syncon		= 1<<30,
	 Syncneg	= 1u<<31,
	Dcpos		= 0x1450/4,	/* current position; reads 0 on the board: not a counter */
	Dcdpi		= 0x14B8/4,	/* dpi output format */
	 Dpirgb888	= 5,
	Dcfbcfg		= 0x1518/4,	/* framebuffer configuration */
	 Fbxrgb32	= 5<<26,
	 Fbunderflow	= 1<<5,
	Dcfbsize	= 0x1810/4,
	Dcfbcfg2	= 0x1CC0/4,
	 Fbcommit	= 1<<12,	/* the plane's settings taken while 1 */
	 Fbenable	= 1<<13,
	 Fbon1		= 1<<19,	/* shown on output 1, else 0 */
	Dcstart		= 0x1CCC/4,	/* panel start, one word for both outputs */
	 Startsync	= 3<<2,	/* the synchronised start of both */
	Dcdp		= 0x1CD0/4,	/* dp output format */
	 Dprgb888	= 2,
	 Dpon		= 1<<3,
	Dcwatermark	= 0x1CE8/4,
	Dctopleft	= 0x24D8/4,
	Dcbotright	= 0x24E0/4,
	Dcblend		= 0x2510/4,
	 Blendoff	= 1<<1,
	Dcpanel2	= 0x2518/4,
	 Panelhold	= 1<<0,	/* new settings held back while 1 */
	Out		= 0,	/* the dc8200's output (and plane) that drives HDMI */

	Sysport		= 0x400000000ULL,	/* ram's second, uncached address: pa + this */
};

/* a display mode: pixel clock in kHz, then pixels and lines (CEA-861, VESA DMT) */
typedef struct Mode Mode;
struct Mode {
	char	*name;
	ulong	khz;
	int	ha, hfp, hsw, hbp;
	int	va, vfp, vsw, vbp;
	int	hneg, vneg;	/* negative sync */
	/*
	 * the transmitter phy's plls for this pixel clock (spec 4.4): registers
	 * 0x1A1-0x1A6, 0x1AB-0x1AD, 0x1AA's final value; the signal tuning
	 * 0x1BF, 0x1C0 (-1: left as found)
	 */
	uchar	pre[6];
	uchar	post[3];
	uchar	postctl;
	int	tune[2];
};

static Mode modes[] = {
	"1920x1080@60",	148500,	1920, 88, 44, 148,	1080, 4, 5, 36,	0, 0,	/* VIC 16 */
		{ 0x01, 0xF0, 0x63, 0x15, 0x41, 0x42 }, { 0x01, 0x14, 0x01 }, 0x0E, { 0x02, 0x22 },
	"1280x720@60",	74250,	1280, 110, 40, 220,	720, 5, 5, 20,	0, 0,	/* VIC 4 */
		{ 0x01, 0xF0, 0x63, 0x1A, 0x41, 0x64 }, { 0x01, 0x14, 0x01 }, 0x0E, { 0x00, 0x00 },
	"1280x1024@60",	108000,	1280, 48, 112, 248,	1024, 1, 3, 38,	0, 0,	/* DMT */
		{ 0x01, 0xF0, 0x5A, 0x30, 0x05, 0x42 }, { 0x01, 0x14, 0x01 }, 0x0E, { -1, -1 },
};

/* the vout crg's clocks for HDMI and their parent select (-1: a plain gate) */
static struct {
	int	id;
	int	sel;
} voutclk[] = {
	Ckdcaxi,	-1,
	Ckdccore,	-1,
	Ckdcahb,	-1,
	Ckdcpix0,	1,	/* output 0's: the transmitter's pixel clock */
	Ckdcpix1,	0,	/* output 1's: the divider (not used for HDMI) */
	Cklcd,		0,	/* the lcd pins' (not used for HDMI) */
	Cktxmclk,	-1,
	Cktxbclk,	-1,
	Cktxsys,	-1,
};
static int voutrst[] = { Rsdcaxi, Rsdcahb, Rsdccore, Rshdmitx };

/* the HDMI pins: pin, output select, output-enable select, input signal, pad */
static struct {
	int	pin;
	int	dout;
	int	doen;
	int	sig;
	int	pad;
} hdmipin[] = {
	0,	11,	3,	6,	Padie|Padup,	/* ddc scl */
	1,	12,	4,	7,	Padie|Padup,	/* ddc sda */
	14,	10,	2,	5,	Padie|Padup,	/* cec */
	15,	0,	1,	8,	Padie,		/* hot-plug detect, pulled up on the board */
};

static volatile u32int *pmu, *syscrg, *syssyscon, *iomux, *voutsys, *voutcrg, *dc, *hdmi;	/* volatile: device registers */
static int voutdebug;	/* *voutdebug=: the register dumps */
static Mode *curmode;	/* the mode shown, nil before the picture */
static int curdvi;
static int blanked;
static volatile u32int *fb;	/* *fbmem's memory, all of it, through ram's uncached address */
static Rendez plugr;	/* the hot-plug kproc waits here */
static int plugged;	/* for it: a monitor came */
static int sink = -1;	/* the hot-plug level hotplugtick saw last, -1 before */

static int
isclkon(volatile u32int *crg, int id)
{
	return (crg[id] & Clken) != 0;
}

static int
isrstoff(volatile u32int *crg, int status, int id)
{
	return (crg[status/4 + id/32] & 1u<<(id%32)) != 0;
}

/* may the vout crg be touched: the domain powered, its clocks running, its reset released */
static int
crgreach(void)
{
	return (pmu[Pmustate] & Pdvout) != 0
		&& isclkon(syscrg, Ckvoutsrc) && isclkon(syscrg, Ckvoutahb)
		&& isrstoff(syscrg, Sysrststat, Rsvouttop);
}

/* may the dc8200's (0) or the transmitter's (1) registers be touched */
static int
blockreach(int tx)
{
	if(!crgreach())
		return 0;
	if(tx)
		return isclkon(voutcrg, Cktxsys) && isclkon(voutcrg, Cktxmclk)
			&& isclkon(voutcrg, Cktxbclk)
			&& isrstoff(voutcrg, Voutrststat, Rshdmitx);
	return isclkon(voutcrg, Ckdcaxi) && isclkon(voutcrg, Ckdccore)
		&& isclkon(voutcrg, Ckdcahb)
		&& isrstoff(voutcrg, Voutrststat, Rsdcaxi)
		&& isrstoff(voutcrg, Voutrststat, Rsdcahb)
		&& isrstoff(voutcrg, Voutrststat, Rsdccore);
}

/* n words from w on, as one line */
static void
dumpwords(char *what, uintptr base, volatile u32int *r, int off, int n)
{
	char buf[256], *p, *e;
	int i;

	p = buf;
	e = buf + sizeof buf;
	p = seprint(p, e, "vout: %s %#.8llux:", what, (uvlong)base + off);
	for(i = 0; i < n; i++)
		p = seprint(p, e, " %#.8ux", r[off/4 + i]);
	print("%s\n", buf);
}

/* the transmitter's non-zero registers from lo to hi, eight a line */
static void
dumptx(int lo, int hi)
{
	char buf[256], *p, *e;
	int r, n, v;

	e = buf + sizeof buf;
	p = seprint(buf, e, "vout: hdmitx %#.3ux-%#.3ux non-zero:", lo, hi);
	n = 0;
	for(r = lo; r <= hi; r++){
		if((v = hdmi[r] & 0xFF) == 0)
			continue;
		p = seprint(p, e, " %#.3ux=%#.2ux", r, v);
		if(++n % 8 == 0){
			print("%s\n", buf);
			p = seprint(buf, e, "vout:  ");
		}
	}
	if(n == 0 || n % 8 != 0)
		print("%s\n", buf);
}

/* the registers in the order of the board's probes */
static void
voutdump(char *when)
{
	if(!voutdebug)
		return;
	print("vout: --- %s ---\n", when);
	dumpwords("pmu state", Pmu, pmu, 0x80, 1);
	dumpwords("syscrg clocks 58-64", Syscrg, syscrg, 4*Ckvoutsrc, 7);
	dumpwords("syscrg reset assert", Syscrg, syscrg, Sysrst, 2);
	dumpwords("syscrg reset status", Syscrg, syscrg, Sysrststat, 2);
	dumpwords("syscrg clocks 16-18 (mclk)", Syscrg, syscrg, 4*16, 3);
	dumpwords("pll2", Syssyscon, syssyscon, 0x2C, 3);
	dumpwords("iomux doen 0-3", Sysiomux, iomux, 0x000, 1);
	dumpwords("iomux doen 12-15", Sysiomux, iomux, 0x00C, 1);
	dumpwords("iomux dout 0-3", Sysiomux, iomux, 0x040, 1);
	dumpwords("iomux dout 12-15", Sysiomux, iomux, 0x04C, 1);
	dumpwords("iomux din 0-11", Sysiomux, iomux, 0x080, 3);
	print("vout: pads gpio 0 1 14 15: %#.2ux %#.2ux %#.2ux %#.2ux; gpio 15 level %d\n",
		iomux[Pad+0], iomux[Pad+1], iomux[Pad+14], iomux[Pad+15],
		(iomux[Gpioin] >> 15) & 1);
	if(!crgreach()){
		print("vout: vout domain not reachable: crg, syscon, dc8200, hdmitx not read\n");
		return;
	}
	dumpwords("voutcrg clocks", Voutcrg, voutcrg, 0x00, 9);
	dumpwords("voutcrg clocks", Voutcrg, voutcrg, 0x24, 9);
	dumpwords("voutcrg reset assert/status", Voutcrg, voutcrg, Voutrst, 2);
	dumpwords("voutsys", Voutsys, voutsys, 0x0, 3);
	if(blockreach(0)){
		dumpwords("dc8200 model", Dc, dc, 0x20, 2);
		dumpwords("dc8200 customer", Dc, dc, 0x30, 1);
	}else
		print("vout: dc8200 clocks off or held in reset: not read\n");
	if(blockreach(1)){
		dumptx(0x00, 0xFF);
		dumptx(0x1A0, 0x1FF);
	}else
		print("vout: hdmitx clocks off or held in reset: not read\n");
}

static int
pmuvouton(void)
{
	int i;

	if(pmu[Pmustate] & Pdvout)
		return 0;
	pmu[Pmuon] = Pdvout;
	pmu[Pmucmd] = 0xFF;	/* resets the command parser */
	pmu[Pmucmd] = 0x05;
	pmu[Pmucmd] = 0x50;	/* power on */
	coherence();
	for(i = 0; i < 100 && (pmu[Pmustate] & Pdvout) == 0; i++)
		microdelay(1);
	if((pmu[Pmustate] & Pdvout) == 0){
		print("vout: power domain stays off: state %#.8ux\n", pmu[Pmustate]);
		return -1;
	}
	return 0;
}

static int
sysclk(int id)
{
	clkon(Syscrg, id);
	if(!isclkon(syscrg, id)){
		print("vout: syscrg clock %d stays off: %#.8ux\n", id, syscrg[id]);
		return -1;
	}
	return 0;
}

static int
sysrst(int id)
{
	if(rstoff(Syscrg, Sysrst, Sysrststat, id) < 0){
		print("vout: syscrg reset %d not released\n", id);
		return -1;
	}
	return 0;
}

/* sections 2.1-2.7 of the description: -1 at the first step that fails */
static int
vouton(void)
{
	u32int v;
	int i, s, sh;

	/* power */
	if(pmuvouton() < 0)
		return -1;

	/* the domain's clocks in the syscrg (the dividers stay as found), its resets */
	if(sysclk(Ckvoutsrc) < 0 || sysclk(Cknocdisp) < 0 || sysclk(Ckvoutahb) < 0
	|| sysclk(Ckvouttopaxi) < 0 || sysclk(Ckhdmimclk) < 0)
		return -1;
	if(sysrst(Rsnocdisp) < 0 || sysrst(Rsvouttop) < 0)
		return -1;

	/* the vout crg's clocks; the pixel divider stays as found until a mode is set */
	for(i = 0; i < nelem(voutclk); i++){
		v = voutcrg[voutclk[i].id];
		if(voutclk[i].sel >= 0)
			v = (v & ~Clksel) | voutclk[i].sel<<24;
		voutcrg[voutclk[i].id] = v | Clken;
		coherence();
		v = voutcrg[voutclk[i].id];
		if((v & Clken) == 0
		|| voutclk[i].sel >= 0 && (v & Clksel) != voutclk[i].sel<<24){
			print("vout: voutcrg clock %#ux reads %#.8ux\n", 4*voutclk[i].id, v);
			return -1;
		}
	}

	/* the dc8200's resets, then the transmitter's */
	for(i = 0; i < nelem(voutrst); i++){
		if(rstoff(Voutcrg, Voutrst, Voutrststat, voutrst[i]) < 0){
			print("vout: voutcrg reset %d not released: status %#.8ux\n",
				voutrst[i], voutcrg[Voutrststat/4]);
			return -1;
		}
	}

	/* both panel muxes to the dc8200's output 1; the HDMI data mapping stays dpi, 8 bits */
	voutsys[0x04/4] |= Panelmux0;
	voutsys[0x08/4] |= Panelmux1;
	coherence();
	if((voutsys[0x04/4] & Panelmux0) == 0 || (voutsys[0x08/4] & Panelmux1) == 0){
		print("vout: panel muxes read %#.8ux %#.8ux\n", voutsys[0x04/4], voutsys[0x08/4]);
		return -1;
	}

	/* the pins: ddc, cec, hot-plug detect */
	for(i = 0; i < nelem(hdmipin); i++){
		s = hdmipin[i].pin;
		sh = 8*(s%4);
		iomux[Dout + s/4] = (iomux[Dout + s/4] & ~(0x7F<<sh)) | hdmipin[i].dout<<sh;
		iomux[Doen + s/4] = (iomux[Doen + s/4] & ~(0x3F<<sh)) | hdmipin[i].doen<<sh;
		iomux[Pad + s] = (iomux[Pad + s] & ~(Padie|Padup|Paddown)) | hdmipin[i].pad;
		sh = 8*(hdmipin[i].sig%4);
		iomux[Din + hdmipin[i].sig/4] = (iomux[Din + hdmipin[i].sig/4] & ~(0x7F<<sh)) | (s+2)<<sh;
		coherence();
		if((iomux[Dout + s/4]>>8*(s%4) & 0x7F) != hdmipin[i].dout
		|| (iomux[Doen + s/4]>>8*(s%4) & 0x3F) != hdmipin[i].doen
		|| (iomux[Pad + s] & (Padie|Padup|Paddown)) != hdmipin[i].pad
		|| (iomux[Din + hdmipin[i].sig/4]>>sh & 0x7F) != s+2){
			print("vout: gpio %d's setup does not read back\n", s);
			return -1;
		}
	}
	return 0;
}

/* output 0's registers */
static void
dcdump(char *when)
{
	if(!voutdebug)
		return;
	print("vout: --- dc8200 output %d, %s ---\n", Out, when);
	print("vout: intr %#.8ux panel %#.8ux panel2 %#.8ux start %#.8ux\n",
		dc[Dcintr], dc[Dcpanel+Out], dc[Dcpanel2+Out], dc[Dcstart]);
	print("vout: hsize %#.8ux hsync %#.8ux vsize %#.8ux vsync %#.8ux pos %#.8ux\n",
		dc[Dchsize+Out], dc[Dchsync+Out], dc[Dcvsize+Out], dc[Dcvsync+Out], dc[Dcpos+Out]);
	print("vout: dpi %#.8ux dp %#.8ux dither %#.8ux watermark %#.8ux\n",
		dc[Dcdpi+Out], dc[Dcdp+Out], dc[Dcdither+Out], dc[Dcwatermark+Out]);
	print("vout: fb addr %#.8ux stride %#.8ux cfg %#.8ux cfg2 %#.8ux size %#.8ux\n",
		dc[Dcfbaddr+Out], dc[Dcfbstride+Out], dc[Dcfbcfg+Out], dc[Dcfbcfg2+Out], dc[Dcfbsize+Out]);
	print("vout: topleft %#.8ux botright %#.8ux blend %#.8ux pixclk0 %#.8ux\n",
		dc[Dctopleft+Out], dc[Dcbotright+Out], dc[Dcblend+Out], voutcrg[Ckdcpix0]);
}

/*
 * the test pattern: eight vertical bars, a white frame one pixel wide
 * on the outer edge (a wrong stride slants it, a shift or a cut shows
 * at the edges), written through ram's uncached address, then a fence
 */
static void
pattern(volatile u32int *fb, int w, int h)
{
	static u32int bar[] = {
		0xFF0000, 0x00FF00, 0x0000FF, 0xFFFFFF,
		0xFFFF00, 0x00FFFF, 0xFF00FF, 0x808080,
	};
	int x, y;
	u32int v;

	for(y = 0; y < h; y++)
		for(x = 0; x < w; x++){
			if(x == 0 || y == 0 || x == w-1 || y == h-1)
				v = 0xFFFFFF;
			else
				v = bar[x*nelem(bar)/w];
			fb[y*w + x] = v;
		}
	coherence();
}

/* wait up to ms for the output's vertical sync; reading the status clears it */
static int
waitvsync(int ms)
{
	int i;

	dc[Dcintr];	/* a volatile read: clears what is pending */
	for(i = 0; i < 10*ms; i++){
		if(dc[Dcintr] & 1<<Out)
			return 0;
		microdelay(100);
	}
	return -1;
}

/*
 * is the output running: its vertical sync comes, no underflow. The
 * status (0x10) latches only while the output's enable (0x14) is set,
 * so the enable is set for the wait and then put back as it was. The
 * dc8200's interrupt line stays off at the plic (nothing calls
 * intrenable for it): nothing reaches the cpu.
 */
static int
dcrunning(char *when)
{
	u32int en;
	int ok;

	en = dc[Dcintren];
	dc[Dcintren] = en | 1<<Out;
	coherence();
	ok = waitvsync(50) == 0;	/* three frames at 60 Hz */
	dc[Dcintren] = en;
	coherence();
	dc[Dcintr];	/* acknowledge */
	print("vout: %s: %s\n", when, ok ? "running, vertical sync" : "no vertical sync within 50 ms");
	if(voutdebug)
	print("vout: fb cfg %#.8ux (underflow %d), cfg2 %#.8ux, panel2 %#.8ux, position %#.8ux (not a counter on this board)\n",
		dc[Dcfbcfg+Out], (dc[Dcfbcfg+Out] & Fbunderflow) != 0,
		dc[Dcfbcfg2+Out], dc[Dcpanel2+Out], dc[Dcpos+Out]);
	return ok;
}

/*
 * spec 3.4: the output in mode m, its plane scanning the framebuffer at
 * pa; the transmitter's pll (its pixel clock) already runs. The writes
 * are bracketed by the hold bits (spec 3.5): the plane's commit 0 and
 * the output's hold 1 before, the other way round after.
 */
static void
dcon(Mode *m, uintptr pa)
{
	int ht, vt, hs, vs;

	ht = m->ha + m->hfp + m->hsw + m->hbp;
	vt = m->va + m->vfp + m->vsw + m->vbp;
	hs = m->ha + m->hfp;
	vs = m->va + m->vfp;

	dc[Dcfbcfg2+Out] &= ~Fbcommit;
	dc[Dcpanel2+Out] |= Panelhold;
	coherence();

	dc[Dcpanel+Out] = Paneldeon | Paneldataon | Panelclkon;
	dc[Dchsize+Out] = m->ha | ht<<16;
	dc[Dchsync+Out] = hs | (hs + m->hsw)<<15 | Syncon | (m->hneg ? Syncneg : 0);
	dc[Dcvsize+Out] = m->va | vt<<16;
	dc[Dcvsync+Out] = vs | (vs + m->vsw)<<15 | Syncon | (m->vneg ? Syncneg : 0);
	dc[Dcdither+Out] = 0;
	dc[Dcdpi+Out] = Dpirgb888;
	dc[Dcdp+Out] = Dprgb888 | Dpon;

	dc[Dcfbcfg+Out] = Fbxrgb32;
	dc[Dcfbaddr+Out] = pa;
	dc[Dcfbstride+Out] = m->ha*4;
	dc[Dctopleft+Out] = 0;
	dc[Dcbotright+Out] = m->ha | m->va<<15;
	dc[Dcfbsize+Out] = m->ha | m->va<<15;
	dc[Dcblend+Out] = Blendoff;
	dc[Dcfbcfg2+Out] = Fbenable | (Out == 1 ? Fbon1 : 0);

	dc[Dcpanel+Out] |= Panelrun;
	dc[Dcstart] = (dc[Dcstart] & ~Startsync) | 1<<Out;
	coherence();

	dc[Dcpanel2+Out] &= ~Panelhold;
	dc[Dcfbcfg2+Out] |= Fbcommit;
	coherence();
}

/* wait up to ms for bit 0 of transmitter register r */
static int
txwait(int r, int ms)
{
	int i;

	for(i = 0; i < 10*ms; i++){
		if(hdmi[r] & 1)
			return 0;
		microdelay(100);
	}
	return -1;
}

/*
 * spec 4.5 steps 1-8: the transmitter's phy for mode m, its plls locked.
 * Its clocks run and its reset was released by vouton (spec 8 Q11:
 * 10 ms before it is configured).
 */
static int
txpll(Mode *m)
{
	int i;

	delay(10);
	hdmi[0x05] = 0x03;		/* video black, audio mute */
	hdmi[0x1B0] |= 1<<2;
	hdmi[0x1CC] = 0x0F;
	hdmi[0x1A0] = 0x01;		/* pre-pll off */
	hdmi[0x1AA] = 0x0F;
	for(i = 0; i < 6; i++)
		hdmi[0x1A1+i] = m->pre[i];
	for(i = 0; i < 3; i++)
		hdmi[0x1AB+i] = m->post[i];
	hdmi[0x1AA] = m->postctl;
	hdmi[0x1A0] = 0x00;		/* pre-pll on */
	coherence();
	if(txwait(0x1A9, 10) < 0){
		print("vout: tx pre-pll not locked: %#.2ux\n", hdmi[0x1A9]);
		return -1;
	}
	if(txwait(0x1AF, 10) < 0){
		print("vout: tx post-pll not locked: %#.2ux\n", hdmi[0x1AF]);
		return -1;
	}
	print("vout: tx plls locked\n");
	hdmi[0x1B4] = 0x07;		/* ldo on */
	hdmi[0x1BE] = 0x71;		/* serializer on */
	if(m->tune[0] >= 0){
		hdmi[0x1BF] = m->tune[0];
		hdmi[0x1C0] = m->tune[1];
	}
	coherence();
	return 0;
}

/* spec 4.5 steps 9-10: the timing, dvi or hdmi, the transmitter on */
static void
txstart(Mode *m, int dvi)
{
	int ht, hs, vt, vs;

	ht = m->ha + m->hfp + m->hsw + m->hbp;
	hs = m->ha + m->hfp;
	vt = m->va + m->vfp + m->vsw + m->vbp;
	vs = m->va + m->vfp;
	hdmi[0x00] = 0x63;		/* powered off while the timing changes */
	hdmi[0x08] = (m->vneg ? 0 : 1<<3) | (m->hneg ? 0 : 1<<2) | 1<<0;
	hdmi[0x09] = ht;
	hdmi[0x0A] = ht>>8;
	hdmi[0x0B] = ht - m->ha;
	hdmi[0x0C] = (ht - m->ha)>>8;
	hdmi[0x0D] = ht - hs;
	hdmi[0x0E] = (ht - hs)>>8;
	hdmi[0x0F] = m->hsw;
	hdmi[0x10] = m->hsw>>8;
	hdmi[0x11] = vt;
	hdmi[0x12] = vt>>8;
	hdmi[0x13] = vt - m->va;
	hdmi[0x14] = vt - vs;
	hdmi[0x15] = m->vsw;
	hdmi[0x52] = dvi ? 0x00 : 0x02;
	hdmi[0x01] = 0x01;		/* rgb 4:4:4, the input's data enable */
	hdmi[0x03] = 0x01;		/* no conversion, no swap */
	hdmi[0x04] = 0x18;		/* full-range rgb, converter off */
	hdmi[0x00] = 0x61;		/* power on */
	coherence();
	hdmi[0x1B2] = 0x8F;		/* tmds driver on */
	hdmi[0xCE] = 0x00;
	hdmi[0xCE] = 0x01;
	hdmi[0x05] = 0x00;		/* unmute */
	coherence();
}

static void
txdump(char *when)
{
	if(!voutdebug)
		return;
	print("vout: --- hdmitx, %s ---\n", when);
	dumptx(0x00, 0xFF);
	dumptx(0x1A0, 0x1FF);
	print("vout: hot-plug: tx status %#.2ux (sink %d), gpio 15 level %d\n",
		hdmi[0xC8], (hdmi[0xC8]>>7) & 1, (iomux[Gpioin] >> 15) & 1);
}

/*
 * spec 4.6: EDID block b through the transmitter's DDC master into buf;
 * -1 if it does not come within 100 ms or its checksum is wrong. The
 * wait sleeps in a process (the kproc vout: a kernel process keeps its
 * cpu until it sleeps) and spins only at boot, before userinit (up nil).
 */
static int
edidblock(int b, uchar *buf)
{
	int i, sum;
	ulong t0;

	hdmi[0xC0] = 0x04;		/* edid-ready interrupt enabled */
	hdmi[0xC1] = 0x04;		/* a stale flag cleared */
	hdmi[0x4F] = 0x00;
	hdmi[0x4E] = (b & 1) ? 0x80 : 0x00;
	coherence();
	hdmi[0x4D] = b/2;		/* starts the transfer */
	coherence();
	if(up != nil){
		t0 = TK2MS(MACHP(0)->ticks);
		while((hdmi[0xC1] & 0x04) == 0 && TK2MS(MACHP(0)->ticks) - t0 < 100)
			tsleep(&up->sleep, return0, nil, 1);	/* a tick, 10 ms */
	}else
		for(i = 0; i < 1000 && (hdmi[0xC1] & 0x04) == 0; i++)
			microdelay(100);
	if((hdmi[0xC1] & 0x04) == 0){
		hdmi[0xC0] = 0x00;
		return -1;
	}
	hdmi[0xC1] = 0x04;
	sum = 0;
	for(i = 0; i < 128; i++){
		buf[i] = hdmi[0x50];
		sum += buf[i];
	}
	hdmi[0xC0] = 0x00;
	coherence();
	return (sum & 0xFF) == 0 ? 0 : -1;
}

/*
 * the monitor's first EDID block (twice tried) and from it its name and
 * preferred mode (the first detailed timing); -1 without an answer
 */
static int
edid(char *name, int nname, int *w, int *h)
{
	static uchar hdr[8] = { 0x00, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00 };
	uchar b[128], *d;
	int i, k;

	hdmi[0x4B] = 0x80;		/* the ddc clock: 51.2 MHz / 4 / 100 kHz */
	hdmi[0x4C] = 0x00;
	coherence();
	if(edidblock(0, b) < 0 && edidblock(0, b) < 0)
		return -1;
	if(memcmp(b, hdr, sizeof hdr) != 0)
		return -1;
	*w = *h = 0;
	if(b[54] | b[55]){
		*w = b[56] | (b[58] & 0xF0)<<4;
		*h = b[59] | (b[61] & 0xF0)<<4;
	}
	snprint(name, nname, "%c%c%c %.4ux",
		'@' + (b[8]>>2 & 0x1F), '@' + ((b[8]&3)<<3 | b[9]>>5), '@' + (b[9] & 0x1F),
		b[10] | b[11]<<8);
	for(i = 0; i < 4; i++){
		d = b + 54 + 18*i;
		if(d[0] != 0 || d[1] != 0 || d[3] != 0xFC)
			continue;
		for(k = 0; k < 13 && d[5+k] != '\n' && k < nname-1; k++)
			name[k] = d[5+k];
		name[k] = 0;
		break;
	}
	return 0;
}

/* the table's mode for a w x h monitor: that size, else the largest that fits */
static Mode*
edidmode(int w, int h)
{
	Mode *m, *best;

	best = nil;
	for(m = modes; m < modes + nelem(modes); m++){
		if(m->ha == w && m->va == h)
			return m;
		if(m->ha <= w && m->va <= h
		&& (best == nil || m->ha*m->va > best->ha*best->va))
			best = m;
	}
	return best;
}

/*
 * hot-plug: the sink's coming and going, looked at once a second from
 * the clock while the output is on (spec 4.7: the transmitter's status
 * is not valid while it is powered off; gpio 15's level read 0 on this
 * board with a monitor on) and said on the console. Its status bit 7
 * is the sink's level, bit 1 a change since it was last cleared (its
 * interrupt, bit 5, is enabled from reset; line 99 stays off at the
 * plic), so a monitor swapped within the second is seen too. A monitor
 * that comes wakes voutproc, which reads its EDID and changes the mode;
 * the clock's tick cannot (the EDID read waits, the screen allocates).
 */
static void
hotplugtick(void)
{
	int on, st, s;

	if(blanked)
		return;
	on = sink;
	st = hdmi[0xC8];
	s = (st >> 7) & 1;
	if(st & 0x02){
		hdmi[0xC8] = st;	/* the change bit cleared (written as 1), the others as they are */
		coherence();
	}
	if(on >= 0 && s != on)
		print("vout: monitor %s\n", s ? "connected" : "disconnected");
	else if(on == 1 && s && (st & 0x02) != 0)
		print("vout: monitor replugged\n");
	if(on >= 0 && s && (s != on || (st & 0x02) != 0)){
		plugged = 1;
		wakeup(&plugr);
	}
	sink = s;
}

/*
 * blankscreen's (screen.c): the transmitter powered off (spec 4.5's end:
 * register 0x00 bit 1; the plls run on), the monitor sees no signal;
 * back with the timing set again as txstart does
 */
void
voutblank(int blank)
{
	if(curmode == nil || blank == blanked)
		return;
	if(blank){
		hdmi[0x05] = 0x03;	/* video black, audio mute */
		hdmi[0x00] = 0x63;	/* power off */
		coherence();
	}else
		txstart(curmode, curdvi);
	blanked = blank;
}

/* the mode for a monitor that prefers w x h: edidmode's, else the table's first */
static Mode*
modefor(int w, int h)
{
	Mode *m;

	m = edidmode(w, h);
	return m != nil ? m : &modes[0];
}

/*
 * the mode for the monitor: *voutmode=, else its preferred (EDID) or the
 * largest of the table below it, else the first; nil for a *voutmode
 * not in the table
 */
static Mode*
choosemode(void)
{
	Mode *m;
	char *p, name[32];
	int i, w, h;

	m = nil;
	if(edid(name, sizeof name, &w, &h) == 0){
		print("vout: monitor %s, preferred %dx%d\n", name, w, h);
		m = modefor(w, h);
	}else
		print("vout: no edid from the monitor\n");
	if((p = getconf("*voutmode")) != nil){
		for(i = 0; i < nelem(modes); i++)
			if(strncmp(modes[i].name, p, strlen(p)) == 0)
				return &modes[i];
		print("vout: *voutmode=%s: no such mode\n", p);
		return nil;
	}
	if(m == nil)
		m = &modes[0];
	return m;
}

/* does mode m fit in *fbmem */
static int
fbfits(Mode *m)
{
	uvlong size;

	size = (uvlong)m->ha*m->va*4;
	if(fbmemsize < size){
		print("vout: *fbmem: %llud bytes kept, %s needs %llud\n",
			(uvlong)fbmemsize, m->name, size);
		return 0;
	}
	return 1;
}

/*
 * mode m for a monitor that came: the screen at its size (screen.c's
 * screenresize), then the output stopped (spec 3.4's "to stop") and set
 * up as voutpicture does: the pll for the new pixel clock, the output,
 * the transmitter. drawlock keeps devdraw and blankscreen out
 * meanwhile. -1 if m cannot be had (*fbmem, memory, the pll).
 */
static int
newmonitor(Mode *m)
{
	if(!fbfits(m))
		return -1;
	qlock(&drawlock);
	if(blanked){	/* blanked meanwhile: the next monitor's turn */
		qunlock(&drawlock);
		return 0;
	}
	if(screenresize(m->ha, m->va, fb) < 0){
		qunlock(&drawlock);
		print("vout: no memory for a %s screen\n", m->name);
		return -1;
	}
	dc[Dcstart] &= ~(1<<Out | Startsync);
	dc[Dcpanel+Out] &= ~Panelrun;
	dc[Dcfbcfg2+Out] &= ~Fbenable;
	coherence();
	print("vout: %s in %s mode\n", m->name, curdvi ? "dvi" : "hdmi");
	if(txpll(m) < 0){
		qunlock(&drawlock);
		voutdebug = 1;
		txdump("after the failure");
		return -1;
	}
	dcon(m, fbmempa);
	dcrunning("output started");
	txstart(m, curdvi);
	dcrunning("tx on");
	curmode = m;
	qunlock(&drawlock);
	return 0;
}

static int
isplugged(void*)
{
	return plugged;
}

/*
 * the kproc for the monitors that come: woken by hotplugtick; and while
 * the hot-plug level is low, every 3 s an EDID read: some monitors keep
 * it low with the picture on (spec 8 Q15; the ASUS VY279HGR here: its
 * EDID answers, its hot-plug never reads 1), so a monitor swapped for
 * one of them is seen by its EDID; a mode that differs changes it. A
 * mode newmonitor refused is not tried again by the poll, only for
 * another EDID's mode or a monitor that hot-plug says came.
 */
static void
voutproc(void*)
{
	char name[32];
	int w, h, came;
	Mode *m, *refused;

	refused = nil;
	for(;;){
		tsleep(&plugr, isplugged, nil, 3000);
		came = plugged;
		if(came){
			plugged = 0;
			tsleep(&up->sleep, return0, nil, 500);	/* the monitor's EDID ready */
		}else if(sink != 0 || blanked)
			continue;
		if(edid(name, sizeof name, &w, &h) < 0){
			if(came)
				print("vout: no edid from the monitor\n");
			continue;
		}
		m = modefor(w, h);
		if(m == curmode || (m == refused && !came))
			continue;
		print("vout: monitor %s, preferred %dx%d\n", name, w, h);
		refused = newmonitor(m) < 0 ? m : nil;
	}
}

/* for init0 (addkprocinit): voutproc, once eve is set */
static void
voutkprocs(void)
{
	kproc("vout", voutproc, nil);
}

/*
 * the picture: the test pattern in *fbmem's memory, then the console on
 * it; dvi or hdmi, the mode choosemode's
 */
static void
voutpicture(int dvi)
{
	Mode *m;
	uvlong size;

	m = choosemode();
	if(m == nil || !fbfits(m))
		return;
	size = (uvlong)m->ha*m->va*4;
	if(fbmempa + fbmemsize > 1ULL<<32 || fbmempa % BY2PG != 0){
		print("vout: framebuffer at %#p: not page-aligned below 4 GB\n", fbmempa);
		return;
	}
	fb = vmap(fbmempa + Sysport, fbmemsize);	/* all of it: another mode later may need more */
	if(fb == nil){
		print("vout: no mapping for the framebuffer\n");
		return;
	}
	print("vout: framebuffer %#p, %llud bytes, written through %#llux\n",
		fbmempa, size, (uvlong)fbmempa + Sysport);
	pattern(fb, m->ha, m->va);
	if(fb[0] != 0xFFFFFF || fb[m->ha + m->ha/2] != 0xFFFF00){
		print("vout: framebuffer does not read back: %#.8ux %#.8ux\n",
			fb[0], fb[m->ha + m->ha/2]);
		return;
	}
	print("vout: %s in %s mode\n", m->name, dvi ? "dvi" : "hdmi");
	if(txpll(m) < 0){
		voutdebug = 1;
		txdump("after the failure");
		return;
	}
	dcdump("before");
	dcon(m, fbmempa);
	dcdump("started");
	dcrunning("output started");
	txstart(m, dvi);
	txdump("on");
	dcrunning("tx on");
	curmode = m;
	curdvi = dvi;
	addclock0link(hotplugtick, 1000);
	if(getconf("*voutmode") == nil)
		addkprocinit(voutkprocs);	/* *voutmode= keeps its mode */
	/* the console and devdraw on it (screen.c), over the pattern */
	if(screeninit(m->ha, m->va, 32, fb) < 0)
		print("vout: no memory for the screen\n");
}

void
voutinit(void)
{
	char *p;
	int pic;

	if((p = getconf("*vout")) == nil)
		return;
	if(strcmp(p, "on") == 0)
		pic = -1;
	else if(strcmp(p, "hdmi") == 0)
		pic = 0;
	else if(strcmp(p, "dvi") == 0)
		pic = 1;
	else{
		print("vout: *vout=%s: on, hdmi or dvi\n", p);
		return;
	}
	voutdebug = getconf("*voutdebug") != nil;
	pmu = vmap(Pmu, 0x1000);
	syscrg = vmap(Syscrg, 0x1000);
	syssyscon = vmap(Syssyscon, 0x1000);
	iomux = vmap(Sysiomux, 0x1000);
	voutsys = vmap(Voutsys, 0x1000);
	voutcrg = vmap(Voutcrg, 0x1000);
	dc = vmap(Dc, 0x3000);
	hdmi = vmap(Hdmitx, 0x1000);

	voutdump("as found");
	if(vouton() < 0){
		print("vout: bring-up failed\n");
		voutdebug = 1;
		voutdump("after the failure");
		return;
	}
	voutdump("brought up");
	if(pic >= 0)
		voutpicture(pic);
}
