/* libip (ip(2)); the kernel's IP: kernel/t_ip */
#include <u.h>
#include <libc.h>
#include <ip.h>
#include <atf.h>

static void
fmtinit(void)
{
	fmtinstall('I', eipfmt);
	fmtinstall('V', eipfmt);
	fmtinstall('E', eipfmt);
	fmtinstall('M', eipfmt);
}

static void
address(void)
{
	static struct { char *in, *out; vlong r; } t[] = {
		"1.2.3.4",			"1.2.3.4",		0x01020304,
		"255.255.255.255",		"255.255.255.255",	0xffffffffLL,
		"0.0.0.0",			"0.0.0.0",		0,
		"::",				"::",			6,
		"::1",				"::1",			6,
		"fe80::1",			"fe80::1",		6,
		"FFFF::1111",			"ffff::1111",		6,
		"ffff:0:0:0:0:0:0:1111",	"ffff::1111",		6,
		"2001:db8:1:2:3:4:5:6",		"2001:db8:1:2:3:4:5:6",	6,
		"2001:db8::",			"2001:db8::",		6,
		"1:0:0:2:0:0:0:3",		"1:0:0:2::3",		6,
		"::ffff:10.1.2.3",		"10.1.2.3",		6,	/* written as v6 */
	};
	static char *bad[] = {
		"", "x", "1.2.3.4.5", "256.1.1.1", "1:2:3", "1:2:3:4:5:6:7:8:9", "12345::", "1::2::3", "fe80::g",
	};
	uchar ip[IPaddrlen], again[IPaddrlen];
	char s[64];
	vlong r;
	int i;

	fmtinit();
	for(i = 0; i < nelem(t); i++){
		r = parseip(ip, t[i].in);
		snprint(s, sizeof s, "%I", ip);
		CHECK(strcmp(s, t[i].out) == 0, "%s: %s", t[i].in, s);
		CHECK(r == t[i].r, "%s: parseip gives %llx", t[i].in, r);
		CHECK(isv4(ip) == (strchr(t[i].out, ':') == nil), "%s: isv4", t[i].in);
		parseip(again, s);
		CHECK(ipcmp(ip, again) == 0, "%s: %s is another", t[i].in, s);
	}
	for(i = 0; i < nelem(bad); i++)
		CHECK(parseip(ip, bad[i]) == -1, "'%s' was taken: %I", bad[i], ip);
	memset(ip, 0xee, sizeof ip);
	CHECK(v4parseip(ip, "10.0.0.255") != nil && memcmp(ip, "\x0a\0\0\xff\xee", 5) == 0, "v4parseip");
	snprint(s, sizeof s, "%V", ip);
	CHECK(strcmp(s, "10.0.0.255") == 0, "%%V: %s", s);
}

