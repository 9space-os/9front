#include <u.h>
#include <libc.h>
#include <mp.h>
#include <libsec.h>

/*
 * X509verifychain: is a TLS server's certificate good for a name, by a chain
 * of signatures from a list of trusted CAs (rfc5280, rfc9525)?
 *
 * The certificates are read here by a strict DER reader and not by x509.c's
 * BER one: names, algorithms and the signed part are compared and hashed as
 * the bytes they came in, and nothing is allocated for what a server sends.
 *
 * Not done: revocation (CRL, OCSP), policies, RSA-PSS and P-521 signatures.
 */

typedef struct Der Der;
typedef struct Cert Cert;
typedef struct Search Search;
typedef struct Sigalg Sigalg;

enum {
	Maxchain	= 16,	/* certificates of the server's looked at */
	Maxpath		= 8,	/* in a path, the CA's included */
	Maxsigs		= 64,	/* signatures checked for one answer */
	Maxname		= 256,

	Minrsa		= 2048,	/* bits */
	Maxrsa		= 8192,

	/* tags, as the byte they are */
	Tbool	= 0x01,
	Tint	= 0x02,
	Tbits	= 0x03,
	Toctets	= 0x04,
	Toid	= 0x06,
	Tutc	= 0x17,
	Ttime	= 0x18,
	Tseq	= 0x30,

	/* GeneralName */
	Ndns	= 0x82,
	Ndir	= 0xa4,
	Nip	= 0x87,

	Ucertsign = 0x04,	/* keyUsage's first byte */
};

struct Der {
	uchar	*p;
	uchar	*e;
};

struct Cert {
	Der	raw;
	Der	tbs;		/* what is signed, with its tag */
	Der	alg;
	Der	sig;
	Der	issuer;		/* the names: the contents of their SEQUENCE */
	Der	subject;
	Der	keyalg;
	Der	key;
	Der	alt;		/* subjectAltName */
	Der	limits;		/* nameConstraints */
	char	from[16];	/* yyyymmddhhmmss */
	char	to[16];
	int	version;
	int	isca;
	int	pathlen;	/* -1: any */
	int	usage;		/* -1: any */
	int	server;		/* extKeyUsage allows a TLS server */
};

struct Search {
	Cert	chain[Maxchain];
	int	nchain;
	PEMChain *roots;
	Cert	root;		/* the one looked at; a path ends with it */
	Cert	*path[Maxpath];
	int	nsig;
	char	now[16];
	char	host[Maxname];
	uchar	ip[16];
	int	nip;		/* 0: host is a name */
	char	err[ERRMAX];
};

struct Sigalg {
	uchar	oid[9];
	int	noid;
	int	rsa;
	DigestState *(*fun)(uchar*, ulong, uchar*, DigestState*);
	int	dlen;
};

/* no MD5, no SHA-1 */
static Sigalg sigalgs[] = {
	{{0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0b}, 9, 1, sha2_256, SHA2_256dlen},
	{{0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0c}, 9, 1, sha2_384, SHA2_384dlen},
	{{0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x0d}, 9, 1, sha2_512, SHA2_512dlen},
	{{0x2a,0x86,0x48,0xce,0x3d,0x04,0x03,0x02}, 8, 0, sha2_256, SHA2_256dlen},
	{{0x2a,0x86,0x48,0xce,0x3d,0x04,0x03,0x03}, 8, 0, sha2_384, SHA2_384dlen},
	{{0x2a,0x86,0x48,0xce,0x3d,0x04,0x03,0x04}, 8, 0, sha2_512, SHA2_512dlen},
};

static uchar oidrsa[] = {0x2a,0x86,0x48,0x86,0xf7,0x0d,0x01,0x01,0x01};
static uchar oidec[] = {0x2a,0x86,0x48,0xce,0x3d,0x02,0x01};
static uchar oidp256[] = {0x2a,0x86,0x48,0xce,0x3d,0x03,0x01,0x07};
static uchar oidp384[] = {0x2b,0x81,0x04,0x00,0x22};
static uchar oidserver[] = {0x2b,0x06,0x01,0x05,0x05,0x07,0x03,0x01};
static uchar oidanyuse[] = {0x55,0x1d,0x25,0x00};

