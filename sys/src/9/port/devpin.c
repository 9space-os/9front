/*
 * 9space: #γ, a GPIO controller's pins and their interrupts, for the
 * programs that drive what is wired to them: aux/acpi (GPIO-signaled
 * ACPI events, _AEI: a laptop's power button) and the drivers of devices
 * whose interrupt is a pin (an I2C touchpad's GpioInt).
 *
 *	#γ/gpio/ctl	read: "pin N int|out mode polarity level register" per pin in use
 *			write: N int level|edge high|low|both	(its interrupt, masked
 *						until a reader of event acks it)
 *			       N out 0|1	(drive it)
 *			       N in		(read it: its level in ctl's line)
 *			       N off		(no interrupt, not driven)
 *	#γ/gpio/event	write: watch N...	(the pins this open file hears of,
 *						their interrupts unmasked)
 *			       ack N		(N's interrupt again)
 *			read: "N\n" per pin whose interrupt came; it is masked
 *			until acked (a level stays until its cause is handled)
 *
 * Each open of event hears of its own pins.  The device is the same for
 * every controller (gpio.h: the controller's functions); a machine's
 * controller registers itself with addgpioctlr (pc's AMD controller:
 * ../pc/gpioamd.c).  Named pin, not gpio, as bcm's #G is devgpio.c and
 * the kernel mkfiles build a port file before a machine's of that name.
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
	Maxpins		= 256,
	Nbytes		= (Maxpins+7)/8,

	Qdir		= 0,
	Qgpio,
	Qctl,
	Qevent,

	/* a pin's use */
	Unused		= 0,
	Uint,
	Uout,
	Uin,
};

typedef struct Watch Watch;
struct Watch {
	Watch	*next;
	uchar	want[Nbytes];
	uchar	pend[Nbytes];
	int	npend;
	Rendez	r;
};

static struct {
	Lock;
	QLock	wl;		/* the watchers' list, changed */
	Gpioctlr	*c;
	int	on;		/* interrupt enabled */
	uchar	use[Maxpins];
	Watch	*watch;
	ulong	nintr;
} gpio;

static Dirtab gpiodir[] = {
	"ctl",		{Qctl},		0,	0660,
	"event",	{Qevent},	0,	0660,
};

static int
validpin(int pin)
{
	return pin >= 0 && pin < gpio.c->npin && pin < Maxpins && (*gpio.c->valid)(gpio.c, pin);
}

/* the pin's interrupt masked or not; gpio locked */
static void
pinmask(int pin, int on)
{
	(*gpio.c->mask)(gpio.c, pin, on);
}

static void
gpiointr(Ureg*, void*)
{
	uchar pend[Nbytes];
	int pin;
	Watch *w;

	ilock(&gpio);
	gpio.nintr++;
	memset(pend, 0, sizeof pend);
	(*gpio.c->pending)(gpio.c, pend);
	for(pin = 0; pin < gpio.c->npin && pin < Maxpins; pin++){
		if((pend[pin/8] & 1<<pin%8) == 0)
			continue;
		/*
		 * masked until a reader acks it (its cause handled, or
		 * nobody listens: masked as amdgpio does)
		 */
		for(w = gpio.watch; w != nil; w = w->next)
			if(w->want[pin/8] & 1<<pin%8 && (w->pend[pin/8] & 1<<pin%8) == 0){
				w->pend[pin/8] |= 1<<pin%8;
				w->npend++;
			}
	}
	for(w = gpio.watch; w != nil; w = w->next)
		if(w->npend > 0)
			wakeup(&w->r);
	iunlock(&gpio);
}

/* a machine's controller, found at boot: the first one only */
void
addgpioctlr(Gpioctlr *c)
{
	if(gpio.c != nil)
		return;
	gpio.c = c;
}

static void
gpioon(void)
{
	qlock(&gpio.wl);
	if(!gpio.on && gpio.c->irq >= 0){
		intrenable(gpio.c->irq, gpiointr, nil, gpio.c->tbdf, "gpio");
		if(gpio.c->on != nil)
			(*gpio.c->on)(gpio.c);
		gpio.on = 1;
	}
	qunlock(&gpio.wl);
}

