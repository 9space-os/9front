#!/usr/bin/env python3
"""x509vec.py > x509vec.h: certificates for t_x509chain.c, made by openssl(1) (3.4 or newer).

Every case is also put to `openssl verify`; where its answer differs from the one the
test wants, the case must say so (WHY). The keys are thrown away; made anew, all of
the header changes."""
import os, subprocess, sys, tempfile

T = tempfile.mkdtemp()
os.chdir(T)

def run(*a, inp=None, ok=True):
    r = subprocess.run(['openssl', *a], input=inp, capture_output=True, text=True)
    if ok and r.returncode:
        sys.exit('openssl %s: %s' % (' '.join(a), r.stderr))
    return r

KEYS = {
    'ec': ['EC', '-pkeyopt', 'ec_paramgen_curve:P-256'],
    'ec384': ['EC', '-pkeyopt', 'ec_paramgen_curve:P-384'],
    'ec521': ['EC', '-pkeyopt', 'ec_paramgen_curve:P-521'],
    'rsa': ['RSA', '-pkeyopt', 'rsa_keygen_bits:2048'],
    'rsa1024': ['RSA', '-pkeyopt', 'rsa_keygen_bits:1024'],
}

def cert(name, ca=None, key='ec', ext='', subj=None, md='sha256', nb='20260101000000Z',
         na='20360101000000Z', sameas=None, opts=()):
    """NAME.pem, NAME.key; signed by ca (default: itself)"""
    if sameas:
        os.link(sameas + '.key', name + '.key')
    else:
        run('genpkey', '-algorithm', *KEYS[key], '-out', name + '.key')
    subj = subj or '/O=9space test/CN=' + name
    run('req', '-new', '-key', name + '.key', '-subj', subj, '-out', name + '.csr')
    with open(name + '.ext', 'w') as f:
        f.write(ext + '\n')
    who = ['-CA', ca + '.pem', '-CAkey', ca + '.key'] if ca else ['-key', name + '.key']
    run('x509', '-req', '-in', name + '.csr', *who, '-' + md, '-not_before', nb, '-not_after', na,
        '-extfile', name + '.ext', '-out', name + '.pem', *opts)

CA = 'basicConstraints=critical,CA:TRUE\nkeyUsage=critical,keyCertSign,cRLSign\n'
CA0 = CA.replace('TRUE', 'TRUE,pathlen:0')
def leaf(san='DNS:www.example.com', eku='serverAuth', more=''):
    return ('basicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\n'
        + (f'extendedKeyUsage={eku}\n' if eku else '') + (f'subjectAltName={san}\n' if san else '') + more)

cert('root', ext=CA)
cert('rootrsa', ext=CA, key='rsa')
cert('root384', ext=CA, key='ec384', md='sha384')
cert('root521', ext=CA, key='ec521', md='sha512')
cert('rootold', ext=CA, na='20270101000000Z')
cert('evil', ext=CA, subj='/O=9space test/CN=root')	# the root's name, another key

cert('mid', 'root', ext=CA)
cert('mid0', 'root', ext=CA0)
cert('mid01', 'mid0', ext=CA)
cert('midrsa', 'rootrsa', ext=CA, key='rsa', md='sha384')
cert('mid384', 'root384', ext=CA, key='ec384', md='sha384')
cert('midold', 'root', ext=CA, na='20270101000000Z')
cert('midnosign', 'root', ext='basicConstraints=critical,CA:TRUE\nkeyUsage=critical,digitalSignature\n')
cert('midclient', 'root', ext=CA + 'extendedKeyUsage=clientAuth\n')
cert('midsha1', 'root', ext=CA, md='sha1')
cert('midx1', 'evil', ext=CA, subj='/O=9space test/CN=cross')	# two of one name and key: only one leads to root
cert('midx2', 'root', ext=CA, subj='/O=9space test/CN=cross', sameas='midx1')
cert('midname', 'root', ext=CA + 'nameConstraints=critical,permitted;DNS:example.com,excluded;DNS:bad.example.com,excluded;IP:0.0.0.0/0.0.0.0\n')
cert('middir', 'root', ext=CA + 'nameConstraints=critical,permitted;dirName:dn\n[dn]\nO=9space test\n')