static void seterr(Search*, char*, ...);
#pragma varargck argpos seterr 2

static void
seterr(Search *s, char *fmt, ...)
{
	va_list arg;

	va_start(arg, fmt);
	vseprint(s->err, s->err+sizeof(s->err), fmt, arg);
	va_end(arg);
}

/* ---- DER ---- */

static int
derlen(Der *d)
{
	return d->e - d->p;
}

static int
dereq(Der *a, Der *b)
{
	return derlen(a) == derlen(b) && memcmp(a->p, b->p, derlen(a)) == 0;
}

static int
deris(Der *d, uchar *p, int n)
{
	return derlen(d) == n && memcmp(d->p, p, n) == 0;
}

/* the next element's tag, -1 at the end */
static int
dertag(Der *d)
{
	return d->p < d->e? d->p[0]: -1;
}

/*
 * Take the next element, which must have the tag, off d: its contents to v,
 * all of it to raw (each may be nil). Definite lengths in their shortest form.
 */
static int
derget(Der *d, int tag, Der *v, Der *raw)
{
	uchar *p;
	ulong n;
	int i;

	p = d->p;
	if(d->e - p < 2 || *p++ != tag)
		return -1;
	n = *p++;
	if(n & 0x80){
		i = n & 0x7f;
		if(i < 1 || i > 3 || d->e - p < i || p[0] == 0)
			return -1;
		for(n = 0; i > 0; i--)
			n = n<<8 | *p++;
		if(n < 0x80)
			return -1;
	}
	if(n > d->e - p)
		return -1;
	if(v != nil){
		v->p = p;
		v->e = p+n;
	}
	if(raw != nil){
		raw->p = d->p;
		raw->e = p+n;
	}
	d->p = p+n;
	return 0;
}

/* a BIT STRING of whole bytes */
static int
derbytes(Der *d, Der *v)
{
	if(derget(d, Tbits, v, nil) < 0 || derlen(v) < 1 || v->p[0] != 0)
		return -1;
	v->p++;
	return 0;
}

static int
derbool(Der *d, int *b)
{
	Der v;

	if(derget(d, Tbool, &v, nil) < 0 || derlen(&v) != 1)
		return -1;
	*b = v.p[0] != 0;
	return 0;
}

/* UTCTime or GeneralizedTime as yyyymmddhhmmss, which compares as a string */
static int
dertime(Der *d, char *t)
{
	Der v;
	int i, n;

	switch(dertag(d)){
	default:
		return -1;
	case Tutc:
		if(derget(d, Tutc, &v, nil) < 0 || derlen(&v) != 13)
			return -1;
		strcpy(t, v.p[0] >= '5'? "19": "20");
		break;
	case Ttime:
		if(derget(d, Ttime, &v, nil) < 0 || derlen(&v) != 15)
			return -1;
		t[0] = 0;
		break;
	}
	n = derlen(&v) - 1;
	if(v.p[n] != 'Z')
		return -1;
	for(i = 0; i < n; i++)
		if(v.p[i] < '0' || v.p[i] > '9')
			return -1;
	i = strlen(t);
	memmove(t+i, v.p, n);
	t[i+n] = 0;
	return 0;
}

/* seconds since 1970 in the same form */
static void
timestr(char *t, int nt, vlong when)
{
	long day, sec, era, doe, yoe, doy, mp, y, m;

	day = when / 86400 + 719468;	/* from March 1st of the year 0 */
	sec = when % 86400;
	era = day / 146097;
	doe = day % 146097;
	yoe = (doe - doe/1460 + doe/36524 - doe/146096) / 365;
	doy = doe - (365*yoe + yoe/4 - yoe/100);
	mp = (5*doy + 2) / 153;
	m = mp < 10? mp+3: mp-9;
	y = yoe + era*400 + (m <= 2);
	snprint(t, nt, "%.4ld%.2ld%.2ld%.2ld%.2ld%.2ld", y, m, doy - (153*mp + 2)/5 + 1,
		sec/3600, sec/60%60, sec%60);
}

/* ---- certificates ---- */

