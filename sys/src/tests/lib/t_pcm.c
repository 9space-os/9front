/* libpcm: audio(3)'s formats and their conversion */
#include <u.h>
#include <libc.h>
#include <pcm.h>
#include <atf.h>

static void
desc(void)
{
	static char *ok[] = {"s16c2r44100", "s8c1r8000", "u8c1r8000", "S24c2r48000", "s32c2r96000", "f32c2r48000", "f64c1r1", "a8c1r8000", "µ8c1r8000"};
	static char *bad[] = {"", "s16", "s16c2", "s16c0r44100", "s16c2r0", "s33c2r44100", "s0c2r44100", "f16c2r44100", "a16c1r8000", "x16c2r44100", "s16c-1r44100"};
	Pcmdesc d;
	char s[64];
	int i;

	fmtinstall('P', pcmdescfmt);
	for(i = 0; i < nelem(ok); i++){
		CHECK(mkpcmdesc(ok[i], &d) == 0, "%s: %r", ok[i]);
		snprint(s, sizeof s, "%P", d);
		CHECK(strcmp(s, ok[i]) == 0, "%s came out as %s", ok[i], s);
	}
	for(i = 0; i < nelem(bad); i++)
		CHECK(mkpcmdesc(bad[i], &d) < 0, "'%s' was taken", bad[i]);
	CHECK(mkpcmdesc("s24c2r48000", &d) == 0 && d.framesz == 6, "a frame of s24c2: %d", d.framesz);
	snprint(s, sizeof s, "%P", pcmdescdef);
	CHECK(strcmp(s, "s16c2r44100") == 0, "the default: %s", s);
}

/* n bytes from one format to another */
static int
conv(char *from, char *to, void *in, int n, uchar *out, int max)
{
	Pcmdesc a, b;
	Pcmconv *c;
	int r;

	if(mkpcmdesc(from, &a) < 0 || mkpcmdesc(to, &b) < 0)
		atffail("%s or %s: %r", from, to);
	c = allocpcmconv(&a, &b);
	REQUIRE(c != nil, "allocpcmconv %s %s: %r", from, to);
	r = pcmratio(c, n);
	REQUIRE(r <= max, "pcmratio %s %s: %d", from, to, r);
	r = pcmconv(c, in, out, n);
	freepcmconv(c);
	return r;
}

static void
formats(void)
{
	static char *f[] = {"s16c1r8000", "S16c1r8000", "u16c1r8000", "U16c1r8000", "s24c1r8000", "S24c1r8000", "s32c1r8000", "f32c1r8000", "f64c1r8000"};
	uchar mid[8*256+64], out[8*256+64];	/* pcmratio adds a little */
	short in[256], *s;
	int i, j, n, m, bad;

	for(i = 0; i < 256; i++)
		in[i] = (i-128)*250;
	for(j = 0; j < nelem(f); j++){
		n = conv("s16c1r8000", f[j], in, sizeof in, mid, sizeof mid);
		m = conv(f[j], "s16c1r8000", mid, n, out, sizeof out);
		CHECK(m == sizeof in, "%s: %d bytes, then %d", f[j], n, m);
		s = (short*)out;
		bad = 0;
		for(i = 0; i < 256; i++)
			if(s[i]-in[i] > 2 || in[i]-s[i] > 2)
				bad++;
		CHECK(bad == 0, "%s: %d of 256 samples, [0] %d [255] %d", f[j], bad, s[0], s[255]);
	}
}

static void
channels(void)
{
	short in[64], out[256];
	int i, n, bad;

	for(i = 0; i < 64; i++)
		in[i] = i*100;
	n = conv("s16c1r8000", "s16c2r8000", in, sizeof in, (uchar*)out, sizeof out);
	CHECK(n == 2*sizeof in, "one to two: %d bytes", n);
	bad = 0;
	for(i = 0; i < 64; i++)
		if(out[2*i]-in[i] > 2 || in[i]-out[2*i] > 2 || out[2*i] != out[2*i+1])
			bad++;
	CHECK(bad == 0, "one to two: %d of 64", bad);
}

/* a tone through another rate keeps its length and its zero crossings */
static void
rates(void)
{
	static short in[8000], out[50000];
	static int rate[] = {8000, 11025, 16000, 44100};
	char to[32];
	int i, j, n, z, max;

	for(i = 0; i < 8000; i++)
		in[i] = 10000*sin(2*PI*200*i/8000);
	for(j = 0; j < nelem(rate); j++){
		snprint(to, sizeof to, "s16c1r%d", rate[j]);
		n = conv("s16c1r8000", to, in, sizeof in, (uchar*)out, sizeof out)/2;
		CHECK(abs(n-rate[j]) < rate[j]/50, "to %d: %d samples of a second", rate[j], n);
		z = max = 0;
		for(i = 1; i < n; i++){
			if((out[i-1] < 0) != (out[i] < 0))
				z++;
			if(out[i] > max)
				max = out[i];
		}
		CHECK(z >= 392 && z <= 402, "to %d: %d zero crossings of 200 Hz", rate[j], z);
		/* the resampling filter takes a decibel, room for what overshoots */
		CHECK(max > 8700 && max < 11000, "to %d: the loudest %d", rate[j], max);
	}
}

static Atfcase cases[] = {
	{"desc", "mkpcmdesc and its format", desc},
	{"formats", "s16 to each format and back", formats},
	{"channels", "one to two", channels},
	{"rates", "a tone at other rates", rates},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
