/* libfis: SATA command FISes and identify data (ATA8-ACS) */
#include <u.h>
#include <libc.h>
#include <fis.h>
#include <atf.h>

static void
put(ushort *id, int w, int v)
{
	uchar *p;

	p = (uchar*)(id+w);
	p[0] = v;
	p[1] = v>>8;
}

static void
name(ushort *id, int w, char *s, int n)
{
	uchar *p;
	int i;

	p = (uchar*)(id+w);
	for(i = 0; i < n; i++)
		p[i^1] = i < strlen(s) ? s[i] : ' ';
}

static void
rw(void)
{
	Sfis f;
	uchar c[Fissize];
	uvlong lba;
	int n;

	memset(&f, 0, sizeof f);
	setfissig(&f, 0x101);
	f.feat = Dlba|Dllba;
	f.udma = 5;
	memset(c, 0xee, sizeof c);
	CHECK(rwfis(&f, c, 0, 0x1234, 0x123456789abcULL) == (Pin|Pdma|P48), "a read's protocol");
	CHECK(c[0] == 0x27 && c[1] == 0x80 && c[2] == 0x25, "READ DMA EXT: %ux %ux %ux", c[0], c[1], c[2]);
	CHECK(c[7] == 0xe0, "device %ux", c[7]);
	lba = fisrw(&f, c, &n);
	CHECK(lba == 0x123456789abcULL && n == 0x1234, "lba %llux, %x sectors", lba, n);
	CHECK(c[Fissize-1] == 0, "the FIS's end is not cleared");
	lba = 0x80000000ULL;
	rwfis(&f, c, 0, 8, lba);
	CHECK(fisrw(&f, c, &n) == lba, "lba 2^31: %llux", fisrw(&f, c, &n));
	CHECK(rwfis(&f, c, 1, 8, 100) == (Pout|Pdma|P48) && c[2] == 0x35, "WRITE DMA EXT: %ux", c[2]);
	f.feat = Dlba;
	CHECK(rwfis(&f, c, 0, 8, 0x5000000) == (Pin|Pdma|P28) && c[2] == 0xc8 && c[7] == 0xe5, "READ DMA: %ux %ux", c[2], c[7]);
	f.udma = 0xff;
	CHECK(rwfis(&f, c, 1, 8, 1) == (Pout|Ppio|P28) && c[2] == 0x30, "WRITE SECTORS: %ux", c[2]);
	CHECK(flushcachefis(&f, c) == (Pnd|P28) && c[2] == 0xe7, "FLUSH CACHE: %ux", c[2]);
	f.feat |= Dllba;
	CHECK(flushcachefis(&f, c) == (Pnd|P48) && c[2] == 0xea, "FLUSH CACHE EXT: %ux", c[2]);
	identifyfis(&f, c);
	CHECK(c[2] == 0xec, "IDENTIFY: %ux", c[2]);
	setfissig(&f, 0xeb140101);
	identifyfis(&f, c);
	CHECK(c[2] == 0xa1, "IDENTIFY PACKET DEVICE: %ux", c[2]);
	c[Fsc] = 1; c[Flba0] = 1; c[Flba8] = 0x14; c[Flba16] = 0xeb;
	CHECK(fistosig(c) == 0xeb140101, "fistosig: %ux", fistosig(c));
}

static void
identify(void)
{
	ushort id[256];
	Sfis f;
	char s[41];
	vlong n;

	memset(id, 0, sizeof id);
	put(id, 49, 3<<8);
	put(id, 53, 4);
	put(id, 60, 0xffff); put(id, 61, 0x0fff);
	put(id, 82, 1);
	put(id, 83, 1<<14|1<<10|1<<3);
	put(id, 88, 0x7f);
	put(id, 100, 0x5678); put(id, 101, 0x1234); put(id, 102, 1);
	put(id, 106, 1<<14|1<<13|3);
	put(id, 209, 0x4001);
	memset(&f, 0, sizeof f);
	setfissig(&f, 0x101);
	n = idfeat(&f, id);
	CHECK(n == 0x112345678LL, "%llux sectors", n);
	CHECK((f.feat & (Dlba|Dllba|Dsmart|Dpower)) == (Dlba|Dllba|Dsmart|Dpower), "feat %ux", f.feat);
	CHECK(f.udma == 6, "udma %d", f.udma);
	CHECK(f.lsectsz == 512 && f.physshift == 3 && f.physalign == 1, "sector %ud, shift %ud, align %ud", f.lsectsz, f.physshift, f.physalign);
	put(id, 106, 1<<14|1<<12);
	put(id, 117, 2048);
	CHECK(idss(&f, id) == 4096, "4096 byte sectors: %d", idss(&f, id));
	put(id, 83, 1<<14);
	n = idfeat(&f, id);
	CHECK(n == 0x0fffffff && (f.feat & Dllba) == 0, "28 bits: %llux", n);

	name(id, 27, "QEMU HARDDISK", 40);
	idmove(s, id+27, 40);
	CHECK(strcmp(s, "QEMU HARDDISK") == 0, "'%s'", s);
	name(id, 10, "     WD-WCC4N0123456", 20);
	idmove(s, id+10, 20);
	CHECK(strcmp(s, "WD-WCC4N0123456") == 0, "blanks before a serial: '%s'", s);
	name(id, 10, "  AB", 20);
	idmove(s, id+10, 20);
	CHECK(strcmp(s, "AB") == 0, "blanks around: '%s'", s);
	name(id, 10, "", 20);
	idmove(s, id+10, 20);
	CHECK(s[0] == 0, "only blanks: '%s'", s);
	name(id, 10, "ABCDEFGHIJKLMNOPQRST", 20);
	idmove(s, id+10, 20);
	CHECK(strcmp(s, "ABCDEFGHIJKLMNOPQRST") == 0, "all 20: '%s'", s);
}

static Atfcase cases[] = {
	{"rw", "read, write, flush, identify", rw},
	{"identify", "idfeat, idss, idmove", identify},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