static int
extension(Cert *c, int id, Der *x)
{
	Der s, v;

	switch(id){
	default:
		return 0;
	case 32:	/* the policies: nobody here asks for one */
	case 33:
	case 36:
	case 54:
		return 1;
	case 15:	/* keyUsage */
		if(derget(x, Tbits, &v, nil) < 0 || x->p != x->e || derlen(&v) < 1)
			return -1;
		c->usage = derlen(&v) > 1? v.p[1]: 0;
		return 1;
	case 17:	/* subjectAltName */
		if(derget(x, Tseq, &c->alt, nil) < 0 || x->p != x->e)
			return -1;
		return 1;
	case 19:	/* basicConstraints */
		if(derget(x, Tseq, &s, nil) < 0 || x->p != x->e)
			return -1;
		if(dertag(&s) == Tbool && derbool(&s, &c->isca) < 0)
			return -1;
		if(dertag(&s) == Tint){
			if(derget(&s, Tint, &v, nil) < 0 || derlen(&v) < 1 || v.p[0] & 0x80)
				return -1;
			c->pathlen = derlen(&v) > 1? Maxpath: v.p[0];
		}
		return s.p == s.e? 1: -1;
	case 30:	/* nameConstraints */
		if(derget(x, Tseq, &c->limits, nil) < 0 || x->p != x->e)
			return -1;
		return 1;
	case 37:	/* extKeyUsage */
		if(derget(x, Tseq, &s, nil) < 0 || x->p != x->e)
			return -1;
		c->server = 0;
		while(s.p < s.e){
			if(derget(&s, Toid, &v, nil) < 0)
				return -1;
			if(deris(&v, oidserver, sizeof(oidserver)) || deris(&v, oidanyuse, sizeof(oidanyuse)))
				c->server = 1;
		}
		return 1;
	}
}

static int
extensions(Cert *c, Der *d)
{
	Der l, x, oid, v;
	uvlong seen;
	int critical, id;

	if(derget(d, Tseq, &l, nil) < 0 || d->p != d->e)
		return -1;
	seen = 0;
	while(l.p < l.e){
		critical = 0;
		if(derget(&l, Tseq, &x, nil) < 0
		|| derget(&x, Toid, &oid, nil) < 0
		|| dertag(&x) == Tbool && derbool(&x, &critical) < 0
		|| derget(&x, Toctets, &v, nil) < 0
		|| x.p != x.e)
			return -1;
		id = -1;
		if(derlen(&oid) == 3 && oid.p[0] == 0x55 && oid.p[1] == 0x1d && oid.p[2] < 64){
			id = oid.p[2];
			if(seen & 1ULL<<id)
				return -1;
			seen |= 1ULL<<id;
		}
		switch(extension(c, id, &v)){
		case -1:
			return -1;
		case 0:
			if(critical)
				return -1;	/* must not be used by one who does not know it */
		}
	}
	return 0;
}

static int
parsecert(Cert *c, uchar *p, int n)
{
	Der d, cert, tbs, v, x;

	memset(c, 0, sizeof(*c));
	c->pathlen = -1;
	c->usage = -1;
	c->server = 1;
	c->version = 1;
	if(p == nil || n <= 0)
		return -1;
	d.p = p;
	d.e = p+n;
	c->raw = d;
	if(derget(&d, Tseq, &cert, nil) < 0 || d.p != d.e
	|| derget(&cert, Tseq, &tbs, &c->tbs) < 0
	|| derget(&cert, Tseq, &c->alg, nil) < 0
	|| derbytes(&cert, &c->sig) < 0
	|| cert.p != cert.e)
		return -1;

	if(dertag(&tbs) == 0xa0){
		if(derget(&tbs, 0xa0, &v, nil) < 0
		|| derget(&v, Tint, &x, nil) < 0 || v.p != v.e
		|| derlen(&x) != 1 || x.p[0] > 2)
			return -1;
		c->version = x.p[0]+1;
	}
	if(derget(&tbs, Tint, nil, nil) < 0		/* serial number */
	|| derget(&tbs, Tseq, &v, nil) < 0
	|| !dereq(&v, &c->alg)				/* the signed one is the used one */
	|| derget(&tbs, Tseq, &c->issuer, nil) < 0
	|| derget(&tbs, Tseq, &v, nil) < 0
	|| dertime(&v, c->from) < 0
	|| dertime(&v, c->to) < 0
	|| v.p != v.e
	|| derget(&tbs, Tseq, &c->subject, nil) < 0
	|| derget(&tbs, Tseq, &v, nil) < 0
	|| derget(&v, Tseq, &c->keyalg, nil) < 0
	|| derbytes(&v, &c->key) < 0
	|| v.p != v.e)
		return -1;
	if(dertag(&tbs) == 0x81 && derget(&tbs, 0x81, nil, nil) < 0)	/* unique ids */
		return -1;
	if(dertag(&tbs) == 0x82 && derget(&tbs, 0x82, nil, nil) < 0)
		return -1;
	if(dertag(&tbs) == 0xa3){
		if(c->version != 3 || derget(&tbs, 0xa3, &v, nil) < 0 || extensions(c, &v) < 0)
			return -1;
	}
	return tbs.p == tbs.e? 0: -1;
}

