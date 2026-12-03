#!/usr/bin/env python3
"""vf2load.py TTY LOG IMAGE [AFTER]: boot a test kernel on the StarFive
VisionFive 2 over its serial console (u-boot 2021.10 in the board's flash).

At u-boot's countdown it stops autoboot (sending returns until the prompt),
loads IMAGE (a 9vf u-boot image, mkimage -A riscv -O linux -T kernel) to
0x60000000, plan9.ini from the sd card (mmc 1:3) to CONFADDR, boots it with
u-boot's own device tree and logs AFTER seconds (default 60) of the console.
LOG is appended to, each run headed by a line "===== vf2load DATE: IMAGE".
TTY: the adapter's /dev/serial/by-id name (it survives the adapter leaving
the bus when the board powers up; the line is reopened after a stall).

Environment:
  TFTP=host     IMAGE is a name in that host's tftp root (dhcp, tried 3
                times; serverip set after dhcp); else YMODEM (loady, slow)
  CARD=1        IMAGE is a name on the card's FAT partition (put there by
                the running system, e.g. hget over its network: a test
                kernel beside 9vf.u, which stays)
  WDT=seconds   arm the JH7110's watchdog first (at most 357): the board
                resets itself after them, a hung kernel needs no power cycle
  BEFORE='a;b'  u-boot commands run before the boot (after the card's
                boot2 settings: bootargs cleared, fdt memory; e.g. fatwrite)
  TYPE='a;b'    lines typed at bootfs's "bootargs is" prompt, TYPEGAP
                seconds apart (default 3); split at newlines instead if
                TYPE has any (for lines that hold a ;)
  INI=name      plan9.ini from the tftp root instead of the card's (with
                TFTP=), else that file of the card's FAT partition
  FACTOTUM=1    answer factotum's questions (as boot-cli.sh) and type TYPE's
                lines at each rc prompt: for a root over the network
  REBOOT=1      first reboot a running 9vf (types echo reboot >/dev/reboot)
  NOSTOP=1      only log the next boot from the card (u-boot's own autoboot)
  WAIT=seconds  how long to wait for the countdown (default 600)
Only RAM is written, unless BEFORE writes (fatwrite to the card).
"""
import os, sys, time, termios, select
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ymodem

tty, logpath, image = sys.argv[1:4]
after = float(sys.argv[4]) if len(sys.argv) > 4 else 60
def ttyopen():
	f = os.open(tty, os.O_RDWR | os.O_NOCTTY | os.O_NONBLOCK)
	try:
		a = termios.tcgetattr(f)
		a[0] = 0; a[1] = 0; a[3] = 0
		a[2] = termios.CS8 | termios.CREAD | termios.CLOCAL
		a[4] = a[5] = termios.B115200
		a[6][termios.VMIN] = 0; a[6][termios.VTIME] = 0
		termios.tcsetattr(f, termios.TCSANOW, a)
		os.set_blocking(f, True)
	except (OSError, termios.error):	# termios.error is no OSError
		os.close(f)
		raise OSError('cannot set up ' + tty)
	return f


def reopen():
	"""the adapter left the bus (the board's power-up disturbs its hub): wait for it again"""
	global fd
	try:
		os.close(fd)
	except OSError:
		pass
	for _ in range(300):
		time.sleep(0.1)
		try:
			fd = ttyopen()
			return
		except OSError:
			pass
	sys.exit('the serial adapter did not come back')


fd = ttyopen()
# one log for every run (tail -F follows it): appended, each run headed
log = open(logpath, 'ab')
log.write(('\n===== vf2load %s: %s =====\n' % (time.strftime('%Y-%m-%d %H:%M:%S'), image)).encode()); log.flush()
t0 = time.time()
buf = b''


def typelines():
	"""TYPE's lines: split at newlines if it has any (a line may hold a ;), else at ;"""
	t = os.environ.get('TYPE', '')
	return [x for x in t.split('\n' if '\n' in t else ';') if x]


def read(t):
	global buf
	end = time.time() + t
	while time.time() < end:
		r, _, _ = select.select([fd], [], [], 0.2)
		if r:
			try:
				d = os.read(fd, 4096)
			except OSError:
				d = b''
			if not d:
				reopen()
				continue
			log.write(d); log.flush()
			buf += d