static int
gpiogen(Chan *c, char*, Dirtab*, int, int s, Dir *dp)
{
	Qid q;

	if(s == DEVDOTDOT){
		mkqid(&q, Qdir, 0, QTDIR);
		devdir(c, q, "#γ", 0, eve, 0555, dp);
		return 1;
	}
	switch((ulong)c->qid.path){
	case Qdir:
		if(s != 0)
			return -1;
		mkqid(&q, Qgpio, 0, QTDIR);
		devdir(c, q, "gpio", 0, eve, 0555, dp);
		return 1;
	case Qgpio:
	case Qctl:
	case Qevent:
		if(s >= nelem(gpiodir))
			return -1;
		devdir(c, gpiodir[s].qid, gpiodir[s].name, 0, eve, gpiodir[s].perm, dp);
		return 1;
	}
	return -1;
}

static Chan*
gpioattach(char *spec)
{
	if(gpio.c == nil)
		error("no gpio controller");
	return devattach(L'γ', spec);
}

static Walkqid*
gpiowalk(Chan *c, Chan *nc, char **name, int nname)
{
	return devwalk(c, nc, name, nname, nil, 0, gpiogen);
}

static int
gpiostat(Chan *c, uchar *dp, int n)
{
	return devstat(c, dp, n, nil, 0, gpiogen);
}

static Chan*
gpioopen(Chan *c, int omode)
{
	Watch *w;

	c = devopen(c, omode, nil, 0, gpiogen);
	if((ulong)c->qid.path == Qevent){
		w = smalloc(sizeof *w);
		qlock(&gpio.wl);
		ilock(&gpio);
		w->next = gpio.watch;
		gpio.watch = w;
		iunlock(&gpio);
		qunlock(&gpio.wl);
		c->aux = w;
		gpioon();
	}
	return c;
}

static void
gpioclose(Chan *c)
{
	Watch *w, *o, **l;
	int pin, others;

	if((c->flag & COPEN) == 0 || (ulong)c->qid.path != Qevent || (w = c->aux) == nil)
		return;
	qlock(&gpio.wl);
	ilock(&gpio);
	for(l = &gpio.watch; *l != nil; l = &(*l)->next)
		if(*l == w){
			*l = w->next;
			break;
		}
	/* its pins nobody else hears of: masked */
	for(pin = 0; pin < Maxpins; pin++){
		if((w->want[pin/8] & 1<<pin%8) == 0)
			continue;
		others = 0;
		for(o = gpio.watch; o != nil; o = o->next)
			if(o->want[pin/8] & 1<<pin%8)
				others = 1;
		if(!others && gpio.use[pin] == Uint)
			pinmask(pin, 0);
	}
	iunlock(&gpio);
	qunlock(&gpio.wl);
	free(w);
	c->aux = nil;
}

static int
haspend(void *a)
{
	return ((Watch*)a)->npend > 0;
}

static long
gpioread(Chan *c, void *a, long n, vlong off)
{
	char *buf, *s, *e;
	Watch *w;
	int pin;

	switch((ulong)c->qid.path){
	case Qdir:
	case Qgpio:
		return devdirread(c, a, n, nil, 0, gpiogen);
	case Qctl:
		buf = smalloc(READSTR);
		if(waserror()){
			free(buf);
			nexterror();
		}
		s = buf;
		e = buf + READSTR;
		for(pin = 0; pin < Maxpins && s < e; pin++){
			if(gpio.use[pin] == Unused)
				continue;
			s = seprint(s, e, "pin %d %s ", pin,
				gpio.use[pin] == Uint ? "int" : gpio.use[pin] == Uin ? "in" : "out");
			ilock(&gpio);
			s = (*gpio.c->state)(gpio.c, s, e, pin);
			iunlock(&gpio);
			s = seprint(s, e, "\n");
		}
		seprint(s, e, "interrupts %lud\n", gpio.nintr);
		n = readstr(off, a, n, buf);
		poperror();
		free(buf);
		return n;
	case Qevent:
		w = c->aux;
		sleep(&w->r, haspend, w);
		s = buf = smalloc(READSTR);
		e = buf + READSTR;
		ilock(&gpio);
		for(pin = 0; pin < Maxpins && e - s > 8; pin++)
			if(w->pend[pin/8] & 1<<pin%8){
				s = seprint(s, e, "%d\n", pin);
				w->pend[pin/8] &= ~(1<<pin%8);
				w->npend--;
			}
		iunlock(&gpio);
		if(n > s - buf)
			n = s - buf;
		memmove(a, buf, n);
		free(buf);
		return n;
	}
	error(Egreg);
	return 0;
}