static int
rsasigned(Cert *c, Cert *ca, uchar *digest, int dlen)
{
	RSApub *pk;
	int ok, n;

	pk = asn1toRSApub(ca->key.p, derlen(&ca->key));
	if(pk == nil)
		return 0;
	n = mpsignif(pk->n);
	ok = n >= Minrsa && n <= Maxrsa
		&& mpsignif(pk->ek) > 1 && mpsignif(pk->ek) <= 64
		&& X509rsaverifydigest(c->sig.p, derlen(&c->sig), digest, dlen, pk) == nil;
	rsapubfree(pk);
	return ok;
}

static int
ecsigned(Cert *c, Cert *ca, Der *curve, uchar *digest, int dlen)
{
	ECdomain dom;
	ECpub *pk;
	int ok;

	if(deris(curve, oidp256, sizeof(oidp256)))
		ecdominit(&dom, secp256r1);
	else if(deris(curve, oidp384, sizeof(oidp384)))
		ecdominit(&dom, secp384r1);
	else
		return 0;
	ok = 0;
	pk = ecdecodepub(&dom, ca->key.p, derlen(&ca->key));
	if(pk != nil){
		ok = X509ecdsaverifydigest(c->sig.p, derlen(&c->sig), digest, dlen, &dom, pk) == nil;
		ecpubfree(pk);
	}
	ecdomfree(&dom);
	return ok;
}

/* did ca's key sign c? */
static int
signedby(Search *s, Cert *c, Cert *ca)
{
	uchar digest[SHA2_512dlen];
	Der a, k, oid, key, curve;
	Sigalg *g;

	a = c->alg;
	k = ca->keyalg;
	if(derget(&a, Toid, &oid, nil) < 0 || derget(&k, Toid, &key, nil) < 0)
		return 0;
	for(g = sigalgs; g < sigalgs+nelem(sigalgs); g++)
		if(deris(&oid, g->oid, g->noid))
			break;
	if(g == sigalgs+nelem(sigalgs)){
		seterr(s, "signed by an algorithm that is weak or not known");
		return 0;
	}
	if(s->nsig >= Maxsigs){
		seterr(s, "too many signatures to check");
		return 0;
	}
	s->nsig++;
	(*g->fun)(c->tbs.p, derlen(&c->tbs), digest, nil);
	if(g->rsa){
		if(deris(&key, oidrsa, sizeof(oidrsa)) && rsasigned(c, ca, digest, g->dlen))
			return 1;
	}else{
		if(deris(&key, oidec, sizeof(oidec)) && derget(&k, Toid, &curve, nil) == 0
		&& ecsigned(c, ca, &curve, digest, g->dlen))
			return 1;
	}
	seterr(s, "bad signature");
	return 0;
}

/* ---- names ---- */

static int
hexval(int c)
{
	if(c >= '0' && c <= '9')
		return c-'0';
	if(c >= 'a' && c <= 'f')
		return c-'a'+10;
	if(c >= 'A' && c <= 'F')
		return c-'A'+10;
	return -1;
}