def wait(pat, t, stall=False):
	"""stall: reopen the line after 1.5 s of silence (the board's power-up
	stalls the adapter's endpoint, urb -32; an open restarts it)"""
	end = time.time() + t
	while time.time() < end:
		if pat in buf:
			return True
		n = len(buf)
		read(1.5 if stall else 0.3)
		if stall and len(buf) == n:
			os.close(fd)
			reopen()
	return False


# factotum's nvram questions (the board has none) answered as on the console,
# as sys/src/build/host/guest/boot-cli.sh does; then TYPE at rc's prompt
ANSWERS = ((b'authid: ', b'glenda'), (b'authdom: ', b'9front'), (b'secstore key: ', b''),
	(b'password: ', b'gccport9'), (b'enable legacy p9sk1', b''), (b'user[', b''))


def answer(end):
	"""each question answered once where it appears (kernel output may follow
	it on the same line); TYPE's lines at each new rc prompt"""
	global buf
	typed = typelines()
	done = 0
	while time.time() < end:
		read(0.5)
		for q, a in ANSWERS:
			i = buf.rfind(q)
			if i >= done:
				time.sleep(0.3)
				os.write(fd, a + b'\r')
				done = i + len(q)
				break
		else:
			i = max(buf.rfind(b'\n% '), buf.rfind(b'\nterm% '), buf.rfind(b'\ncpu% '))
			if typed and i >= done and buf.endswith((b'% ', b'%  ')):
				os.write(fd, typed.pop(0).encode() + b'\r')
				done = i + 3


def cmd(c, t=3):
	global buf
	buf = b''
	os.write(fd, c.encode() + b'\r')
	return wait(b'StarFive #', t)


# NOSTOP=1: only log the next boot from the card (u-boot's autoboot), AFTER seconds
if os.environ.get('NOSTOP'):
	if not wait(b'Hit any key', float(os.environ.get('WAIT', '600')), stall=True):
		sys.exit('no "Hit any key" in time')
	end = time.time() + after
	typed = typelines()
	if typed and wait(b'bootargs is', after):
		for x in typed:
			time.sleep(float(os.environ.get('TYPEGAP', '3')))
			os.write(fd, x.encode() + b'\r')
			read(5)
	read(max(0, end - time.time()))
	print('ok')
	sys.exit(0)

# REBOOT=1: a running 9vf (at bootfs's prompt or in rc) reboots first (its
# watchdog reset), so a board that came up from the card needs no power cycle
if os.environ.get('REBOOT'):
	# bootfs's prompt knows only !rc (bootrc's ask); in rc (that one, or
	# a running system's) the reboot. Each line only once its prompt is
	# there: what comes while bootrc lists the disks gets mixed in
	buf = b''
	os.write(fd, b'\r')
	wait(b'] ', 5)
	if b'bootargs is' in buf:
		buf = b''
		os.write(fd, b'!rc\r')
		wait(b'% ', 5)
	buf = b''
	os.write(fd, b'echo reboot >/dev/reboot\r')
	wait(b'exiting', 5)
	buf = b''

# at a prompt already: a return gives it again; else wait for the countdown
os.write(fd, b'\r')
if not wait(b'StarFive #', 2):
	if not wait(b'Hit any key', float(os.environ.get('WAIT', '600')), stall=True):
		sys.exit('no "Hit any key" in time')
	# a return until the prompt: one alone got lost on a just reopened adapter
	end = time.time() + 5
	while b'StarFive #' not in buf and time.time() < end:
		os.write(fd, b'\r')
		read(0.3)
if not wait(b'StarFive #', 10):
	sys.exit('no prompt')
server = os.environ.get('TFTP')	# TFTP=host: IMAGE is a name in its tftp root
if os.environ.get('CARD'):
	cmd('mmc dev 1', 10)
	if not cmd('fatload mmc 1:3 0x60000000 ' + image, 30) or b'bytes read' not in buf:
		sys.exit('fatload of ' + image + ' failed')
	print('card', image, 'ok', flush=True)