static void
masks(void)
{
	uchar ip[IPaddrlen], m[IPaddrlen], n[IPaddrlen];
	char s[64], in[8];
	int i;

	fmtinit();
	for(i = 0; i <= 128; i++){
		snprint(in, sizeof in, "/%d", i);
		CHECK(parseipmask(m, in, 0) != -1, "%s refused", in);
		snprint(s, sizeof s, "%M", m);
		CHECK(strcmp(s, in) == 0, "%s: %s", in, s);
	}
	CHECK(parseipmask(m, "/129", 0) != -1 && ipcmp(m, IPallbits) == 0, "/129 is /128: %M", m);
	CHECK(parseipmask(m, "/", 0) == -1 && parseipmask(m, "/-1", 0) == -1, "/ and /-1 were taken");
	CHECK(parseipmask(m, "/24", 1) != -1, "/24 for v4");
	snprint(s, sizeof s, "%M", m);
	CHECK(strcmp(s, "/120") == 0, "/24 for v4: %s", s);
	CHECK(parseipmask(n, "255.255.255.0", 1) != -1 && ipcmp(m, n) == 0, "255.255.255.0: %M", n);

	CHECK(parseipandmask(ip, m, "10.1.2.3", "/8") != -1, "10.1.2.3/8");
	maskip(ip, m, n);
	snprint(s, sizeof s, "%I %M", n, m);
	CHECK(strcmp(s, "10.0.0.0 /104") == 0, "%s", s);
	CHECK(parseipandmask(ip, m, "2001:db8:ffff::1", "/33") != -1, "2001:db8:ffff::1/33");
	maskip(ip, m, n);
	snprint(s, sizeof s, "%I %M", n, m);
	CHECK(strcmp(s, "2001:db8:8000:: /33") == 0, "%s", s);
	CHECK(parseipandmask(ip, m, "::1", nil) != -1 && ipcmp(m, IPallbits) == 0, "no mask: %M", m);
	CHECK(parseipandmask(ip, m, "::1", "/x") == -1, "/x was taken");

	parseip(ip, "10.1.1.1");
	CHECK(memcmp(defmask(ip)+12, "\xff\0\0\0", 4) == 0, "class A: %M", defmask(ip));
	parseip(ip, "172.16.1.1");
	CHECK(memcmp(defmask(ip)+12, "\xff\xff\0\0", 4) == 0, "class B: %M", defmask(ip));
	parseip(ip, "192.168.1.1");
	CHECK(memcmp(defmask(ip)+12, "\xff\xff\xff\0", 4) == 0, "class C: %M", defmask(ip));
}

static void
conv(void)
{
	uchar v4[4], v6[IPaddrlen], e[6], b[8];
	char s[32];

	fmtinit();
	v4tov6(v6, (uchar*)"\x7f\0\0\1");
	CHECK(isv4(v6), "v4tov6: %I", v6);
	CHECK(v6tov4(v4, v6) == 0 && memcmp(v4, "\x7f\0\0\1", 4) == 0, "v6tov4: %V", v4);
	parseip(v6, "fe80::1");
	CHECK(v6tov4(v4, v6) == -1, "v6tov4 of fe80::1");
	CHECK(equivip4((uchar*)"abcd", (uchar*)"abcd") && !equivip4((uchar*)"abcd", (uchar*)"abce"), "equivip4");
	CHECK(equivip6(v6, v6) && !equivip6(v6, IPnoaddr), "equivip6");
	CHECK(ISIPV6LINKLOCAL(v6) && !ISIPV6MCAST(v6), "link local");

	CHECK(parseether(e, "00163eAbcD01") == 0 && memcmp(e, "\0\x16\x3e\xab\xcd\1", 6) == 0, "parseether");
	snprint(s, sizeof s, "%E", e);
	CHECK(strcmp(s, "00163eabcd01") == 0, "%%E: %s", s);
	CHECK(parseether(e, "0:16:3e:ab:c:01") == 0 && memcmp(e, "\0\x16\x3e\xab\x0c\1", 6) == 0, "parseether of single digits");
	CHECK(parseether(e, "0:0:0:0:0:1") == 0 && memcmp(e, "\0\0\0\0\0\1", 6) == 0, "a last byte of one digit");
	CHECK(parseether(e, "0:0:0:0:0:1x") < 0 && parseether(e, "00163eabcd0") < 0, "half a last byte");
	memset(e, 0xee, 6);
	CHECK(v4parseip(e, "10.1.256.1")[0] == '1' && memcmp(e, "\0\0\0\0\xee\xee", 6) == 0, "v4parseip leaves something after an error");
	CHECK(parseether(e, "00163eabcd") < 0, "a short ethernet address");
	CHECK(parseether(e, "00163eabcdxx") < 0, "a bad ethernet address");

	memset(b, 0, sizeof b);
	hnputs(b+1, 0xfedc);
	CHECK(memcmp(b, "\0\xfe\xdc\0", 4) == 0 && nhgets(b+1) == 0xfedc, "hnputs");
	hnputl(b+1, 0xfedcba98U);
	CHECK(memcmp(b, "\0\xfe\xdc\xba\x98\0", 6) == 0 && nhgetl(b+1) == 0xfedcba98U, "hnputl");
	hnputv(b, 0xfedcba9876543210ULL);
	CHECK(memcmp(b, "\xfe\xdc\xba\x98\x76\x54\x32\x10", 8) == 0 && nhgetv(b) == 0xfedcba9876543210ULL, "hnputv");
}