/* all of s is a dotted quad */
static int
ip4(char *s, uchar *ip)
{
	int i, v, n;

	for(i = 0; i < 4; i++){
		v = 0;
		for(n = 0; n < 3 && *s >= '0' && *s <= '9'; n++)
			v = v*10 + *s++ - '0';
		if(n == 0 || v > 255 || *s++ != (i < 3? '.': 0))
			return -1;
		ip[i] = v;
	}
	return 0;
}

static int
ip6(char *s, uchar *ip)
{
	uchar quad[4];
	int i, n, v, gap;

	memset(ip, 0, 16);
	gap = -1;
	n = 0;
	if(s[0] == ':' && s[1] == ':'){
		gap = 0;
		s += 2;
	}
	while(*s != 0){
		if(n >= 16)
			return -1;
		if(n <= 12 && ip4(s, quad) == 0){
			memmove(ip+n, quad, 4);
			n += 4;
			break;
		}
		v = 0;
		for(i = 0; i < 4 && hexval(s[i]) >= 0; i++)
			v = v<<4 | hexval(s[i]);
		if(i == 0)
			return -1;
		s += i;
		ip[n++] = v>>8;
		ip[n++] = v;
		if(*s == 0)
			break;
		if(*s++ != ':' || *s == 0)
			return -1;
		if(*s == ':'){
			if(gap >= 0)
				return -1;
			gap = n;
			s++;
		}
	}
	if(gap < 0)
		return n == 16? 0: -1;
	if(n >= 16)
		return -1;
	memmove(ip+16-(n-gap), ip+gap, n-gap);
	memset(ip+gap, 0, 16-n);
	return 0;
}

/* the name asked for: an address, [address] or a domain, in Unicode or not */
static int
setname(Search *s, char *name)
{
	char buf[Maxname];
	int n;

	n = strlen(name);
	if(n > 2 && name[0] == '[' && name[n-1] == ']'){
		name++;
		n -= 2;
	}
	if(n < 1 || n >= sizeof(buf))
		return -1;
	memmove(buf, name, n);
	buf[n] = 0;
	strcpy(s->host, buf);
	if(ip4(buf, s->ip) == 0){
		s->nip = 4;
		return 0;
	}
	if(strchr(buf, ':') != nil){
		s->nip = 16;
		return ip6(buf, s->ip);
	}
	if(utf2idn(buf, s->host, sizeof(s->host)) < 0)
		return -1;
	n = strlen(s->host);
	if(n > 0 && s->host[n-1] == '.')
		s->host[--n] = 0;
	return n > 0 && strchr(s->host, '*') == nil? 0: -1;
}

static int
cieq(uchar *a, uchar *b, int n)
{
	return cistrncmp((char*)a, (char*)b, n) == 0;
}

/* a certificate's name, maybe *.domain: the * is one whole label */
static int
hostmatch(Der *d, char *host)
{
	uchar *p;
	char *h;
	int n;

	p = d->p;
	n = derlen(d);
	if(n < 1 || memchr(p, 0, n) != nil)
		return 0;
	if(n > 2 && p[0] == '*' && p[1] == '.'){
		p++;
		n--;
		if(memchr(p+1, '.', n-1) == nil)	/* not all of *.com */
			return 0;
		h = strchr(host, '.');
		if(h == nil || h == host)
			return 0;
		host = h;
	}
	return strlen(host) == n && cieq(p, (uchar*)host, n);
}

static int
namematch(Search *s, Cert *c)
{
	Der l, v;
	int t;

	l = c->alt;	/* the subject's CN is no name of a server any more */
	while((t = dertag(&l)) >= 0){
		if(derget(&l, t, &v, nil) < 0)
			return 0;
		if(t == Ndns && s->nip == 0 && hostmatch(&v, s->host))
			return 1;
		if(t == Nip && s->nip != 0 && deris(&v, s->ip, s->nip))
			return 1;
	}
	return 0;
}

/* is name the domain, or in it? */
static int
indomain(uchar *name, int n, uchar *dom, int nd)
{
	int sub;

	if(nd == 0)
		return 1;
	sub = 0;
	if(dom[0] == '.'){	/* only what is in it */
		sub = 1;
		dom++;
		nd--;
	}
	if(n < nd || !cieq(name+n-nd, dom, nd))
		return 0;
	if(n == nd)
		return !sub;
	return name[n-nd-1] == '.';
}