cert('direct', 'root', ext=leaf())
cert('good', 'mid', ext=leaf('DNS:www.example.com,DNS:*.wild.example.com,DNS:*.com,IP:192.0.2.1,IP:2001:db8::1'))
cert('goodrsa', 'midrsa', ext=leaf(), key='rsa')
cert('good384', 'mid384', ext=leaf(), md='sha384')
cert('good521', 'root521', ext=leaf(), md='sha512')
cert('noname', 'mid', ext=leaf(None), subj='/O=9space test/CN=www.example.com')
cert('old', 'mid', ext=leaf(), na='20270101000000Z')
cert('later', 'mid', ext=leaf(), nb='20350101000000Z')
cert('far', 'mid', ext=leaf(), na='20600101000000Z')	# a GeneralizedTime
cert('client', 'mid', ext=leaf(eku='clientAuth'))
cert('noeku', 'mid', ext=leaf(eku=None))
cert('crit', 'mid', ext=leaf(more='1.2.3.4=critical,ASN1:NULL\n'))
cert('uncrit', 'mid', ext=leaf(more='1.2.3.4=ASN1:NULL\n'))
cert('sha1', 'mid', ext=leaf(), md='sha1')
cert('pss', 'midrsa', ext=leaf(), opts=('-sigopt', 'rsa_padding_mode:pss'))
cert('deep', 'mid01', ext=leaf())
cert('byleaf', 'direct', ext=leaf('DNS:victim.example.com'))	# a server's key as a CA's
cert('byold', 'midold', ext=leaf())
cert('bynosign', 'midnosign', ext=leaf())
cert('byclient', 'midclient', ext=leaf())
cert('bysha1', 'midsha1', ext=leaf())
cert('byrootold', 'rootold', ext=leaf())
cert('byevil', 'evil', ext=leaf())
cert('bycross', 'midx1', ext=leaf())
cert('byname', 'midname', ext=leaf('DNS:a.example.com'))
cert('bynameout', 'midname', ext=leaf('DNS:www.example.org'))
cert('bynamebad', 'midname', ext=leaf('DNS:x.bad.example.com'))
cert('bynamewild', 'midname', ext=leaf('DNS:*.example.com'))
cert('bynameip', 'midname', ext=leaf('DNS:a.example.com,IP:192.0.2.1'))
cert('bydir', 'middir', ext=leaf())
cert('bydirout', 'middir', ext=leaf(), subj='/O=other/CN=x')
cert('self', ext=leaf())
cert('rootweak', ext=CA, key='rsa1024')
cert('byweak', 'rootweak', ext=leaf())

# the signature's last byte but one another
pem = open('good.pem').read()
der = bytearray(subprocess.run(['openssl', 'x509', '-in', 'good.pem', '-outform', 'DER'], capture_output=True).stdout)
der[-2] ^= 1
subprocess.run(['openssl', 'x509', '-inform', 'DER', '-out', 'forged.pem'], input=bytes(der), check=True)
der[-2] ^= 1
i = der.index(b'www.example.com')	# or a name in it
der[i:i+3] = b'xxx'
subprocess.run(['openssl', 'x509', '-inform', 'DER', '-out', 'renamed.pem'], input=bytes(der), check=True)