static void
sum(void)
{
	/* RFC 1071's example; the header of an IP packet with its sum */
	static uchar rfc[] = {0x00, 0x01, 0xf2, 0x03, 0xf4, 0xf5, 0xf6, 0xf7};
	static uchar hdr[] = {0x45, 0, 0, 0x73, 0, 0, 0x40, 0, 0x40, 0x11, 0xb8, 0x61, 0xc0, 0xa8, 0, 1, 0xc0, 0xa8, 0, 0xc7};
	uchar buf[2100], *p;
	ulong want;
	int i, j, n, bad;

	CHECK(ptclbsum(rfc, sizeof rfc) == 0xddf2, "RFC 1071: %ux", ptclbsum(rfc, sizeof rfc));
	CHECK(ptclbsum(hdr, sizeof hdr) == 0xffff, "a header with its sum: %ux", ptclbsum(hdr, sizeof hdr));
	srand(1);
	for(i = 0; i < sizeof buf; i++)
		buf[i] = rand();
	bad = 0;
	for(i = 0; i < 4000; i++){
		p = buf + nrand(16);
		n = i < 100 ? i : nrand(2000);
		want = 0;
		for(j = 0; j < n; j++)
			want += j&1 ? p[j] : p[j]<<8;
		while(want>>16)
			want = (want&0xffff) + (want>>16);
		if(ptclbsum(p, n) != want)
			bad++;
	}
	CHECK(bad == 0, "%d of 4000 sums wrong", bad);
}

static void
ifcs(void)
{
	Ipifc *i, *list;
	Iplifc *l;
	uchar ip[IPaddrlen], me[IPaddrlen], a[IPaddrlen];
	int n;

	fmtinit();
	parseip(ip, "127.0.0.1");
	list = readipifc("/net", nil, -1);
	REQUIRE(list != nil, "readipifc: %r");
	l = nil;
	n = 0;
	for(i = list; i != nil; i = i->next){
		n++;
		if(l == nil && (l = iplocalonifc(i, ip)) != nil){
			CHECK(ipcmp(l->ip, ip) == 0, "iplocalonifc: %I", l->ip);
			maskip(l->ip, l->mask, a);
			CHECK(ipcmp(l->net, a) == 0, "net %I", l->net);
			CHECK(i->mtu > 0, "mtu %d", i->mtu);
			parseip(a, "127.0.0.77");
			CHECK((ipremoteonifc(i, a) != nil) == (memcmp(l->mask+12, "\xff\xff\xff\xff", 4) != 0),
				"ipremoteonifc with the mask %M", l->mask);
			parseip(a, "192.0.2.1");
			CHECK(iplocalonifc(i, a) == nil && ipremoteonifc(i, a) == nil, "192.0.2.1 on the loopback");
		}
	}
	CHECK(l != nil, "no interface of %d has 127.0.0.1", n);
	CHECK(readipifc("/net", list, 9999) == nil, "interface 9999");
	if(myipaddr(me, "/net") == 0)
		CHECK(isv4(me) || ipcmp(me, IPnoaddr) != 0, "myipaddr gives no address");
	CHECK(myetheraddr(ip, "/no/such/dev") < 0, "myetheraddr of nothing");
}

static Atfcase cases[] = {
	{"address", "parseip, %I", address},
	{"masks", "parseipmask, parseipandmask, %M, defmask", masks},
	{"conv", "v4 and v6, ethernet, big-endian integers", conv},
	{"sum", "ptclbsum", sum},
	{"ifcs", "readipifc", ifcs, 0, "net=loopback"},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