/* is the name in the subtree? (the same kind of name) */
static int
insubtree(int kind, Der *name, Der *base, int excluded)
{
	Der b, n;
	int i, len;

	switch(kind){
	case Ndns:
		if(memchr(name->p, 0, derlen(name)) != nil)
			return excluded;
		if(indomain(name->p, derlen(name), base->p, derlen(base)))
			return 1;
		/* *.a.b may be x.a.b, which is excluded */
		return excluded && derlen(name) > 2 && name->p[0] == '*' && name->p[1] == '.'
			&& indomain(base->p, derlen(base), name->p+2, derlen(name)-2);
	case Nip:
		len = derlen(name);
		if(derlen(base) != 2*len)
			return 0;
		for(i = 0; i < len; i++)
			if((name->p[i] ^ base->p[i]) & base->p[len+i])
				return 0;
		return 1;
	case Ndir:
		/* the first parts of the name are the base's, byte for byte */
		b = *base;
		if(derget(&b, Tseq, &n, nil) < 0)
			return excluded;
		return derlen(name) >= derlen(&n) && memcmp(name->p, n.p, derlen(&n)) == 0;
	}
	return 0;
}

/* 1: in one of the subtrees, 0: in none, -1: malformed; any: there are some of the kind */
static int
insubtrees(int kind, Der *name, Der trees, int excluded, int *any)
{
	Der t, base;
	int tag, in;

	in = 0;
	while(trees.p < trees.e){
		if(derget(&trees, Tseq, &t, nil) < 0 || (tag = dertag(&t)) < 0
		|| derget(&t, tag, &base, nil) < 0 || t.p != t.e)
			return -1;	/* also a minimum or maximum, which nobody may set */
		if(tag != kind)
			continue;
		*any = 1;
		if(insubtree(kind, name, &base, excluded))
			in = 1;
	}
	return in;
}

static int
nameallowed(Cert *ca, int kind, Der *name)
{
	Der l, permitted, excluded;
	int any;

	l = ca->limits;
	memset(&permitted, 0, sizeof(permitted));
	memset(&excluded, 0, sizeof(excluded));
	if(dertag(&l) == 0xa0 && derget(&l, 0xa0, &permitted, nil) < 0)
		return 0;
	if(dertag(&l) == 0xa1 && derget(&l, 0xa1, &excluded, nil) < 0)
		return 0;
	if(l.p != l.e)
		return 0;
	any = 0;
	if(insubtrees(kind, name, excluded, 1, &any) != 0)
		return 0;
	any = 0;
	switch(insubtrees(kind, name, permitted, 0, &any)){
	case 1:
		return 1;
	case 0:
		return !any;
	}
	return 0;
}

/* may ca speak for c's names? (mail addresses and URIs: nobody here uses them) */
static int
allowed(Cert *ca, Cert *c)
{
	Der l, v, n;
	int t;

	if(ca->limits.p == nil)
		return 1;
	if(derlen(&c->subject) > 0 && !nameallowed(ca, Ndir, &c->subject))
		return 0;
	l = c->alt;
	while((t = dertag(&l)) >= 0){
		if(derget(&l, t, &v, nil) < 0)
			return 0;
		if(t == Ndir){
			if(derget(&v, Tseq, &n, nil) < 0)
				return 0;
			v = n;
		}
		if((t == Ndns || t == Nip || t == Ndir) && !nameallowed(ca, t, &v))
			return 0;
	}
	return 1;
}

/* ---- the path ---- */

static int
intime(Search *s, Cert *c)
{
	if(strcmp(s->now, c->from) < 0){
		seterr(s, "not valid before %.8s (is the clock right?)", c->from);
		return 0;
	}
	if(strcmp(s->now, c->to) > 0){
		seterr(s, "expired %.8s", c->to);
		return 0;
	}
	return 1;
}

static int
selfissued(Cert *c)
{
	return dereq(&c->issuer, &c->subject);
}

