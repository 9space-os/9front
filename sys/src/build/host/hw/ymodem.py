#!/usr/bin/env python3
"""YMODEM sender (1K blocks, CRC16) for a receiver that is already
waiting (u-boot's loady prints C's): vf2load.py's module, send(fd, path, log)."""
import os, sys, time, select

SOH, STX, EOT, ACK, NAK, CAN, CRC = 1, 2, 4, 6, 0x15, 0x18, ord('C')


def crc16(data):
	crc = 0
	for b in data:
		crc ^= b << 8
		for _ in range(8):
			crc = ((crc << 1) ^ 0x1021) if crc & 0x8000 else crc << 1
			crc &= 0xffff
	return crc


def getc(fd, t, log=None):
	r, _, _ = select.select([fd], [], [], t)
	if not r:
		return None
	c = os.read(fd, 1)
	if log:
		log.write(c)
	return c[0] if c else None


def waitfor(fd, want, t, log=None):
	end = time.time() + t
	while time.time() < end:
		c = getc(fd, max(0.05, end - time.time()), log)
		if c in want:
			return c
	return None


def block(num, data, size):
	if len(data) > size:
		raise ValueError('block %d: %d bytes, more than %d' % (num, len(data), size))
	data = data.ljust(size, b'\x1a' if num else b'\0')
	hdr = bytes([STX if size == 1024 else SOH, num & 0xff, 0xff - (num & 0xff)])
	c = crc16(data)
	return hdr + data + bytes([c >> 8, c & 0xff])


def sendblock(fd, pkt, log, tries=10):
	for _ in range(tries):
		os.write(fd, pkt)
		c = waitfor(fd, (ACK, NAK, CAN), 10, log)
		if c == ACK:
			return True
		# a cancel is two CANs: a single one may be line noise
		if c == CAN and waitfor(fd, (CAN,), 1, log) == CAN:
			raise RuntimeError('receiver cancelled')
	raise RuntimeError('no ack')


def send(fd, path, log=None, progress=True):
	data = open(path, 'rb').read()
	name = os.path.basename(path).encode()
	if waitfor(fd, (CRC,), 60, log) is None:
		raise RuntimeError('receiver sent no C')
	sendblock(fd, block(0, name + b'\0' + str(len(data)).encode() + b'\0', 128), log)
	if waitfor(fd, (CRC,), 10, log) is None:
		raise RuntimeError('no C after block 0')
	n = 1
	t0 = time.time()
	for off in range(0, len(data), 1024):
		sendblock(fd, block(n, data[off:off+1024], 1024), log)
		n += 1
		if progress and n % 256 == 0:
			print('%d KB, %.0f s' % (off // 1024, time.time() - t0), flush=True)
	for _ in range(10):
		os.write(fd, bytes([EOT]))
		c = waitfor(fd, (ACK, NAK), 10, log)
		if c == ACK:
			break
	waitfor(fd, (CRC,), 10, log)
	sendblock(fd, block(0, b'', 128), log)	# end of the batch
	return len(data)
