#!/usr/bin/env python3
"""tlsvec.h for t_tls.c: records of a TLS client, made by Python's
cryptography (OpenSSL), not by our own code. python3 tlsvec.py >tlsvec.h
For each: the secret in the order of tls(3)'s secret command, then three
records behind a change cipher spec: a handshake message, two of data."""
import base64, hashlib, hmac, struct, warnings
warnings.filterwarnings('ignore')
from cryptography.hazmat.primitives.ciphers import Cipher, algorithms, modes
from cryptography.hazmat.primitives.ciphers.aead import AESGCM, ChaCha20Poly1305
from cryptography.hazmat.primitives.poly1305 import Poly1305
try:
	from cryptography.hazmat.decrepit.ciphers.algorithms import TripleDES
except ImportError:
	TripleDES = algorithms.TripleDES

HAND, DATA = 22, 23
msgs = [(HAND, b'\x14\x00\x00\x0cfinished 012'), (DATA, b'hello, tls'), (DATA, bytes(range(256))*3)]

def stream(tag, n):
	"n bytes that are the same in each run"
	o = b''
	i = 0
	while len(o) < n:
		o += hashlib.sha256(b'%s %d' % (tag.encode(), i)).digest()
		i += 1
	return o[:n]

class RC4:
	def __init__(self, key):
		s = list(range(256)); j = 0
		for i in range(256):
			j = (j+s[i]+key[i % len(key)]) & 255
			s[i], s[j] = s[j], s[i]
		self.s, self.i, self.j = s, 0, 0
	def enc(self, d):
		o = bytearray(); s = self.s
		for b in d:
			self.i = (self.i+1) & 255
			self.j = (self.j+s[self.i]) & 255
			s[self.i], s[self.j] = s[self.j], s[self.i]
			o.append(b ^ s[(s[self.i]+s[self.j]) & 255])
		return bytes(o)

def record(t, ver, body):
	return struct.pack('>BHH', t, ver, len(body)) + body

def make(ver, hname, ename):
	hlen = {'clear': 0, 'md5': 16, 'sha1': 20, 'sha256': 32}[hname]
	klen, ivlen = {
		'clear': (0, 0), 'rc4_128': (16, 0), '3des_ede_cbc': (24, 8), 'aes_128_cbc': (16, 16),
		'aes_256_cbc': (32, 16), 'ccpoly64_aead': (32, 0), 'ccpoly96_aead': (32, 12),
		'aes_128_gcm_aead': (16, 4), 'aes_256_gcm_aead': (32, 4)}[ename]
	secret = stream('%x %s %s' % (ver, hname, ename), 2*(hlen+klen+ivlen))
	# client to server first in each part
	mac, key, iv = secret[:hlen], secret[2*hlen:2*hlen+klen], secret[2*(hlen+klen):2*(hlen+klen)+ivlen]
	rc4 = RC4(key) if ename == 'rc4_128' else None
	out = record(20, ver, b'\x01')
	for seq, (t, m) in enumerate(msgs):
		aad = struct.pack('>QBHH', seq, t, ver, len(m))
		s8 = struct.pack('>Q', seq)
		if ename.startswith('aes') and 'gcm' in ename:
			nonce = stream('nonce %d' % seq, 8)
			body = nonce + AESGCM(key).encrypt(iv+nonce, m, aad)
		elif ename == 'ccpoly96_aead':
			n = bytes(a ^ b for a, b in zip(iv, b'\0'*4+s8))
			body = ChaCha20Poly1305(key).encrypt(n, m, aad)
		elif ename == 'ccpoly64_aead':
			# draft-agl-tls-chacha20poly1305: ChaCha20 with a nonce of 64 bits, no padding in the MAC
			def cc(block, d):
				c = Cipher(algorithms.ChaCha20(key, struct.pack('<Q', block)+s8), None).encryptor()
				return c.update(d)
			c = cc(1, m)
			body = c + Poly1305.generate_tag(cc(0, b'\0'*32), aad+struct.pack('<Q', len(aad))+c+struct.pack('<Q', len(c)))
		else:
			d = m
			if hlen:
				d += hmac.new(mac, aad+m, hname).digest()
			if ename == 'rc4_128':
				body = rc4.enc(d)
			elif ename == 'clear':
				body = d
			else:
				alg = TripleDES(key) if ename[0] == '3' else algorithms.AES(key)
				bs = alg.block_size//8
				pad = bs - len(d) % bs
				if seq == 2:
					pad += 2*bs	# more than needed is allowed
				d += bytes([pad-1])*pad
				if ver >= 0x302:
					iv = stream('iv %d' % seq, bs)
				c = Cipher(alg, modes.CBC(iv)).encryptor()
				body = c.update(d) + c.finalize()
				if ver >= 0x302:
					body = iv + body
				else:
					iv = body[-bs:]
		out += record(t, ver, body)
	return secret, out

print('/* made by tlsvec.py; do not change */')
print('static Vec vecs[] = {')
for ver, h, e in [
	(0x301, 'md5', 'rc4_128'), (0x301, 'sha1', 'rc4_128'),
	(0x301, 'sha1', '3des_ede_cbc'), (0x301, 'sha1', 'aes_128_cbc'), (0x301, 'sha1', 'aes_256_cbc'),
	(0x302, 'sha1', '3des_ede_cbc'), (0x302, 'sha1', 'aes_128_cbc'), (0x302, 'sha1', 'aes_256_cbc'),
	(0x303, 'sha1', 'aes_128_cbc'), (0x303, 'sha256', 'aes_128_cbc'), (0x303, 'sha256', 'aes_256_cbc'),
	(0x303, 'clear', 'aes_128_gcm_aead'), (0x303, 'clear', 'aes_256_gcm_aead'),
	(0x303, 'clear', 'ccpoly96_aead'), (0x303, 'clear', 'ccpoly64_aead')]:
	secret, rec = make(ver, h, e)
	print('{%#x, "%s", "%s",\n"%s",' % (ver, h, e, base64.b64encode(secret).decode()))
	b = base64.b64encode(rec).decode()
	print('\n'.join('"%s"' % b[i:i+100] for i in range(0, len(b), 100)) + '},')
print('};')