/* may ca follow path[0..n-1]? its name is the issuer's; the signature last, it costs most */
static int
issues(Search *s, Cert *ca, int n)
{
	int i, between;

	/* a root of version 1 has no extensions to say what it is; the list does */
	if(ca->version == 3 && !ca->isca || ca->version != 3 && ca != &s->root){
		seterr(s, "signed by one that is no CA");
		return 0;
	}
	if(ca->usage >= 0 && (ca->usage & Ucertsign) == 0 || !ca->server){
		seterr(s, "signed by a CA not meant for it");
		return 0;
	}
	if(!intime(s, ca))
		return 0;
	between = 0;
	for(i = 1; i < n; i++)
		if(!selfissued(s->path[i]))
			between++;
	if(ca->pathlen >= 0 && between > ca->pathlen){
		seterr(s, "more CAs in the chain than one allows");
		return 0;
	}
	for(i = 0; i < n; i++)
		if((i == 0 || !selfissued(s->path[i])) && !allowed(ca, s->path[i])){
			seterr(s, "a name the CA may not speak for");
			return 0;
		}
	return signedby(s, s->path[n-1], ca);
}

/* path[0..n-1] is good so far: is there a way to a root? */
static int
search(Search *s, int n)
{
	PEMChain *r;
	Cert *c, *ca;
	int i, j;

	c = s->path[n-1];
	for(r = s->roots; r != nil; r = r->next){
		if(parsecert(&s->root, r->pem, r->pemlen) < 0)
			continue;
		if(dereq(&s->root.subject, &c->issuer) && issues(s, &s->root, n))
			return 1;
	}
	if(n+1 >= Maxpath)
		return 0;
	for(i = 1; i < s->nchain; i++){
		ca = &s->chain[i];
		if(!dereq(&ca->subject, &c->issuer))
			continue;
		for(j = 0; j < n; j++)
			if(dereq(&ca->raw, &s->path[j]->raw))
				break;
		if(j < n || !issues(s, ca, n))
			continue;
		s->path[n] = ca;
		if(search(s, n+1))
			return 1;
	}
	return 0;
}

static int
isroot(Search *s, Cert *c)
{
	PEMChain *r;

	for(r = s->roots; r != nil; r = r->next)
		if(deris(&c->raw, r->pem, r->pemlen))
			return 1;
	return 0;
}

static int
verify(Search *s, PEMChain *chain, char *name, vlong when)
{
	Cert *c;

	if(chain == nil){
		seterr(s, "no certificate");
		return -1;
	}
	if(s->roots == nil){
		seterr(s, "no CA certificates");
		return -1;
	}
	if(name == nil || setname(s, name) < 0){
		seterr(s, "no name to check for");
		return -1;
	}
	if(when < 0){
		seterr(s, "no time to check for");
		return -1;
	}
	timestr(s->now, sizeof(s->now), when);

	c = &s->chain[0];
	if(parsecert(c, chain->pem, chain->pemlen) < 0){
		seterr(s, "malformed, or an unknown critical extension");
		return -1;
	}
	s->nchain = 1;
	while((chain = chain->next) != nil && s->nchain < Maxchain)
		if(parsecert(&s->chain[s->nchain], chain->pem, chain->pemlen) == 0)
			s->nchain++;

	if(!namematch(s, c)){
		seterr(s, "not for %.80s", s->host);
		return -1;
	}
	if(!intime(s, c))
		return -1;
	if(!c->server){
		seterr(s, "not meant for a server");
		return -1;
	}
	if(isroot(s, c))	/* the server's own is in the list */
		return 0;
	s->path[0] = c;
	if(search(s, 1))
		return 0;
	if(s->err[0] == 0)
		seterr(s, "signed by an unknown CA");
	return -1;
}

int
X509verifychain(PEMChain *chain, PEMChain *roots, char *name, vlong when)
{
	Search *s;
	int r;

	s = mallocz(sizeof(*s), 1);	/* big for a thread's stack */
	if(s == nil)
		return -1;
	s->roots = roots;
	r = verify(s, chain, name, when);
	if(r < 0)
		werrstr("certificate: %s", s->err);
	free(s);
	return r;
}
