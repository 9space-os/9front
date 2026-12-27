/* libsec (sechash(2), aes(2), des(2), rsa(2), ec(2), ...) against secvec.py's answers; more in 9front/t_lib */
#include <u.h>
#include <libc.h>
#include <mp.h>
#include <libsec.h>
#include <atf.h>
#include "secvec.h"

static uchar data[1000], key[64], iv[16];

static void
init(void)
{
	int i;

	for(i = 0; i < sizeof data; i++)
		data[i] = i*i + i/7;
	for(i = 0; i < sizeof key; i++)
		key[i] = i+1;
	for(i = 0; i < sizeof iv; i++)
		iv[i] = 0xa0+i;
}

static void
hashes(void)
{
	static struct { char *name; DigestState *(*fn)(uchar*, ulong, uchar*, DigestState*); uchar *want; int n; } t[] = {
		{"md5", md5, v_md5, sizeof v_md5},
		{"sha1", sha1, v_sha1, sizeof v_sha1},
		{"sha2_224", sha2_224, v_sha224, sizeof v_sha224},
		{"sha2_256", sha2_256, v_sha256, sizeof v_sha256},
		{"sha2_384", sha2_384, v_sha384, sizeof v_sha384},
		{"sha2_512", sha2_512, v_sha512, sizeof v_sha512},
		{"ripemd160", ripemd160, v_ripemd160, sizeof v_ripemd160},
	};
	DigestState *s;
	uchar d[64];
	int i, j, n;

	init();
	for(i = 0; i < nelem(t); i++){
		t[i].fn(data, sizeof data, d, nil);
		CHECK(memcmp(d, t[i].want, t[i].n) == 0, "%s", t[i].name);
		/* in pieces of any size */
		s = nil;
		for(j = 0; j < sizeof data; j += n){
			n = 1 + j%170;
			if(n > sizeof data - j)
				n = sizeof data - j;
			s = t[i].fn(data+j, n, nil, s);
		}
		t[i].fn(nil, 0, d, s);
		CHECK(memcmp(d, t[i].want, t[i].n) == 0, "%s in pieces", t[i].name);
	}
	hmac_sha2_256(data, sizeof data, key, sizeof key, d, nil);
	CHECK(memcmp(d, v_hmac, 32) == 0, "hmac_sha2_256");
}

static void
ciphers(void)
{
	AESstate a, b;
	DESstate d;
	DES3state d3;
	static struct { int n; uchar *want; } t[] = {{16, v_aescbc128}, {24, v_aescbc192}, {32, v_aescbc256}};
	uchar buf[512], out[512];
	int i;

	init();
	for(i = 0; i < nelem(t); i++){
		memmove(buf, data, 320);
		setupAESstate(&a, key, t[i].n, iv);
		aesCBCencrypt(buf, 160, &a);
		aesCBCencrypt(buf+160, 160, &a);
		CHECK(memcmp(buf, t[i].want, 320) == 0, "aesCBCencrypt, %d bit", t[i].n*8);
		setupAESstate(&a, key, t[i].n, iv);
		aesCBCdecrypt(buf, 320, &a);
		CHECK(memcmp(buf, data, 320) == 0, "aesCBCdecrypt, %d bit", t[i].n*8);
	}
	setupAESstate(&a, key+16, 16, nil);
	setupAESstate(&b, key, 16, nil);
	aes_xts_encrypt(&a, &b, 5, data, out, 512);
	CHECK(memcmp(out, v_aesxts, 512) == 0, "aes_xts_encrypt");
	aes_xts_decrypt(&a, &b, 5, out, buf, 512);
	CHECK(memcmp(buf, data, 512) == 0, "aes_xts_decrypt");

	memmove(buf, data, 320);
	setupDESstate(&d, key, iv);
	desCBCencrypt(buf, 320, &d);
	CHECK(memcmp(buf, v_descbc, 320) == 0, "desCBCencrypt");
	setupDESstate(&d, key, iv);
	desCBCdecrypt(buf, 320, &d);
	CHECK(memcmp(buf, data, 320) == 0, "desCBCdecrypt");
	setupDES3state(&d3, (uchar(*)[8])key, iv);
	des3CBCencrypt(buf, 320, &d3);
	CHECK(memcmp(buf, v_des3cbc, 320) == 0, "des3CBCencrypt");
	setupDES3state(&d3, (uchar(*)[8])key, iv);
	des3CBCdecrypt(buf, 320, &d3);
	CHECK(memcmp(buf, data, 320) == 0, "des3CBCdecrypt");
}