elif server:
	cmd('setenv autoload no', 5)
	for i in range(3):	# the phy's autonegotiation outlasts u-boot's wait after a power-up
		if cmd('dhcp', 60) and b'DHCP client bound' in buf:
			break
	else:
		sys.exit('dhcp failed')
	cmd('setenv serverip ' + server, 5)	# after dhcp: its answer sets one too
	if not cmd('tftpboot 0x60000000 ' + image, 60) or b'Bytes transferred' not in buf:
		sys.exit('tftpboot failed')
	print('tftp', image, 'ok', flush=True)
else:
	buf = b''
	os.write(fd, b'loady 0x60000000 115200\r')
	print('sending', image, flush=True)
	n = ymodem.send(fd, image, log)
	print('sent', n, 'bytes', flush=True)
	if not wait(b'StarFive #', 20):
		sys.exit('no prompt after loady')
wdt = int(os.environ.get('WDT', '0'))	# WDT=seconds: the board resets itself after them (a hung kernel)
if wdt:
	# the jh7110's watchdog (NetBSD's jh7110_wdt.c, jh7110_clkc.c): syscrg gates
	# wdt_apb/wdt_core (clocks 122, 123: bit 31), resets 109, 110 deasserted
	# (assert word 0x2f8 + 3*4, bits 13, 14); unlock, reset enable, load (it
	# counts down twice on the 24MHz osc), interrupt enable (starts it), lock
	n = wdt * 24000000 // 2
	if n >= 1 << 32:
		sys.exit('WDT at most 357 s')
	for c in ('mw.l 0x130201e8 0x80000000', 'mw.l 0x130201ec 0x80000000',
		'setexpr.l wdtr *0x13020304 \\& 0xffff9fff', 'mw.l 0x13020304 ${wdtr}',
		'mw.l 0x13070c00 0x1ACCE551', 'mw.l 0x13070008 0x2', 'mw.l 0x1307000c 0x1',
		'mw.l 0x13070000 %#x' % n, 'mw.l 0x13070008 0x3', 'mw.l 0x13070c00 0x1',
		'md.l 0x13070000 4'):
		cmd(c, 5)
	print('watchdog armed:', wdt, 's', flush=True)
# as the card's boot2 (mksd-vf.sh): u-boot's Linux bootargs cleared (with
# them the kernel's uart0 takes no input: the console prints, but reads
# nothing) and the device tree's memory set from u-boot's (else 4 GB of 8)
for c in ('setenv bootargs', 'fdt addr ${fdtcontroladdr}', 'fdt memory ${memory_addr} ${memory_size}'):
	cmd(c, 10)
for c in [x for x in os.environ.get('BEFORE', '').split(';') if x.strip()]:	# BEFORE='cmd;cmd': u-boot commands first
	cmd(c.strip(), 10)
# INI=name: plan9.ini by TFTP (one setting a line, spaces allowed) or,
# without TFTP=, that file of the card; else the card's plan9.ini
ini = os.environ.get('INI')
cmd('mw.b 0x40100000 0x0 0x10000', 10)
if ini and server:
	if not cmd('tftpboot 0x40100000 ' + ini, 60) or b'Bytes transferred' not in buf:
		sys.exit('tftpboot of ' + ini + ' failed')
else:
	cmd('mmc dev 1', 10)
	buf = b''
	if not cmd('fatload mmc 1:3 0x40100000 ' + (ini or 'plan9.ini'), 10) or b'bytes read' not in buf:
		sys.exit('fatload of ' + (ini or 'plan9.ini') + ' failed')
buf = b''
os.write(fd, b'bootm 0x60000000 - ${fdtcontroladdr}\r')
end = time.time() + after
typed = typelines()	# TYPE='a;b': lines for the bootargs prompt
if os.environ.get('FACTOTUM'):
	answer(end)
elif typed and wait(b'bootargs is', after):
	for x in typed:
		time.sleep(float(os.environ.get('TYPEGAP', '3')))
		os.write(fd, x.encode() + b'\r')
		read(5)
read(max(0, end - time.time()))
print('ok')