static long
gpiowrite(Chan *c, void *a, long n, vlong)
{
	Cmdbuf *cb;
	Watch *w;
	int i, pin, trig, pol, r;

	cb = parsecmd(a, n);
	if(waserror()){
		free(cb);
		nexterror();
	}
	switch((ulong)c->qid.path){
	case Qctl:
		if(cb->nf < 2 || !validpin(pin = strtol(cb->f[0], nil, 0)))
			error(Ebadarg);
		if(cb->nf == 4 && strcmp(cb->f[1], "int") == 0){
			if(strcmp(cb->f[2], "level") == 0)
				trig = Gpiolevel;
			else if(strcmp(cb->f[2], "edge") == 0)
				trig = Gpioedge;
			else
				error(Ebadarg);
			if(strcmp(cb->f[3], "low") == 0)
				pol = Gpiolow;
			else if(strcmp(cb->f[3], "both") == 0)
				pol = Gpioboth;
			else if(strcmp(cb->f[3], "high") == 0)
				pol = Gpiohigh;
			else
				error(Ebadarg);
			/* masked until acked */
			ilock(&gpio);
			if((r = (*gpio.c->intr)(gpio.c, pin, trig, pol)) == 0)
				gpio.use[pin] = Uint;
			iunlock(&gpio);
		} else if(cb->nf == 3 && strcmp(cb->f[1], "out") == 0){
			ilock(&gpio);
			if((r = (*gpio.c->out)(gpio.c, pin, atoi(cb->f[2]) != 0)) == 0)
				gpio.use[pin] = Uout;
			iunlock(&gpio);
		} else if(cb->nf == 2 && strcmp(cb->f[1], "in") == 0){
			ilock(&gpio);
			if((r = gpio.c->in == nil? -1: (*gpio.c->in)(gpio.c, pin)) == 0)
				gpio.use[pin] = Uin;
			iunlock(&gpio);
		} else if(cb->nf == 2 && strcmp(cb->f[1], "off") == 0){
			ilock(&gpio);
			(*gpio.c->off)(gpio.c, pin);
			gpio.use[pin] = Unused;
			iunlock(&gpio);
			r = 0;
		} else
			error(Ebadarg);
		if(r < 0)
			error("pin not available");
		break;
	case Qevent:
		w = c->aux;
		if(cb->nf < 2)
			error(Ebadarg);
		if(strcmp(cb->f[0], "watch") == 0){
			for(i = 1; i < cb->nf; i++){
				if(!validpin(pin = strtol(cb->f[i], nil, 0)))
					error(Ebadarg);
				ilock(&gpio);
				w->want[pin/8] |= 1<<pin%8;
				if(gpio.use[pin] == Uint)
					pinmask(pin, 1);	/* heard of now: unmasked */
				iunlock(&gpio);
			}
		} else if(strcmp(cb->f[0], "ack") == 0){
			for(i = 1; i < cb->nf; i++){
				if(!validpin(pin = strtol(cb->f[i], nil, 0)) || gpio.use[pin] != Uint)
					error(Ebadarg);
				ilock(&gpio);
				pinmask(pin, 1);
				iunlock(&gpio);
			}
		} else
			error(Ebadarg);
		break;
	default:
		error(Egreg);
	}
	poperror();
	free(cb);
	return n;
}

Dev pindevtab = {
	L'γ',
	"pin",

	devreset,
	devinit,
	devshutdown,
	gpioattach,
	gpiowalk,
	gpiostat,
	gpioopen,
	devcreate,
	gpioclose,
	gpioread,
	devbread,
	gpiowrite,
	devbwrite,
	devremove,
	devwstat,
};