static void
kdfs(void)
{
	uchar d[80];
	char *e;

	init();
	hkdf_x(key, 20, (uchar*)"info", 4, key+20, 30, d, 80, hmac_sha2_256, SHA2_256dlen);
	CHECK(memcmp(d, v_hkdf, 80) == 0, "hkdf_x");
	pbkdf2_x((uchar*)"password", 8, (uchar*)"salt", 4, 1000, d, 50, hmac_sha2_256, SHA2_256dlen);
	CHECK(memcmp(d, v_pbkdf2, 50) == 0, "pbkdf2_x");
	e = scrypt((uchar*)"password", 8, (uchar*)"NaCl", 4, 1024, 8, 2, d, 64);
	CHECK(e == nil && memcmp(d, v_scrypt, 64) == 0, "scrypt: %s", e);
}

static void
curve(char *name, void (*dominit)(mpint*, mpint*, mpint*, mpint*, mpint*, mpint*, mpint*),
	uchar *pub, int npub, uchar *sig, int nsig, uchar *cert, int ncert)
{
	ECdomain dom, cdom;
	ECpub *p, *c;
	ECpriv *k;
	mpint *r, *s;
	uchar md[32], b[200];
	char cn[100], *e;
	int n;

	sha2_256(data, sizeof data, md, nil);
	ecdominit(&dom, dominit);
	p = ecdecodepub(&dom, pub, npub);
	REQUIRE(p != nil, "%s: ecdecodepub", name);
	CHECK(ecencodepub(&dom, p, b, sizeof b) == npub && memcmp(b, pub, npub) == 0, "%s: ecencodepub", name);
	r = betomp(sig, nsig/2, nil);
	s = betomp(sig+nsig/2, nsig/2, nil);
	CHECK(ecdsaverify(&dom, p, md, 32, r, s), "%s: a good signature", name);
	md[5] ^= 1;
	CHECK(!ecdsaverify(&dom, p, md, 32, r, s), "%s: another digest", name);
	md[5] ^= 1;
	k = ecgen(&dom, nil);
	REQUIRE(k != nil, "%s: ecgen", name);
	for(n = 0; n < 5; n++){
		ecdsasign(&dom, k, md, 32, r, s);
		if(!ecdsaverify(&dom, (ECpub*)k, md, 32, r, s))
			break;
	}
	CHECK(n == 5, "%s: its own signature %d", name, n);
	CHECK(!ecdsaverify(&dom, p, md, 32, r, s), "%s: with another's key", name);
	memmove(b, pub, npub);
	b[npub-1] ^= 1;
	CHECK(ecdecodepub(&dom, b, npub) == nil, "%s: a point off the curve was taken", name);

	c = X509toECpub(cert, ncert, cn, sizeof cn, &cdom);
	REQUIRE(c != nil, "%s: X509toECpub", name);
	CHECK(cistrncmp(cn, name, 4) == 0, "%s: the subject is %s", name, cn);
	e = X509ecdsaverify(cert, ncert, &cdom, c);
	CHECK(e == nil, "%s: X509ecdsaverify: %s", name, e);
	cert[ncert-3] ^= 1;
	CHECK(X509ecdsaverify(cert, ncert, &cdom, c) != nil, "%s: a changed certificate", name);
}

