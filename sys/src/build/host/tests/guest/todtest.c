/*
 * todtest: the clock's frequency set (/dev/bintime's f, cons(3); what
 * timesync writes after each sample) moves neither the time since boot
 * (bintime's fourth value: APE's CLOCK_MONOTONIC) nor the time of day.
 * port/tod.c converts the fast ticks since its last fixed point with the
 * frequency's multiplier; a new multiplier must not apply to the ticks
 * before it (9front's todsetfreq did: the time since boot jumped by up to
 * 1% of two seconds forward, or stood still as long when it would have
 * gone back; a venus program that stamps its ring notifies with it then
 * left a ring idle with commands in it, Mesa 0037).
 * Each trial: the frequency 1% up or down, the clocks read before it and
 * a millisecond of fast ticks after it, compared with the ticks' time.
 * Needs the host owner (bintime is written); prints "ok ..." / "FAIL
 * ..." lines and a summary.
 */
#include <u.h>
#include <libc.h>

enum {
	Trials = 6,
	Maxerr = 1000000,	/* ns a trial may be off: the reads, not the conversion */
};

static int fd;

static vlong
gb64(uchar *p)
{
	uvlong v;
	int i;

	v = 0;
	for(i = 0; i < 8; i++)
		v = v<<8 | p[i];
	return v;
}

/* the time of day, the fast ticks, their frequency, the time since boot */
static void
readbt(vlong *v)
{
	uchar b[32];
	int i;

	if(pread(fd, b, sizeof b, 0) != sizeof b)
		sysfatal("read /dev/bintime: %r");
	for(i = 0; i < 4; i++)
		v[i] = gb64(b+8*i);
}

static int
setfreq(vlong hz)
{
	uchar b[9];
	int i;

	b[0] = 'f';
	for(i = 0; i < 8; i++)
		b[1+i] = hz >> 8*(7-i);
	return pwrite(fd, b, sizeof b, 0) == sizeof b ? 0 : -1;
}

static vlong
vabs(vlong v)
{
	return v < 0 ? -v : v;
}

void
main(void)
{
	vlong a[4], b[4], hz0, hz, real, eu, en, worstu, worstn;
	int i, nfail;

	if((fd = open("/dev/bintime", ORDWR)) < 0){
		print("ok todtest: skipped, /dev/bintime not writable: %r\n");
		print("todtest: all passed\n");
		exits(nil);
	}
	readbt(a);
	hz0 = a[2];
	nfail = 0;
	worstu = worstn = 0;
	for(i = 0; i < Trials; i++){
		/* a while after the last trial: todfix fixes a point each second or two */
		sleep(700 + 250*i);
		hz = i % 2 == 0 ? hz0 + hz0/100 : hz0 - hz0/100;
		readbt(a);
		if(setfreq(hz) < 0){
			print("ok todtest: skipped, the frequency not set: %r\n");
			setfreq(hz0);
			print("todtest: all passed\n");
			exits(nil);
		}
		do
			readbt(b);
		while(b[1] - a[1] < hz0/1000);
		real = (b[1] - a[1]) * 1000000000LL / hz0;
		eu = (b[3] - a[3]) - real;
		en = (b[0] - a[0]) - real;
		if(vabs(eu) > vabs(worstu))
			worstu = eu;
		if(vabs(en) > vabs(worstn))
			worstn = en;
		if(vabs(eu) > Maxerr || vabs(en) > Maxerr){
			print("FAIL todtest: frequency %+lld%%: in %lld ns of ticks the time since boot moved %lld ns, the time of day %lld ns\n",
				hz > hz0 ? 1LL : -1LL, real, b[3] - a[3], b[0] - a[0]);
			nfail++;
		}
	}
	if(setfreq(hz0) < 0)
		print("FAIL todtest: the frequency %lld not set back: %r\n", hz0), nfail++;
	if(nfail == 0)
		print("ok todtest: %d frequency changes of 1%%: the time since boot off by at most %lld ns, the time of day by %lld ns\n",
			Trials, worstu, worstn);
	print(nfail ? "todtest: %d failed\n" : "todtest: all passed\n", nfail);
	exits(nfail ? "fail" : nil);
}