W, NOW = 'www.example.com', '20270601'
# name, the server's chain, roots, host, day, the error wanted ('': good), why openssl says otherwise
CASES = [
    ('direct', 'direct', 'root', W, NOW, ''),
    ('mid', 'good mid', 'root', W, NOW, ''),
    ('rsa', 'goodrsa midrsa', 'rootrsa', W, NOW, ''),
    ('p384', 'good384 mid384', 'root384', W, NOW, ''),
    ('many roots', 'good mid', 'evil root384 rootrsa root', W, NOW, '', 'takes the first of the name'),
    ('any order', 'good evil midrsa mid', 'root', W, NOW, ''),
    ('with the root', 'good mid root', 'root', W, NOW, ''),
    ('mid trusted', 'good', 'mid', W, NOW, '', 'only with -partial_chain'),
    ('itself trusted', 'self', 'self', W, NOW, ''),
    ('cross', 'bycross midx1 midx2', 'root', W, NOW, '', 'takes the first of the name'),
    ('case', 'good mid', 'root', 'WWW.Example.COM', NOW, ''),
    ('last dot', 'good mid', 'root', W + '.', NOW, '', 'compares the dot'),
    ('wildcard', 'good mid', 'root', 'a.wild.example.com', NOW, ''),
    ('ip4', 'good mid', 'root', '192.0.2.1', NOW, ''),
    ('ip6', 'good mid', 'root', '2001:db8:0::1', NOW, ''),
    ('ip6 in brackets', 'good mid', 'root', '[2001:db8::1]', NOW, '', 'takes no brackets'),
    ('2060', 'far mid', 'root', W, NOW, ''),
    ('no extKeyUsage', 'noeku mid', 'root', W, NOW, ''),
    ('extension not known', 'uncrit mid', 'root', W, NOW, ''),
    ('names allowed', 'byname midname', 'root', 'a.example.com', NOW, ''),
    ('directory allowed', 'bydir middir', 'root', W, NOW, ''),
    ('first second', 'old mid', 'root', W, '20260101', ''),

    ('no mid', 'good', 'root', W, NOW, 'unknown CA'),
    ('other root', 'good mid', 'root384', W, NOW, 'unknown CA'),
    ('self', 'self', 'root', W, NOW, 'unknown CA'),
    ('evil', 'byevil', 'root', W, NOW, 'bad signature'),
    ('evil sent', 'byevil evil', 'root', W, NOW, 'bad signature'),
    ('forged', 'forged mid', 'root', W, NOW, 'bad signature'),
    ('renamed', 'renamed mid', 'root', 'xxx.example.com', NOW, 'bad signature'),
    ('other host', 'good mid', 'root', 'example.com', NOW, 'not for'),
    ('longer host', 'good mid', 'root', 'www.example.com.evil.org', NOW, 'not for'),
    ('wildcard, two', 'good mid', 'root', 'a.b.wild.example.com', NOW, 'not for'),
    ('wildcard, none', 'good mid', 'root', 'wild.example.com', NOW, 'not for'),
    ('*.com', 'good mid', 'root', 'other.com', NOW, 'not for'),
    ('other ip4', 'good mid', 'root', '192.0.2.2', NOW, 'not for'),
    ('other ip6', 'good mid', 'root', '2001:db8::2', NOW, 'not for'),
    ('CN alone', 'noname mid', 'root', W, NOW, 'not for'),
    ('expired', 'old mid', 'root', W, NOW, 'expired 20270101'),
    ('not yet', 'later mid', 'root', W, NOW, 'not valid before 20350101'),
    ('mid expired', 'byold midold', 'root', W, NOW, 'expired'),
    ('root expired', 'byrootold', 'rootold', W, NOW, 'expired'),
    ('for clients', 'client mid', 'root', W, NOW, 'not meant for a server'),
    ('mid for clients', 'byclient midclient', 'root', W, NOW, 'not meant for it'),
    ('mid not to sign', 'bynosign midnosign', 'root', W, NOW, 'not meant for it'),
    ('a server as CA', 'byleaf direct', 'root', 'victim.example.com', NOW, 'no CA'),
    ('path too long', 'deep mid01 mid0', 'root', W, NOW, 'more CAs'),
    ('name not permitted', 'bynameout midname', 'root', 'www.example.org', NOW, 'may not speak'),
    ('name excluded', 'bynamebad midname', 'root', 'x.bad.example.com', NOW, 'may not speak'),
    ('wildcard over excluded', 'bynamewild midname', 'root', 'a.example.com', NOW, 'may not speak', 'lets it pass'),
    ('ip excluded', 'bynameip midname', 'root', 'a.example.com', NOW, 'may not speak'),
    ('directory not permitted', 'bydirout middir', 'root', W, NOW, 'may not speak'),
    ('critical extension', 'crit mid', 'root', W, NOW, 'unknown critical'),
    ('sha1', 'sha1 mid', 'root', W, NOW, 'weak'),
    ('mid sha1', 'bysha1 midsha1', 'root', W, NOW, 'weak'),
    ('rsa 1024', 'byweak', 'rootweak', W, NOW, 'bad signature'),
    ('rsa-pss', 'pss midrsa', 'rootrsa', W, NOW, 'weak or not known', 'knows it'),
    ('p521', 'good521', 'root521', W, NOW, 'bad signature', 'knows it'),
]

def cat(names):
    return ''.join(open(n + '.pem').read() for n in names.split())

import calendar
def when(day):
    return calendar.timegm((int(day[:4]), int(day[4:6]), int(day[6:]), 0, 0, 0))

bad = 0
for name, chain, roots, host, day, want, *why in CASES:
    open('c', 'w').write(cat(chain))
    open('r', 'w').write(cat(roots))
    ip = host.replace(':', '').replace('.', '').isdigit() or ':' in host
    r = run('verify', '-no-CApath', '-no-CAstore', '-CAfile', 'r', '-untrusted', 'c', '-attime', str(when(day)),
        '-purpose', 'sslserver', '-auth_level', '2', '-verify_ip' if ip else '-verify_hostname', host,
        chain.split()[0] + '.pem', ok=False)
    same = (r.returncode == 0) == (want == '')
    if same == bool(why):
        bad = 1
        print(f'{name}: want {want or "good"!r}, why {why}, openssl: {(r.stdout + r.stderr).strip()}', file=sys.stderr)
if bad:
    sys.exit(1)

print('/* made by x509vec.py */')
used = sorted({n for c in CASES for n in (c[1] + ' ' + c[2]).split()})
for n in used:
    print(f'static char c_{n}[] =')
    print('\n'.join(f'\t"{l}\\n"' for l in open(n + '.pem').read().splitlines()) + ';')
print('''
static struct {
	char	*name;
	char	*chain[5];
	char	*roots[5];
	char	*host;
	vlong	when;
	char	*err;	/* nil: good */
} vec[] = {''')
for name, chain, roots, host, day, want, *why in CASES:
    l = lambda s: ', '.join('c_' + n for n in s.split())
    e = '"%s"' % want if want else 'nil'
    print(f'\t{{"{name}", {{{l(chain)}}}, {{{l(roots)}}}, "{host}", {when(day)}LL, {e}}},')
print('};')
print(len(CASES), 'cases', file=sys.stderr)