static void
ec(void)
{
	init();
	curve("p256", secp256r1, v_p256pub, sizeof v_p256pub, v_p256sig, sizeof v_p256sig, v_p256cert, sizeof v_p256cert);
	curve("p384", secp384r1, v_p384pub, sizeof v_p384pub, v_p384sig, sizeof v_p384sig, v_p384cert, sizeof v_p384cert);
}

static void
rsa(void)
{
	RSApub *p;
	RSApriv *k;
	uchar md[32], b[3000], *c;
	char cn[100], *e;
	ulong valid[2];
	mpint *m, *x;
	int n;

	init();
	p = X509toRSApub(v_rsacert, sizeof v_rsacert, cn, sizeof cn);
	REQUIRE(p != nil, "X509toRSApub");
	CHECK(strncmp(cn, "rsa.example", 11) == 0, "the subject is %s", cn);
	e = X509rsaverify(v_rsacert, sizeof v_rsacert, p);
	CHECK(e == nil, "X509rsaverify: %s", e);
	sha2_256(data, sizeof data, md, nil);
	e = X509rsaverifydigest(v_rsasig, sizeof v_rsasig, md, 32, p);
	CHECK(e == nil, "X509rsaverifydigest: %s", e);
	md[0] ^= 1;
	CHECK(X509rsaverifydigest(v_rsasig, sizeof v_rsasig, md, 32, p) != nil, "another digest");
	k = asn1toRSApriv(v_rsakey, sizeof v_rsakey);
	REQUIRE(k != nil, "asn1toRSApriv");
	n = asn1encodeRSApriv(k, b, sizeof b);
	CHECK(n == sizeof v_rsakey && memcmp(b, v_rsakey, n) == 0, "asn1encodeRSApriv: %d bytes of %d", n, (int)sizeof v_rsakey);
	m = betomp(data+1, 200, nil);
	x = rsadecrypt(k, rsaencrypt(p, m, nil), nil);
	CHECK(mpcmp(m, x) == 0, "rsadecrypt of rsaencrypt");
	/* a certificate of its own */
	valid[0] = time(nil);
	valid[1] = valid[0]+86400;
	c = X509rsagen(k, "CN=own.example", valid, &n);
	REQUIRE(c != nil, "X509rsagen: %r");
	p = X509toRSApub(c, n, cn, sizeof cn);
	CHECK(p != nil && strncmp(cn, "own.example", 11) == 0 && X509rsaverify(c, n, p) == nil, "X509rsagen's certificate, for %s", cn);
}

/* what is not a certificate */
static void
rubbish(void)
{
	uchar *b;
	int i, j, n;
	char cn[100];
	RSApub *p;

	n = sizeof v_rsacert;
	b = malloc(n);
	srand(3);
	for(i = 0; i < n; i++)
		if(X509toRSApub(v_rsacert, i, cn, sizeof cn) != nil)
			break;
	CHECK(i == n, "a certificate of %d of %d bytes was taken", i, n);
	for(i = 0; i < 3000; i++){
		memmove(b, v_rsacert, n);
		for(j = 0; j < 3; j++)
			b[nrand(n)] = nrand(256);
		p = X509toRSApub(b, n, cn, sizeof cn);
		if(p != nil){
			X509rsaverify(b, n, p);
			rsapubfree(p);
		}
	}
	atfcheck("3000 damaged certificates", 1, nil);
}

static Atfcase cases[] = {
	{"hashes", "digests, also in pieces, hmac", hashes},
	{"ciphers", "AES CBC and XTS, DES, 3DES", ciphers},
	{"kdfs", "hkdf, pbkdf2, scrypt", kdfs},
	{"ec", "ECDSA, certificates of P-256 and P-384", ec, 120},
	{"rsa", "RSA, X.509", rsa, 120},
	{"rubbish", "damaged certificates", rubbish, 120},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
