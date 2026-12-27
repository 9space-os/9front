#!/usr/bin/env python3
# secvec.h: libsec's answers as Python's hashlib and cryptography give them
# usage: secvec.py >secvec.h
import datetime, hashlib, hmac
from cryptography import x509
from cryptography.hazmat.primitives import hashes, serialization
from cryptography.hazmat.primitives.asymmetric import ec, rsa, padding, utils
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from cryptography.hazmat.primitives.kdf.hkdf import HKDF
from cryptography.x509.oid import NameOID
try:
	from cryptography.hazmat.decrepit.ciphers.algorithms import TripleDES
except ImportError:
	TripleDES = algorithms.TripleDES

def out(name, b):
	print('static uchar %s[] = {' % name)
	for i in range(0, len(b), 16):
		print('\t' + ', '.join('0x%02x' % c for c in b[i:i+16]) + ',')
	print('};')

def enc(alg, mode, data):
	e = Cipher(alg, mode).encryptor()
	return e.update(data) + e.finalize()

data = bytes((i*i + i//7) & 0xff for i in range(1000))
key = bytes(range(1, 65))
iv = bytes(range(0xa0, 0xb0))

print('/* made by secvec.py */')
for n in ('md5', 'sha1', 'sha224', 'sha256', 'sha384', 'sha512', 'ripemd160'):
	out('v_' + n, hashlib.new(n, data).digest())
for k in (16, 24, 32):
	out('v_aescbc%d' % (k*8), enc(algorithms.AES(key[:k]), modes.CBC(iv), data[:320]))
out('v_aesxts', enc(algorithms.AES(key[:32]), modes.XTS((5).to_bytes(16, 'little')), data[:512]))
out('v_des3cbc', enc(TripleDES(key[:24]), modes.CBC(iv[:8]), data[:320]))
out("v_descbc", enc(TripleDES(key[:8]*3), modes.CBC(iv[:8]), data[:320]))
out('v_hkdf', HKDF(hashes.SHA256(), 80, key[:20], b'info').derive(key[20:50]))
out('v_pbkdf2', hashlib.pbkdf2_hmac('sha256', b'password', b'salt', 1000, 50))
out('v_scrypt', hashlib.scrypt(b'password', salt=b'NaCl', n=1024, r=8, p=2, dklen=64))
out('v_hmac', hmac.new(key, data, 'sha256').digest())

md = hashlib.sha256(data).digest()
now = datetime.datetime(2026, 1, 1)
def cert(k, cn):
	n = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, cn)])
	c = x509.CertificateBuilder().subject_name(n).issuer_name(n).public_key(k.public_key())
	c = c.serial_number(77).not_valid_before(now).not_valid_after(now + datetime.timedelta(days=36500))
	return c.sign(k, hashes.SHA256()).public_bytes(serialization.Encoding.DER)
for name, curve in (('p256', ec.SECP256R1()), ('p384', ec.SECP384R1())):
	k = ec.generate_private_key(curve)
	r, s = utils.decode_dss_signature(k.sign(data, ec.ECDSA(hashes.SHA256())))
	n = curve.key_size//8
	out('v_%spub' % name, k.public_key().public_bytes(serialization.Encoding.X962, serialization.PublicFormat.UncompressedPoint))
	out('v_%ssig' % name, r.to_bytes(n, 'big') + s.to_bytes(n, 'big'))
	out('v_%scert' % name, cert(k, name + '.example'))
k = rsa.generate_private_key(65537, 2048)
out('v_rsacert', cert(k, 'rsa.example'))
out('v_rsasig', k.sign(data, padding.PKCS1v15(), hashes.SHA256()))
out('v_rsakey', k.private_bytes(serialization.Encoding.DER, serialization.PrivateFormat.TraditionalOpenSSL, serialization.NoEncryption()))
