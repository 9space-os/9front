# Patches for upstream 9front

Fixes made on the `gcc` branch (the gcc port of 9front) that are not about
gcc: they apply to 9front as it is, built with its own compilers.  Two
more (0026, 0027) come from the `main` branch's (then `ui`) HiDPI work and are useful
on 9front by themselves; some later ones come from `main`'s own work too
(the drivers, APE, the pager). Each one
is a patch for 9front (git://git.9front.org/plan9front/9front) branch `front`,
in `git format-patch` form, one change per patch, without the port's
`/* GCC port: ... */` markers.

They stay on the branch they come from as well (marked there) until
9front has taken or declined them.

- Base: `front` at `de0f71ba8` ("gefs: improve comments").
- Source: branch `upstream` of this repository (worktree
  `../tree-upstream`, see `dist/docs/upstream.md`), one commit per patch on top of `origin/front`.
- The numbers stay: a patch keeps its number for good (they are quoted in
  the branches' comments and in reviews). One 9front has taken moves,
  unchanged, to `archive/` (see "Archive" below); the series then has a
  gap there. Files are not regenerated as a whole: a new patch gets the
  next free number,

	git format-patch -1 --start-number N -o patch-upstream <commit on upstream>

  and `upstream` is rebased onto each new `front` (`dist/docs/upstream.md`),
  dropping the commits 9front has taken.

## Applying

On Unix: `git am sys/src/build/host/patch-upstream/0*.patch` on a checkout of `front`.
On 9front: `git/import` takes the files as they are.

All 31 apply as a series (on `f5df6bc0a`, on `origin/front` at
`82ddeb288`, 2026-11-10, at `00d3043a2`, 2026-11-12, and at `eb49f1f87`,
2026-11-12); 0032 to 0034 on them at `eb49f1f87` (2026-11-14); all 38 at
`6ae667969` (2026-11-15), 0039 to 0044 on them there (2026-11-16), 0045
on them there (2026-11-17), 0046 and 0047 on them there (2026-11-18);
all 59 at `cb9e5e7e9` (2026-11-19), 0060 on them there (2026-11-19), 0061 to
0063 on them there (2026-11-20), 0064 and 0065 on them there (2026-11-21),
0066 on them there (2026-11-23); the 58 not archived on `2f3a62877`
(2026-11-25), as files, unchanged (`git am --3way`); 0067 on `upstream`
there (2026-11-26); 0068 to 0075 on them there (2026-11-27, the series with
`git am --3way`); 0076 to 0080 on them there (2026-11-28, commits on
`upstream`); 0081 to 0085 on them there (2026-11-28; 0081 withdrawn); 0086 to 0117 on them there (2026-11-28); 0118 to 0120 on them there (2026-11-29); 0121 to 0124 on them there (2026-12-02); 0125 on them there (2026-12-09); after the rebase onto `4bd1d4ba0` (2026-12-17; 0064 and 0065 archived, 0066 and 0118 made anew from the rebased commits) the 114 not archived there, 0126 on them (2026-12-17), the series with `git am --3way`, the result equal to `upstream`. 0127 on them there (2026-12-19, a commit on `upstream`), 0128 on them there (2026-12-24, a commit on `upstream`); after the rebase onto `5f9dfc40f` (2026-12-24; 0036 archived) the 115 not archived there, the series with `git am --3way`, the result equal to `upstream`; 0132 to 0163 on them at `dea566aeb` (2026-12-28, commits on `upstream`); 0164 to 0167 at `786b39611` (2026-12-30, commits on `upstream`; each applies alone to `de0f71ba8` too); after the rebase onto `de0f71ba8` (2026-12-30) the whole series with `git am --3way`, the result equal to `upstream`.
Each applies alone too, except:

- 0009 needs 0007 (context: `vbump` in `rwstat`),
- 0010 needs 0007 and 0009,
- 0012 needs 0007 (context: `vbump` in `ropen` and `rcreate`).
- 0073 needs 0069 (walk's `Chan *volatile*`: without it gcc and clang
  refuse `&c[0]`; kencc takes it either way).

The commit messages end with a `Co-Authored-By:` line (the changes were
made with an AI assistant); drop it if 9front does not want it.

## How they were tested

- **Running**: the same code (apart from comments, and in `tcp.c` the
  port's own changes around it) runs in the `gcc` branch's system, built by gcc for amd64 and 386, booted in QEMU. Each
  patch below says which test found the problem and which one shows the
  fix. Most were found by the Rust port for 9front (`../9front-rust`: Rust's
  std test suite, cargo and rustc running on 9front, tokio).
- **9front's compilers**: on the `upstream` branch's sources and headers
  (not the gcc branch's), in a 9front guest: every `.c` of ext4srv,
  `ndb/cs.c` and `9/ip/tcp.c` (from `pc64` and `pc`) with `6c` and `8c`
  `-FTVw` (the mkfiles' flags); APE's `arm64/notetramp.c` with
  `7c -FTVw -p` against the patched `ureg.h`; `9/arm64/main.c` (0016)
  with `7c -FTVw`; `9/pc/sd53c8xx.c` (0017) with `8c -FTVw` (pc) and
  `6c -FTVw` (from pc64); `9/ip/devip.c` (0025) with `6c -FTVw` (pc64)
  and `8c -FTVw` (pc); `9/port/fault.c` (0023) with `6c -FTVw`
  (pc64), `8c -FTVw` (pc) and `7c -FTVw` (arm64). No errors, no warnings.
- **9front's compilers, 0048 to 0059**: on the `upstream` branch's
  sources and headers bound over the guest's, in 9space's system booted
  in QEMU (its `6c`, `8c` and `pcc` are 9front's compilers, built by
  gcc), each changed file's object made by its own mkfile:
  `archacpi`, `devswap`, `wifi` and `ethervgbe` for pc64 (`6c`) and pc
  (`8c`); APE's `sigset` (`6c` and `8c`), `sigprocmask`, `signal`,
  `fcntl`, `setvbuf` (`6c`), `ape/lib/9`'s `getenv` (`6c` and `8c`),
  `ape/lib/draw`'s `newwindow` and `scroll` (`6c`); reform's `shortcuts`
  (`6c`); and a `#if` on `INT8_MIN` to `INT64_MIN` with `pcc`. No errors,
  no warnings. 0048 changes comments only, 0063 a man page only. 0061 and 0062:
  `auth/factotum`'s `wpapsk`, `ip`'s `tftpfs` and `socksd`, each with
  `6c` (amd64) and `8c` (386) by their mkfiles, the same way: no errors,
  no warnings. 0060: `port/devsegment.c`
  with `6c` (pc64) and `8c` (pc), the same way. 0064 and 0065: not yet
  compiled with `6c`/`8c`; their code is the `gcc` branch's but for the
  member paths, built there for amd64, 386 and arm64.
- **9front's compilers, 0132 to 0163**: `upstream` with all of them built whole in a
  guest (`build-kencc.sh` with `KENCC_SRC`, 2026-12-28): 677 programs and the
  kernel pc64, no failed target. Built, not run: what runs is the same code in 9space,
  built by gcc.
- **9front's compilers, 0164 to 0167**: built whole in the same way (2026-12-30, 677
  programs, the kernel), and run: the git programs of that build, 9front's ten tests in
  `cmd/git/test` and each fault before and after its patch, in a guest whose kernel
  gcc built.
- **Not done**: a kernel and ext4srv built with 9front's compilers and run
  with these patches. The kernel conf (0014), riostart (0015) and the
  dist mkfile (0024) are not compiled code; the gcc branch makes its CD
  with the same commands in `sys/src/build/host/guest/boot/mkiso.rc`, which has
  the change of 0024.

## Archive

`archive/` holds the patches 9front has taken (as they were sent; 9front's
commit is its own form of the fix), and those a change of 9front's made
needless (marked "superseded"). On `upstream` and in the branches the
change is then front's.

| # | 9front's commit | |
|---|---|---|
| 0001 | `026e87832` devip/tcp: only hang up other sides rq when still pointing to us | 2026-11-22 |
| 0020 | `890656a50` devip/tcp: raise error(Ehungup) when other side already close | 2026-11-22 |
| 0023 | `71f7e9dd5` kernel: fix SG_FAULT handling (fix \|\| vs ? precedence bug) | 2026-11-22 |
| 0032 | `e58d29dbf` libaml: handle Store() to anonymous (Buffer)Field | 2026-11-22 |
| 0036 | `f6a9c243f` nusb/kb: get Collection Usage right. | 2026-12-24 |
| 0037 | `1dabff7ac` kernel/pci: configure bars also for base class codes (0x13, 0x14 and 0xFF) | 2026-11-22 |
| 0046 | `9bff2eaa5` nusb/cam: fix skipping the '-' dash in pformatwrite() | 2026-11-22 |
| 0049 | `74016e4ec` pc, pc64: default to 0 for pcibusno() when _BBN is missing from root bridge | 2026-11-22 |
| 0060 | `8dc821d7d` devsegment: fix ORCLOSE removes on segment directory | 2026-12-18 |
| 0061 | `11e6a6201` auth/factotum: fix wpapsk ptk calculation | 2026-11-22 |
| 0064 | superseded by `72e203661` kernel: new Mount/Mhead data structure (avoid holding Mhead lock during walks and unionreads) | 2026-12-17 |
| 0065 | superseded by `72e203661` (the same commit: `createdir` takes no lock across the clone) | 2026-12-17 |

## The patches

| # | Area | Kind |
|---|------|------|
| 0001 | ip/tcp: stale bypass pointer hangs up a reused conversation | bug fix, taken (`026e87832`, archive/) |
| 0002 | ip/tcp: full listener queue: keep the call in limbo, no reset | behaviour change |
| 0003 | ndb/cs: errors cut to 63 bytes | bug fix |
| 0004 | ext4srv: holes read block 0 of the disk | bug fix (data) |
| 0005 | ext4srv: "file not found" instead of "file does not exist" | bug fix |
| 0006 | ext4srv: truncating to the same length fails | bug fix |
| 0007 | ext4srv: qid.vers never changes | bug fix |
| 0008 | ext4srv: rwrite uses a stale file length | bug fix (data) |
| 0009 | ext4srv: wstat to a longer length fails | bug fix (stat(5)) |
| 0010 | ext4srv: old bytes come back after shorten and extend | bug fix (data) |
| 0011 | ext4srv: atime of a new file is 0 | bug fix |
| 0012 | ext4srv: exclusive-use files (DMEXCL) | new feature |
| 0013 | ape: arm64 Ureg layout differs from the kernel's | bug fix |
| 0014 | pc: xhci controller never registered | bug fix |
| 0015 | riostart: stats window can take the console's focus | bug fix |
| 0016 | arm64: the last cpu never comes up (sev lost) | bug fix |
| 0017 | sd53c8xx: boot hangs 600 s in scsiverify with SMP | bug fix |
| 0018 | ext4srv: a read of 0 bytes answers with a garbage count, ext4srv dies | bug fix |
| 0019 | ext4srv: remove and rename ignore the directory's permission | bug fix (permissions) |
| 0020 | ip/tcp: writes to a closed loopback peer vanish without an error | bug fix, taken (`890656a50`, archive/) |
| 0021 | ext4srv: reading on in a removed directory kills ext4srv | bug fix |
| 0022 | ape: lib9p's "file not found" is not ENOENT | bug fix |
| 0023 | fault: SG_FAULT segments let reads and writes through | bug fix, taken (`71f7e9dd5`, archive/) |
| 0024 | dist: the CD's ESP can overlap the end of the ISO | bug fix (data) |
| 0025 | ip: a closing conversation is given out again, its new connect hangs | bug fix |
| 0026 | truetypefs: antialiased subfonts (size `Na`) | feature |
| 0027 | vga: `cursorsize`, the software cursor scaled | feature |
| 0028 | aux/vga/mga4xx: register 0x14 of the attribute controller written past attribute[] | bug fix (found by gcc -O2) |
| 0029 | snap: a memory section's count ended one past its buffer | bug fix (found by gcc -O2) |
| 0030 | cwfs: readln put the NUL past the buffer on a long line | bug fix (found by gcc -O2) |
| 0031 | dossrv: a long name's checksum written past reserved[] | bug fix (found by gcc -O2) |
| 0032 | libaml: a store into the field Index gives was dropped | bug fix, taken (`e58d29dbf`, archive/) |
| 0033 | 9boot (efi): the boot device first, PXE through the firmware's MTFTP | bug fix |
| 0034 | bootrc: cdboot takes the ISO 9660 with this machine's init | bug fix |
| 0035 | kbmap: the maps sorted by name | bug fix |
| 0036 | nusb/kb: a collection's usage | bug fix, taken (`f6a9c243f`, archive/) |
| 0037 | pci: the BARs of a device of class 0xFF | bug fix, taken (`1dabff7ac`, archive/) |
| 0038 | nusb(4): cam's file is formats | documentation |
| 0039 | sam: journalv with snprint, not sprint | bug fix (a crash, only with -DDEBUG) |
| 0040 | sam: a file that does not exist yet is new when first read; a command on it under samterm was lost | bug fix |
| 0041 | ape/lib/9: exits and _exits with their argument in parentheses | bug fix |
| 0042 | postscript: the functions declared (atof, malloc, error's arguments wrong on a 64-bit machine) | bug fix |
| 0043 | compress, expr, antiword, spin: the functions they call declared (compress's utime) | bug fix |
| 0044 | news, zuke, pool, dma, doom, eqn, troff: no variable both changed and read without a sequence point | bug fix |
| 0045 | usbohci: bufferRounding on the last Td of an input transfer: a short last packet ends it | bug fix |
| 0046 | nusb/cam: format WxHxBPP-FOURCC in ctl: skip the '-' before the fourcc | bug fix, taken (`9bff2eaa5`, archive/) |
| 0047 | etheriwl: send the binding's time quota where the firmware has no DYNAMIC_QUOTA, not only where it has | bug fix |
| 0048 | kernel: the sources named instead of "stolen from" (comments) | provenance |
| 0049 | archacpi: a PCI root bridge without _BBN or _ADR is bus 0 | bug fix, taken (`74016e4ec`, archive/) |
| 0050 | ape: sigaddset refused most signals; sigprocmask with a nil set | bug fix |
| 0051 | ape: stdint.h's INTn_MIN usable in #if | bug fix |
| 0052 | ape: setvbuf with no buffer and size 0 wrote past malloc(0) | bug fix (memory) |
| 0053 | ape/lib/9: getenv returns a copy the caller frees, as Plan 9's | bug fix (memory) |
| 0054 | ape: a page fault's note is SIGSEGV | bug fix |
| 0055 | ape: fcntl with an unknown command fails with EINVAL | bug fix |
| 0056 | devswap: the pager waits instead of spinning when nothing can be freed or killed | bug fix |
| 0057 | reform/shortcuts: volume and mute under audio(3) as well | bug fix |
| 0058 | wifi: putrates wrote all rates again into the extended element | bug fix |
| 0059 | wifi: the link is up as soon as the access point is associated | bug fix |
| 0060 | devsegment: an ORCLOSE segment directory removed whatever was in its slot | bug fix, taken (`8dc821d7d`, archive/) |
| 0061 | factotum: wpapsk ordered the nonces by 6 bytes, not 32 | bug fix, taken (`11e6a6201`, archive/) |
| 0062 | ip/tftpfs, ip/socksd: sizeof(Udphdr) is 56 under 6c, udp(3) wants 52 | bug fix |
| 0063 | pipe(3): writes are atomic up to 65536 bytes, not "typically 32768" | documentation |
| 0064 | shr(3): a walk held the share's lock across the RPC to the mounted server: deadlock with a server removing its ORCLOSE entry at exit | bug fix, superseded (`72e203661`, archive/) |
| 0065 | chan.c: createdir held the mount head's lock across cclone (a walk RPC): the same deadlock | bug fix, superseded (`72e203661`, archive/) |
| 0066 | kernel: locals set after waserror() and read in its handler are volatile (mntwalk leaked a chan per failed walk) | bug fix |
| 0067 | ape: _dirfstat's second try with room for the stat's count (fstat failed for long names) | bug fix |
| 0068 | devvmx: eventparse frees the copy it made, not where q moved to | bug fix |
| 0069 | namec: c, e and m are volatile (changed after waserror, used by its handler: a chan closed twice and freed while in use) | bug fix |
| 0070 | devfs: mconfig's cb and mp are volatile (a leaked Cmdbuf, a half-made device left in its tree) | bug fix |
| 0071 | namec: the error handler frees e.off before nexterror too | bug fix |
| 0072 | mountfix: buf and nbuf are volatile (a freed buffer used again and freed twice) | bug fix |
| 0073 | syspipe: c is volatile (the clone leaked or a walked chan closed twice) | bug fix |
| 0074 | kernel: more locals changed after waserror and read after the jump back are volatile (sdmmc retried for ever, dosyscall's traced time) | bug fix |
| 0075 | mkrunetype: shift code points as uint (it read below mydecomp and never ended with clang); findlongchain follows an exception to its first code point | bug fix |
| 0076 | tr2post: print pointers with %#p, not %x (cut to 32 bits on amd64 and arm64) | bug fix |
| 0077 | text2post: print the magnification with %g, not %s (a double taken for a char *) | bug fix |
| 0078 | p9bitpost: c85 is a uchar array, cast it for %s | cleanup |
| 0079 | cpiofs: rdmagic's buf is uchar, cast it for %s | cleanup |
| 0080 | ethervgbe: print the descriptor's PCI address with %#08p (a uintptr on pc64, cut to 32 bits by %ulx) | bug fix |
| 0081 | *withdrawn*: ether8003's 8-byte clear (it would zero Laar, which the 16-bit path reads; see below) | withdrawn |
| 0082 | cec: muxproc clears the whole Muxproc, not sizeof a pointer | cleanup |
| 0083 | spf: spfinit clears the whole Squery, not sizeof a pointer (cidrtail and ptrmatch started as stack contents) | bug fix |
| 0084 | venti/fixarenas: readdisk fills len bytes with 0xFB past the partition, not sizeof a pointer | bug fix |
| 0085 | usbuhci: drop the port guess that never ran; two root ports, as the BSDs | cleanup |
| 0086 | gview: get_click_or_kbd clears expbits, not copies its last word | bug fix |
| 0087 | jpg/readv210: the size guess without a stat uses Pixels | bug fix |
| 0088 | screenlock: the user line's point is set when the picture cannot be read | bug fix |
| 0089 | mothra/libpanel: a chorded scrollbar release does not scroll | bug fix |
| 0090 | tr2post: parsebuf starts at buf; glyphout's fallback starts at mount 0 | bug fix |
| 0091 | etherdp83820: the receive refill allocates into bp; ifstat reads mibd by index | bug fix |
| 0092 | ethervirtio10: an ea= from plan9.ini is written to the device | bug fix |
| 0093 | etherm10g: myriforce takes 4096 or 2048, as meant | bug fix |
| 0094 | ape: getgrent's member list stops at the end of holdvec | bug fix |
| 0095 | 1c: the indirect-register test is || | bug fix |
| 0096 | 2c: the indirect-register test is || | bug fix |
| 0097 | abaco: compare the target name with "?" by its runes | bug fix |
| 0098 | aux/olefs: runestrecpy's end is nelem(rbuf) | bug fix |
| 0099 | aux/vga/att20c49x: take the mode's frequency when f[0] is unset | bug fix |
| 0100 | cifs: T2fssizeinfo tests unused, not the function free | bug fix |
| 0101 | htmlroff: getqarg's end is nelem(buf) | bug fix |
| 0102 | cifsd: the client's buffer size is taken only between 1024 and BUFFERSIZE | bug fix |
| 0103 | ndb/cs: tmp lives as long as host points into it | bug fix |
| 0104 | ndb/dn: certequiv compares a with b | bug fix |
| 0105 | scat: the expand syntax check is || | bug fix |
| 0106 | spred: cmdline stops before the end of buf | bug fix |
| 0107 | imap4d: a failed delete answers NO | bug fix |
| 0108 | upas/ned: the digit test compares with '9' | bug fix |
| 0109 | vnc: screenputc's wrap test is nelem(xbuf) | bug fix |
| 0110 | libcontrol: text's select syntax check is || | bug fix |
| 0111 | libscribble: a bad recognizer's error message is a string, not an uninitialized array | bug fix |
| 0112 | ape/bsd: rcmd closes the listener, not an unset fd2, when the command cannot be sent | bug fix |
| 0113 | ape/bsd: accept and listen refuse a socket type they have no network for | bug fix |
| 0114 | wavdec: a data chunk before the format chunk is refused, not decoded from stack contents | bug fix |
| 0115 | arm64/pciqemu: pcimaxdno is 31, the last device number (32 wrapped to device 0: every bus's device 0 scanned twice) | bug fix |
| 0116 | usbxhci: power a port again after an over-current has passed (it stayed off for good) | bug fix |
| 0117 | ape: access(R_OK|X_OK) opens OEXEC, not ORDWR (it needed write permission) | bug fix |
| 0118 | gefs: ctl's admin messages sent after the mutlk, not while holding it (a ctl write could deadlock the file system on a slow disk) | bug fix |
| 0119 | usbxhci: a bulk or interrupt transfer's TRB does not cross 64 KB (xHCI 6.4.1: in 64 KB pieces, a bounce buffer for one that crosses) | spec conformance |
| 0120 | usb: SuperSpeed bulk endpoints get their companion's bMaxBurst (nusb/lib, devusb's "maxburst n", usbxhci's endpoint context; usb(3)) | spec conformance |
| 0121 | dossrv: a track's I/O stops at the volume's end (a volume not a multiple of the sectors per track: the last track's write failed) | bug |
| 0122 | console: the window's kbmap is the system kbdfs's (a kbmap written in the serial console's window was lost) | bug |
| 0123 | gefs: a tail superblock that is not a block does not stop the load (gefs -g on a partition grown over old data: "invalid block type") | bug |
| 0124 | sdmmc: sdswitchfunc reads the switch status before changing the clock (the SD spec's CMD6 order, as Linux) | spec conformance |
| 0125 | kernel: the mount cache is coherent within the machine: a write drops what other opens of the file cached (with mount -C a reader kept a stale copy for good) | bug |
| 0126 | sdmmc: one block by the single-block commands (CMD17/CMD24), with the same retries | spec conformance |
| 0127 | kernel: a new clock frequency counts from now, not from the last fixed point (timesync's frequency made nsec and the time since boot stand still or jump) | bug |
| 0128 | arm64: spllo returns the old level (system calls could end with interrupts on, and a process run on with another's floating point registers) | bug |
| 0129 | etherigbe: the transmitter set up before lproc starts (else it could stay off: an interface that receives and never sends) | bug |
| 0130 | gefs: the name of a file renamed while it is open (it pointed to fswstat's stack) | bug |
| 0131 | kernel: an open of an exclusive-use file waits for the machine's own queued closes of it | bug |

### 0001 ip/tcp: don't hang up a reused conversation through a stale bypass pointer

*Taken by 9front as `026e87832` (2026-11-22, in its own form); the patch is in `archive/`.*

A spliced loopback connection has each side's `bypass` pointing to the
other. A side that reaches Closed clears only its own. When the other side
closed later, `tcpclose()` hung up the rq of whatever conversation the
stale pointer named, by then often a new one: a new listener on it got
"listen hungup", its clients "connection refused". Now it hangs up only a
peer that still points back, as `tcpbypass()` checks already.

Found by: tokio tests in the Rust port (echo servers on 127.0.0.1, one
after another in one program). Shown by: `../9front-rust/tests/async.sh`.

### 0002 ip/tcp: keep a call in limbo when the listener's queue is full

When the last ack of a handshake comes and the listener already has
`Maxincall` (10) calls queued, or no conversation is free,
`tcpincoming()` dropped the call and `tcpiput()` sent a reset. The client
has the connection as established at that point (its connect returned), so
it reads eof right away on a connection it was told is open.

Now the call stays in limbo and the ack is dropped, as BSD and Linux do with
a full backlog: `limborexmit()` resends the syn-ack (up to 5 times, about 4
s in all), the client acks again, and the call comes in once there is room.
Later segments of such a call (they ack the syn-ack, their seq is past
irs+1) are dropped too instead of answered with a reset; the client sends
them again. If no room comes in time the limbo entry expires as before and
the client's next segment gets the reset.

This changes behaviour only when a listener's queue is full or no
conversation is free. Limbo stays bounded by `Maxlimbo` (1000), and keeping
a call there still needs the peer to complete the handshake (know iss).

Found by: tokio's echo test, 20 clients at once ("early eof", now and then;
the console showed `Fsnewcall: incall queue full (10)`). Shown by: a listener
that takes no calls for a second while 30 clients connect
(`../9front-rust/tests/crates/tokioecho`): without the patch 20 of them read
eof at once, with it all 30 get their echo.

### 0003 ndb/cs: don't cut errors to 63 bytes

`rwrite()` read a failed lookup's error into `curerr[64]`, and `sendmsg()`
puts "cs: " in front: for a long name the reason was cut off
("cs: can't translate address no-such-host-abcdefghijklmnopqrstuvwxyz"
without ".invalid: dns: name does not exist"), so a program cannot tell a
missing name from other failures. Now `ERRMAX`.

Found by: the Rust port's DNS test (`tests/crates/tlsdns`). Shown by: `echo
-n 'tcp!no-such-host-abcdefghijklmnopqrstuvwxyz.invalid!80' >/net/cs`.

### 0004 ext4srv: read holes as zeros, not block 0 of the disk

`ext4_fread()` handled a hole (an unallocated block, physical block 0) only
in a partial first block. In the loop over whole blocks and in a partial
last block it read physical block 0 of the partition into the file, and a
run started with `if(!fblock_start)`, so after a hole the next data block
was read in the hole's place (the data after a hole came out shifted). Now
a run starts when it is empty and a hole reads as zeros.

Found by: the gcc port building itself on an ext4 image made by Linux's
`mkfs.ext4 -d`, which makes every all-zero block a hole: binaries, archives
and object files read wrong.

### 0005 ext4srv: say "file does not exist" as other file servers

A missing file gave "file not found". Plan 9 says "file does not exist"
(Enonexist), and programs look for it: APE maps only that to ENOENT, so a
POSIX program took a missing file on ext4 for a hard error.

Found by: gcc on ext4srv stopping at the first `-I` directory without the
header instead of trying the next.

### 0006 ext4srv: truncating a file to the length it has is no error

`ext4_ftruncate()` refused any length not below the file's ("space
preallocation not supported"), the same length too: a wstat of length 0 on
an empty file failed.

Found by: cargo on ext4srv (Rust's `File::set_len(0)` on a new file).

### 0007 ext4srv: change qid.vers with every change of a file

qid.vers was the inode's generation, which writes never change (0 for a new
file). The kernel caches a program's text by qid: a program rebuilt in place
(new contents, the same inode number) ran with the old text and the new data
("invalid opcode"). Now vers is generation + mtime + a count of the changes
(write, create, truncation) per inode since ext4srv started, so it differs
after every change, also within the same second.

Found by: `cargo build` on an ext4 image, running a program it had just
rebuilt in place.

### 0008 ext4srv: rwrite takes the file's length from its inode

An open file keeps the length it had at open. `rwrite()` fills the gap from
the end to the write's offset with zeros using that length: after another fid
had made the file longer, the fill wrote zeros over that fid's data; after
another fid had truncated it, the gap was not filled. Now the length is read
from the inode first.

Found by: Rust's std test suite on ext4srv (two handles to one file).

### 0009 ext4srv: a wstat to a longer length extends the file with zeros

stat(5): a wstat of length sets the file's length, and what is past the old
end reads as zeros. Every length went to `ext4_ftruncate()`, which only
shortens, so any longer length failed. Now zeros are written up to the new
length first, as `rwrite()` does past the end. Needs 0007.

Found by: Rust's std test suite (`File::set_len` to a larger size; POSIX
`ftruncate` through APE likewise).

### 0010 ext4srv: zero the rest of the last block when a file is shortened

`ext4_ftruncate()` frees the blocks past the new length but leaves the old
bytes in the rest of the new last block; extending the file again (0009)
showed them where it should read zeros. Now the rest of that block is zeroed
before truncating. Needs 0007, 0009.

Found by: Rust's std test suite (`set_len` shorter, then longer, then read).

### 0011 ext4srv: set atime of a new file

`rcreate()` set mtime and ctime but left atime 0 (1970).

Found by: Rust's std test suite (metadata of a new file).

### 0012 ext4srv: exclusive-use files (DMEXCL)

open(5): a DMEXCL file can be open by one fid at a time. ext4srv dropped the
bit, so locks built on it locked nothing. Now it is kept in the inode as
`EXT4_INODE_FLAG_UNRM` (chattr's `u`, unused by Linux), as DMTMP is kept as
NODUMP; reported in stat and in the qid (QTEXCL); set by create and wstat. A
second open of such a file fails with "file is locked" until the first fid
is clunked. Locks are not broken after a time (open(5) allows a server to). Needs 0007.

Found by: cargo and rustc on 9front, which lock their build directories with
DMEXCL files. Shown by: the Rust port's `tests/lock.rs` on `/tmp` of a guest
whose `/tmp` is ext4srv; `e2fsck` of the image afterwards is clean.

### 0013 ape: arm64 Ureg in the kernel's layout

`/arm64/include/ape/ureg.h` had r29 and sp in a union and type, psr, pc after
r30; the kernel's `/arm64/include/ureg.h` has r29, r30, sp, pc, psr, type.
APE's `notetramp.c` sets `u->pc` to continue a note in the signal handler:
it set psr instead, and every APE program on arm64 that caught a signal died
at pc 0 (built with 7c too). Now the kernel's layout.

Found by: the gcc port's APE signal test on arm64 (QEMU).

### 0014 pc: register the xhci controller (usbxhcipci first, as in pc64)

The `link` section of a kernel conf calls only the first name's link
function. pc had `usbxhci pci usbxhcipci`: `usbxhcilink()` is empty, so
`usbxhcipcilink()`, which registers the controller type, never ran and 9pc
found no xhci controller. pc64 has `usbxhcipci pci usbxhci`.

Found by: reading the 386 kernel's conf while porting it (pc64 has the
order that works). Not tested with an xhci device on 9pc.

### 0015 glenda's riostart: make the stats window first, not in the background

`window 0,0,161,117 stats` is the old syntax; window(1) makes such a window
from a background job, which can finish after the windows made below it. A
new window becomes the current one, so stats could take the focus from the
console window (console=0: rc on the serial line) and typed input went to
stats. `window -r 0 0 161 117 stats -lmisce` makes it at once through wctl.

Found by: the gcc port's disk and gui tests, which boot a terminal and type
into the serial console window: the input was lost on about every second
boot under KVM.

### 0016 arm64: wake each new cpu until it runs

`mpinit` starts the other processors with PSCI CPU_ON; they wait in
`_start`'s `wfe` for an event, and nothing sent one: on a QEMU that models
wfe exactly (QEMU 11) no other cpu came up and `synccycles()` waited
forever. A single `sev()` after CPU_ON (as bcm64 does) is not enough: when
it comes before the new cpu runs, it is lost; each cpu was then woken only
by the sev for the next one, and the last one never came up. Now `mpinit`
sends `sev()` until the new cpu has set `active.machs[i]` in `machinit`.

Found by: the gcc port's NIX branch, booting arm64 (QEMU virt, cortex-a72)
with 4 to 8 cpus: cpu3 of 4 never came up, also without NIX. Shown by: the
boot test with 4 cpus and the NIX tests with 6 and 8 (all cpus up).

### 0017 sd53c8xx: clear the SCSI reset interrupt in busreset

`busreset()` pulses SCSI RST, which raises a SCSI reset interrupt (SIST0
RST). `sd53c8xxenable` enables the interrupt only afterwards; the pending
interrupt then reaches `sd53c8xxinterrupt` late, with SMP on another
processor, after the SCRIPTS were started for the first command and wait
for a reselection. The handler sets `c->running = 0` for the old reset,
the next start (a write of DSP) is ignored by the running chip, and the
command times out after 600 seconds. `busreset` now reads ISTAT, SIST0,
SIST1 and DSTAT after the reset, which clears it.

Found by: the boot test with 4 cpus (QEMU lsi53c895a, KVM), which hung
in `scsiverify` now and then (kbdfs's open of the disk); traced with
QEMU's `lsi_*` trace events and gdb on the hung guest. Shown by: 21 boots
with 4 cpus without a hang, where it hung at the first before.

### 0018 ext4srv: set the read count before returning on a read of 0 bytes

`ext4_fread()` returned early for a size of 0 before setting `*rcnt`, so
`rread()`'s count stayed uninitialized and went out as the Rread count,
larger than msize: lib9p's `respond()` printed "msize = ... n = 0 Rread ...
count 724576" and aborted, ext4srv died and the mount hung. Go's os package
does reads of 0 bytes. Found by: `go test` of Go's std on an ext4 disk
(arm64 guest). Shown by: the same `go test` runs through.

### 0019 ext4srv: remove and rename need write permission in the parent directory

remove(5) needs write permission in the file's directory. `rremove()`
checked only that the user owned the file: a file in a directory of mode
0555 could be removed. The rename in `rwstat()` said it checked the
parent's permission but checked the file's own. Both check the
directory's now (`haveparentperm()`).

Found by: Go's os tests (`TestRemoveAllButReadOnlyAndPathError`) on an
ext4 disk. Shown by: in a 0555 directory rm and a rename are refused, in
0775 both work.

### 0020 ip/tcp: a write to a spliced loopback connection whose other end is closed fails

*Taken by 9front as `890656a50` (2026-11-22, in its own form); the patch is in `archive/`.*

When one end of a spliced (bypass) loopback connection closes, it clears
only its own link; `tcpbypass()` then dropped everything the other end
wrote, without an error: a writer never learnt that the peer was gone
(over the network a reset tells it). Now the write fails with Ehungup, as
a write to a closed queue does. The flush through `qsetbypass()` in
`tcpsplice()` does not get there: both links are set just before.

Found by: Go's net tests (`TestWritevError`: 1 GB written to a closed
connection without an error). Shown by: the same write fails at once
("i/o on hungup channel"), the test passes.

### 0021 ext4srv: reading on in a directory that shrank or was removed ends instead of crashing

`ext4_dir_entry_next()` seeks to the offset where the last read stopped.
Past the directory's size (it was emptied or removed since, as by a
recursive remove while it is open) the iterator has no entry, and
`it.curr` was dereferenced anyway: ext4srv died ("fault read addr=0x6")
and the mount hung. Now that is the end of the directory.

Found by: Go's os tests (RemoveAll) on an ext4 disk in the arm64 guest.
Shown by: a program that opens a directory of 500 files, reads one
entry, removes it all and reads on: ext4srv died at once, now the read
ends and the server keeps answering (9front-go `tests/prog/dirremove.go`).

### 0022 ape: lib9p's "file not found" is ENOENT

lib9p answers a walk to a missing file with "file not found" (`srv.c`),
which APE's errno map (`_errno.c`) did not know: errno was EPLAN9 for a
missing file in ramfs and every other lib9p server. Programs that only
probe for a file and go on at ENOENT stopped instead.

Found by: cgo on the live CD (9front-go): gcc in `/tmp` (ramfs) gave up
on the first include directory without the header ("./stddef.h: file not
found"). Shown by: the same build goes through, errno is ENOENT.

### 0023 fault: SG_FAULT segments fault on every access

*Taken by 9front as `71f7e9dd5` (2026-11-22, in its own form); the patch is in `archive/`.*

The check in `fault()` reads `(attr & SG_FAULT) != 0 || read? (exec
fault) : (attr & SG_RONLY) != 0`, but `||` binds tighter than `?:`: it is
`((attr & SG_FAULT) != 0 || read)? ...`, so a segment with SG_FAULT
faulted only where an exec fault would, and reads and writes went
through. zynq and cycv set SG_FAULT on their `axi` segment until the
FPGA is loaded. Now the `?:` is parenthesized as intended; segments
without SG_FAULT are not affected.

Found by: the gcc port's GPU branch, whose segment(3) revokes a segment
by setting SG_FAULT: a process could still read a revoked segment.
Shown by: its test `sys/src/build/host/tests/gpu/segrevoke` (a read of a revoked segment
faults).

### 0024 dist: room for the ESP past the ISO

`%.iso` appends 2 MB to the ISO and puts the ESP into the last whole
cylinder of fdisk's geometry (`a p1 $-1 $`). A cylinder can be larger
than 2 MB (heads*sectors*512 bytes, up to 255*63*512 = 7.8 MB; 4 MB at
1.5 GB), so that cylinder could begin inside the ISO and disk/format
wrote the FAT over its end, where mk9660 puts the Joliet tree. Now 16
MB, two whole cylinders of any geometry.

Found by: the gcc port's GPU branch, whose CD with Mesa grew to 1.5 GB:
xorriso reported the image as "recorded in interleaved mode", the Joliet
tree was overwritten. Shown by: the same CD made with 16 MB is clean.

### 0025 ip: closeconv keeps its reference until the conversation is Idle

`closeconv()` took `inuse` to 0 first and set the conversation Idle last,
after the protocol's close. `tcpclose()` can let go of the conversation's
lock in between: `tcpoutput()` drops it around `ipoput4()`/`ipoput6()` to
send the FIN. If the ack of that FIN came in meanwhile (Last_ack ->
Closed, on another processor or in the loopback reader), the
conversation was free by `Fsprotoclone()`'s test (`inuse` 0, the
protocol done with it), and a process opening `clone` got it and wrote
`connect`. Then `closeconv()` went on and set it Idle over that
process's Connecting (or Connected): `Fsconnected()` only moves
Connecting to Connected, and `connectctlmsg()` slept for ever on
`connected` while the TCP side was Established, often spliced already.
Now `closeconv()` drops its reference at the end, with the Idle, under
the lock; nothing else in the close looks at `inuse`.

Found by: dial(2) over loopback hanging under load (the Rust port's
parallel std net tests; reproduced with a program of four procs
listening, accepting and closing and twelve procs dialing 200 times
each: it hung after about a thousand dials in every run, with the
pristine kernel built by 6c too). Pinned down with a log of the
conversations' events read through gdb: on every hung dialer's
conversation the previous owner's `closeconv()` ended after the
dialer's connect had begun. Shown by: the same program with 12, 24 and
50 dialing procs runs to the end, repeatedly.

### 0026 truetypefs: antialiased subfonts (size "Na")

A size followed by `a` (`/n/ttf/Go-Mono.ttf.26a/font`) gives grey (`k8`)
subfonts: each glyph rasterised at four times the size, a pixel the
share of its 4×4 pixels there that are set; without the `a` the
subfonts are one bit deep as before.  Found by: the `main` branch's (then `ui`)
HiDPI (fonts of 26 and more pixels for a scale of 2 looked jagged one
bit deep).  Shown by: the `main` branch's (then `ui`) sys/src/build/host/tests/ui `hidpi.rc` (wsys -S 2
gives its text windows and programs `Go-Mono.ttf.26a`, 31 pixels high,
drawn through it).  Compiled with `6c -FTVw` and `8c -FTVw` against
the `upstream` branch's headers in a 9front guest; no errors, no
warnings.

### 0027 vga: cursorsize, the software cursor scaled for a monitor with many pixels to the inch

vgactl's `cursorsize n` (16 to 64) draws the software cursor `n` pixels
big, its 16×16 picture scaled (nearest) and its offset with it; reading
vgactl gives the size; hardware cursors stay 16×16.  Shown by: the `ui`
branch's sys/src/build/host/tests/ui `hidpi.rc` (VESA, software cursor: 32, 24, 16 read
back at scales 2, 1.5, 1).  `devvga.c` (pc, and pc64 from `../pc`) and
`port/swcursor.c` compiled with `8c -FTVw` (pc) and `6c -FTVw` (pc64)
against the `upstream` branch's headers; no errors, no warnings.  Not
done: a kernel built by 9front's compilers booted with it.  (The `ui`
branch also passes the size to its GPU drivers' cursor planes; that
part needs its devgpu and is not here.)

### 0028 aux/vga/mga4xx: attribute[] holds registers 0x00-0x14

`init` and `load` run over the attribute controller's registers 0x00 to
0x14 (`i < 0x15`), writing and reading `mga->attribute[i]`, but the array
had 0x14 entries: register 0x14 went one byte past it, into the next
field of the `Mga` struct.  Found by gcc's `-Waggressive-loop-optimizations`
when the gcc branch's userland went to `-O2` (gcc may then end such a
loop early).  The file is the same on `front`; the patch touches nothing
else of the series.  Built with gcc -O2 on the main branch (aux/vga);
not done: compiled with 9front's own compilers, run on a Matrox card.

### 0029 snap: room for the NUL after a memory section's 12-byte count

`readsnap` reads a memory section's segment count with
`Bread(b, buf, 12)` and ends it with `buf[12] = 0`, one past `char
buf[12]`.  The buffer is 13 bytes now.

### 0030 cwfs: readln leaves room for the NUL

`readln` stored up to `len` characters and then the NUL after them: a
line of 4096 characters or more in the users file put the NUL one past
the static `buf`.  It stores `len-1` now (`while(--len > 0)`).

### 0031 dossrv: a long name's checksum into the field at offset 13

`putnamesect` wrote the checksum of a VFAT long name's slot as
`ds.reserved[1]`, past `Dosdir`'s one-byte `reserved`; offset 13, where
the slot keeps the checksum, is `ctimetenth`.  The same byte as before,
written through the field that is there.

0029 to 0031 were found by gcc's `-Wstringop-overflow` when the main
branch's userland went to `-O2`; built there with gcc -O2 (snap, cwfs,
dossrv), dossrv run by the CD's boot (9fat).  Not done: compiled with
9front's own compilers.

### 0032 libaml: a store into the field Index gives

*Taken by 9front as `e58d29dbf` (2026-11-22, in its own form); the patch is in `archive/`.*

`store()` took only references and names as its target; the buffer
field `Index` returns fell into the default case and `Store (x, Index
(BUFF, i))` changed nothing, without an error. A Lenovo ThinkBook 16 G7
ARP's ATIF method (function 0x10, the brightness curve) fills its reply
buffer so: amdgpu got the previous call's reply, read 128 data points
from it where 99 fit, and wrote past its buffer. Now `rwfield` writes
such a target.

Found by: the main branch's amdgpu on that laptop (a pool panic, the
block's malloc tag naming `initialize_backlight_caps`; the method read
from the laptop's SSDT). Shown by: the main branch's `sys/src/build/host/tests/gpu`
(`nfst.py`, an SSDT with that store, loaded by QEMU's `-acpitable`,
evaluated through aux/acpi). `libaml/aml.c` compiled on the `upstream`
branch's sources with `6c -FTVw` and `8c -FTVw` in a 9front guest: no
errors, no warnings.

### 0033 9boot (efi): the boot device first, PXE through the firmware's MTFTP

- plan9.ini and the kernel are looked for first on the device the
  loader came from (LoadedImage's DeviceHandle; a partition counts as
  its disk by the device path): with another system's ISO or disk
  before the stick, 9boot took that one and stopped at its prompt
  ("no bootfile").
- PXE: files are read with the firmware's `Mtftp`; 9boot's own UDP
  TFTP is the fallback and checks the server's port (RFC 1350). The
  ThinkBook's `UdpRead` returned a new packet's port with the previous
  packet's data: blocks came twice, the kernel was garbage. The server
  is taken from the PXE reply, the proxy offer or the DHCP ack (proxy
  DHCP beside the router).
- ISO: sectors through a 4096-aligned buffer, blocks up to 4096 bytes.

Built with 9front's compilers (8c/6c, `sys/src/build/host/guest/build-boot.sh` in
a guest). Shown by: the ThinkBook booted by PXE (proxy DHCP, dnsmasq),
the main branch's `sys/src/build/host/tests/iso` (a disk booted with another ISO before
it, UEFI).

### 0034 bootrc: cdboot takes the ISO 9660 with this machine's init

With `cdboot`, `local.rc` took the first 9660 file system as the root,
another system's ISO before ours too. `cdsystem` mounts each and takes
the first with `/$cputype/init`, else the first as before. Shown by:
the same `sys/src/build/host/tests/iso` case.

### 0035 kbmap: the maps sorted by name

kbmap listed `/sys/lib/kbmap` in the order its file server reads the
directory: alphabetical from hjfs and cwfs, any order from others (the
main branch's ufs serving a root from a Linux host). It sorts the names
now. Shown by: kbmap on a machine booted by PXE with that root. Not
done: compiled with 9front's own compilers.

### 0036 nusb/kb: a collection's usage

*Taken by 9front as `f6a9c243f` (2026-12-18); the patch is in `archive/`.*

`repparse1` cleared the local items at a Collection, then read its usage
from `l[Nu]`, past the list of usages (the first is `l[Nl]`): every
collection's usage was only its page, and `hidparse`'s check for a
touchscreen's finger (0x0D0022) that is not touching never matched. The
usage is taken before the locals are cleared now. Found by: the main
branch's precision touchpad code (aux/i2chid, `sys/src/build/host/tests/hid`), which looks
for the touchpad's collection 0x0D0005. Not done: compiled with 9front's
own compilers, tried on a touchscreen.

### 0037 pci: the BARs of a device of class 0xFF

*Taken by 9front as `1dabff7ac` (2026-11-22, in its own form); the patch is in `archive/`.*

`pciscan` read and sized the base address registers only for the classes
it lists; a device that fits no class (0xFF: Realtek's PCI Express card
readers) kept `p->mem[]` empty, and its driver found no registers. Class
0xFF is read as the others now. Found by: the main branch's rtsx driver on
a Lenovo ThinkBook 16 G7 ARP (RTS522A: "no registers", while Linux shows
BAR 0 at 0x98900000 and 9front's `#$/pci/3.0.0raw` has it too). Shown by:
the card reader then reading an SD card. Not done: compiled with 9front's
own compilers.

### 0038 nusb(4): cam's file is formats

The page named the file of a camera's resolutions and frame rates
`format`; nusb/cam serves `formats`. Found by: reading it on a laptop's
camera.

### 0039 sam: journalv with snprint, not sprint

sam built with `-DDEBUG` writes its protocol with samterm to
`/tmp/sam.out`; `journalv` called `sprint(buf, sizeof(buf), "%lld", v)`,
the buffer's size as the format, and sam crashed at the first vlong
(samterm's `Tstartcmdfile`). Found by: the main branch's reference
workflow test (`sys/src/build/host/tests/workflow`), reading sam's journal under samterm.
Shown by: the journal then complete (`Tstartcmdfile`, its pointer, the
`H` messages after it), with a sam built by gcc. `mesg.c` of the
`upstream` branch compiles with `6c -FTVw` and `8c -FTVw`, with and
without `-DDEBUG` (6c), in a 9front guest; no warnings.

### 0040 sam: a file that does not exist yet is new, not an error, when first read

Under samterm, sam reads a file only when a command first needs it
(`cmdexec` → `load` → `edit(f, 'I')`). For a file that does not exist
yet, `edit` ended in `error_r(Eopen, ...)`, which cancels the command
that caused the read: `sam newfile`, then `a/text/` typed in the
command window appended nothing (samterm showed only `?can't open`), and
`w` wrote an empty file. With `sam -d` the same read happens at the
start, outside any command, so nothing was lost there. Now the first
read of a file that does not exist (`access(..., AEXIST)` fails) warns,
`no such file`, and leaves it new and empty; the command goes on. Any
other failure to open it (no permission, ...) is still an error, so that
`w` cannot write an empty buffer over a file that is there. Found by:
the main branch's reference workflow test (`sys/src/build/host/tests/workflow`): `w` wrote
`#0`; sam's journal (0039) showed the `a` command arriving and `can't
open` cancelling it. Shown by: the same steps then writing the 15
characters, under samterm in wsys and with `sam -d`. sam's `.c` files
of the `upstream` branch compile with `6c -FTVw` and `8c -FTVw` in a
9front guest; no warnings.

### 0041 ape/lib/9: exits and _exits with their argument in parentheses

APE's Plan 9 compatibility header (`/sys/src/ape/lib/9/libc.h`) defined
`exits(s)` as `exit(s && *(char*)s ? 1 : 0)`: an argument with an
operator of lower precedence than `&&` came apart, so
`exits(nfail ? "fail" : nil)` gave `exit` the string `"fail"` (a pointer
as its status) instead of 1. Found by: gcc, once int-conversion was an
error again (the main branch's `sys/src/build/host/tests/guest/ape9test.c`). Not done:
compiled with 9front's own compilers (a macro; nothing in the tree used
it with such an argument).

### 0042 postscript: the functions declared

The postscript programs on APE are compiled with `pcc -B` and called the
C library's and `common`'s functions undeclared, as returning `int`. On
a 64-bit machine that is wrong where they do not: `postreverse`'s `atof`
gave the file's `%%Version` as garbage, `download`'s `malloc` and
`realloc` lost the high half of their pointers, and `common/misc.c`'s
`error` took its arguments as `unsigned int` while its callers pass
strings for its `%s`. `common/ext.h` now includes `stdlib.h`, `string.h`
and `unistd.h` for the programs on APE (`tr2post`, a native program, is
left alone) and declares `common`'s functions; `error` is variadic
(`vfprintf`), `lineno` and `position` (longs) are printed with `%ld`;
each program declares its own functions before their use; `tcpostio` is
compiled with `_POSIX_SOURCE` (it calls `read`, `fork`, `select`) and
takes its child's status from `wait` in an `int` (an `unsigned long` got
4 of its 8 bytes on amd64); its own `getline` is `fdgetline` (POSIX 2008
has a `getline` with other arguments, which an APE with it declares). Found by: gcc's implicit-function-declaration
(an error since GCC 14). Shown by: the programs compiled by gcc with no
implicit declaration left; with 9front's own `mk` in a 9front guest
(amd64 `pcc`/`6c`, 386 `pcc`/`8c`) they compile as on `front` (6c's
"argument prototype mismatch" found `tcpostio`'s `wait`). Not done: the
programs run on PostScript input.

### 0043 compress, expr, antiword, spin: the functions they call declared

`compress`: `unistd.h` and `utime.h` (with `_POSIX_SOURCE`), a prototype
for `foreground`, and `utime` given a `struct utimbuf` (it was a
`time_t[2]`, which 6c rejected once `utime` was declared); `expr`:
`stdlib.h`, `string.h`, `unistd.h` (it calls `write`) with
`_POSIX_SOURCE`, its own and `regexp.h`'s functions declared, its old
`char *malloc();` gone; `antiword`: `strcasecmp` and `getopt` declared
(9front's APE has them in no POSIX header); `spin`: `stdlib.h` for
`exit`. Found and shown as 0042.

### 0044 news, zuke, pool, dma, doom, eqn, troff: no variable both changed and read without a sequence point

gcc's `-Wsequence-point` found seven expressions whose result C leaves
undefined, as every compiler may order them: `news`
(`if((d = dirstat(dir))==nil | hi==d->qid.vers)`: `|` for `||`, so a
nil `d` was read), `zuke` (`*f++ = clip16(*f * g)`: the sample scaled
could be the next one), libc's `pool` (`*lp++ = sig ^ (lp - v)`: the
fill pattern's offset with `lp` before or after its `++`), `pc/dma`
(`pa` assigned on one side of `!=`, read on the other), `doom`
(`eventtail = (++eventtail)&...`), `eqn` (`n = n%2 ? n : ++n`) and
`troff` (`numtabp[ST].val` assigned twice in one expression). Each made
explicit. Found by: a build with `-Wsequence-point` (the gcc branch now
builds with `-Werror=sequence-point`). Not done: compiled with 9front's
own compilers.

### 0045 usbohci: bufferRounding on the last Td of an input transfer: a short last packet ends it

Under QEMU's `pci-ohci` no USB device was ever attached ("no data from
device", then "too many attaches"), with 9front's own release as well:
the configuration descriptor is read asking for more bytes than the
device has. Without the R (bufferRounding) bit QEMU retires such a Td
with "data underrun" and leaves CBP as it was (real controllers advance
it), which `qhinterrupt` took for 0 bytes. With R the controller reports
the bytes through CBP and does not halt the endpoint; FreeBSD, OpenBSD
and Linux set it. Only on the last Td of an input transfer: a short
packet before it still stops the endpoint. Found and shown by the gcc
branch's `sys/src/build/host/tests/usb` (a stick on OHCI: root hub, `/dev/sdU*`, sector 0
read back; now passes on xHCI, EHCI, UHCI and OHCI). Not done: compiled
with 9front's own compilers.

### 0046 nusb/cam: format WxHxBPP-FOURCC in ctl: skip the '-' before the fourcc

*Taken by 9front as `9bff2eaa5` (2026-11-22, in its own form); the patch is in `archive/`.*

Writing back what `ctl` reads, `format 640x480x16-YUY2`, failed with
"invalid argument": after the bits per pixel the parser was left on the
`-`, so the fourcc had five characters and was compared as `-YUY`. Only
the short form `format WxH` worked. Found on real hardware: a ThinkPad
X1 Carbon 3rd's integrated camera (04ca:7049, YUY2 only) booted by PXE;
the fix shown there (switching to `1280x720x16-YUY2` and back, a frame
read in each). Not done: compiled with 9front's own compilers.

### 0047 etheriwl: send the binding's time quota where the firmware has no DYNAMIC_QUOTA, not only where it has

`setbindingquotas` sent the TIME_QUOTA command only where the firmware
has the DYNAMIC_QUOTA capability (capa[1] bit 12), the one case where
it sets the quotas itself; OpenBSD's `iwm_run` sends it exactly where it
lacks it. A Wireless 7265 (`iwm-7265-17`) never got one: frames to it
waited for the next beacon (round trips up to 100 ms, a sawtooth over
ping intervals) and it sent ~250 frames a second, ~2 Mbit/s. Found and
shown on a ThinkPad X1 Carbon 3rd booted by PXE, 9space's kernel (its
etheriwl also has 802.11n and 5 GHz): with the quota ~1 ms and ~22
Mbit/s each way. The entries carry `low_latency` where the firmware's
API has QUOTA_LOW_LATENCY (38), as `iwm_update_quotas`. Not done:
compiled with 9front's own compilers; run on 9front's own driver.

### 0048 kernel: name the sources instead of "stolen from"

Comments only. `ethervgbe.c`'s register layout follows FreeBSD's vge(4)
(`if_vgereg.h`); Bill Paul's BSD notice is now kept in full. The omap and
mt7688 `fpi.c` name their origin: Plan 9 from Bell Labs' ARM kernels,
after an original by ark (Plan 9 Foundation, 9front authors; MIT).

### 0049 archacpi: a PCI root bridge without _BBN or _ADR is bus 0

*Taken by 9front as `74016e4ec` (2026-11-22, in its own form); the patch is in `archive/`.*

`pcibusno` failed for a root bridge (PNP0A03, PNP0A08) with neither
`_BBN` nor `_ADR`. ACPI allows `_BBN` to be left out there, and then it
means bus 0; QEMU's generated DSDT does exactly that. Every `_PRT` under
such a bridge was dropped, so ACPI routed no PCI interrupts.

### 0050 ape: sigaddset takes every signal; sigprocmask with no set changes nothing

`stdsigs` or'ed the signals' numbers, not their bits:
`SIGHUP|...|SIGUSR2` is 15. So `sigaddset` refused every signal whose bit
is not in 15 (SIGTERM, SIGCHLD and others), and `sigfillset` filled in
15. It now holds each signal's bit, the job-control signals included.
`sigprocmask(how, nil, &old)`, POSIX's way to read the mask, read
`*set` through the nil pointer.

### 0051 ape: stdint.h's INTn_MIN usable in #if

`INT8_MIN` to `INT64_MIN` were casts, which `#if` refuses; C99 7.18.2
wants them usable there (libxkbcommon's `state.c` tests them). They are
now written as the most negative values without a cast, and their types
stay as before (int, long long).

### 0052 ape: setvbuf with no buffer and size 0 allocates BUFSIZ

`setvbuf(f, nil, _IOFBF or _IOLBF, 0)` asks stdio to choose the buffer.
It did `malloc(0)` with a buffer length of 0, and the writes then ran
past it into the heap (SDL does this call). Now it allocates BUFSIZ.

### 0053 ape/lib/9: Plan 9's getenv for Plan 9's sources, a copy the caller frees

libdraw built for APE (`newwindow.c`, `scroll.c`) frees what `getenv`
returns, as with Plan 9's `getenv`. APE's `getenv`, however, returns the
string inside the environment, which was then freed and used again.
`ape/lib/9`'s `libc.h` now maps `getenv` to `_getenv9`, with Plan 9's
semantics: the `/env` file is read at the call into a copy of its own,
and a list's NULs become blanks.

### 0054 ape: a page fault's note is SIGSEGV

For a page fault the kernel posts "sys: trap: fault read addr=..."
(`port/fault.c`). APE's table had only the older texts (bus error,
address error, TLB), so the fault never reached a SIGSEGV handler and
ended the program instead.

### 0055 ape: fcntl with an unknown command fails with EINVAL

`fcntl`'s switch had no default case: an unknown command returned 0.
Mesa's `os_dupfd_cloexec` asks for F_DUPFD_CLOEXEC, which APE lacks, and
took the 0 as the new descriptor (stdin). POSIX wants EINVAL.

### 0056 devswap: the pager waits instead of spinning when nothing can be freed or killed

The pager could hold a processor for good when memory was full and
only the host owner's noswap processes were left. Either `killbig` found
nobody to kill and the pager tried again at once, or the process it had
killed could not exit (its mount RPC waited for the flush of a server
that was itself waiting for pages) and `killbig` said "try later" over
and over. `killbig` now returns Killed, Exiting or Nokill. The pager
waits 100 ms for an exit, and 1 s when nobody may be killed, printing
"pager: out of memory, no process to kill" once. FreeBSD's pagedaemon
likewise goes on to its next pass when `vm_pageout_oom` finds no
process. Shown in QEMU (256 MB, a ramfs filled past memory, every
process noswap): QEMU used 2000 ticks of processor time in 20 s before,
14 after. The deadlock itself remains (the server holds the pages), but
it no longer burns a processor.

### 0057 reform/shortcuts: volume and mute under audio(3) as well

`shortcuts` assumed reform's audio driver. Under audio(3), "master +3"
sets the volume to 3%, not 3 more, and there is no "master toggle".
Volume up and down now try "mix" first; otherwise they set master from
what `/dev/volume` says, kept between 0 and 100. Mute remembers the
volume and restores it where the device has no toggle.

### 0058 wifi: putrates writes the rates past 8 into the extended element, not all of them again

With more than 8 rates, `putrates` cut the supported rates element to 8
and then wrote all n rates again into the extended supported rates
element (50), with length n. The first 8 rates appeared twice, and probe
and association requests grew n bytes longer than their rates. The
extended element now holds the rates after the first 8, with the basic
rates first in both elements as before.

### 0059 wifi: the link is up as soon as the access point is associated

The status showed "associated" (or "blocked", waiting for the WPA
handshake) up to 500 ms before `ethersetlink(1)`, which only came with
`wifsproc`'s next round. devether drops what is sent while the link is
down, so the first packet after an association was lost (the first ping
to a new access point). `setstatus` now raises the link when the bss
becomes associated or blocked.

### 0060 devsegment: an ORCLOSE segment directory removes the segment it made, not whatever is in its slot

`segmentclose` removed the segment of a chan created with ORCLOSE by
its slot number. If that segment had been removed by name meanwhile and
another one created in the same slot, the close removed the other one.
The chan now keeps a reference to the segment it made and removes it
only if the slot still holds it. Found while making 9space's GPU drivers
create their segments ORCLOSE (so that a driver the pager kills leaves
none behind), by reading the code: no test provokes the slot reuse
itself. The same change runs in 9space's system in QEMU under
sys/src/build/host/tests/gpu (its killdrv check: the driver killed while vkcube draws,
none of its segments left). Not done: run on 9front's own kernel.

### 0061 factotum: wpapsk orders the nonces by all 32 bytes, not the first 6

*Taken by 9front as `11e6a6201` (2026-11-22, in its own form); the patch is in `archive/`.*

`calcptk` compared the supplicant's and the authenticator's nonces with
`memcmp(..., Eaddrlen)`: their first 6 bytes. IEEE 802.11i's PTK takes
Min(ANonce, SNonce) || Max(ANonce, SNonce) over all 32 bytes, so nonces
equal in their first 6 bytes (2^-48 of the handshakes) gave another PTK
than the access point's, and that handshake failed. Found by reading
the code. Shown by the `gcc` branch's `sys/src/build/host/tests/guest` wpatest: a factotum
of its own, the PTK through its rpc file against values computed from
the standard on the host (Python's hashlib and hmac; the PBKDF2 path
checked against the standard's H.4 vector): nonces equal in their
first 6 bytes give 613c14ef... with the old code, 27177eee... (right)
with this one.

### 0062 ip/tftpfs, ip/socksd: the UDP header Udphdrsize bytes, not sizeof a struct around it

Both use udp(3)'s `headers` form through a struct of a `Udphdr` and
the data after it, with `sizeof(Udphdr)` as the header's length.
udp(3) takes the first `Udphdrsize` (52) bytes as the header. 6c pads
every struct to 8 bytes at its end (`cc/dcl.c` `sualign`, `6c/swt.c`
`Asu2`): `sizeof(Udphdr)` is 56 and the data starts at 56, so tftpfs on
amd64 sent 4 bytes of padding in front of its requests and read every
reply 4 bytes too far on (its opcode and block number skipped); socksd's
UDP relay likewise. 8c pads to 4, and 52 comes out right by chance. Now
one byte buffer, the header at 0 and the data at `Udphdrsize`. Found by
comparing every struct's layout under gcc with 6c's rules (the `gcc`
branch's port checks; gcc gives 52). Not done: tftpfs run against a
TFTP server on 9front amd64.

### 0063 pipe(3): writes are atomic up to 65536 bytes, not "typically 32768"

The kernel's queues take a write whole up to `Maxatomic`, 64*1024
(`port/qio.c`), and `qwrite` splits a longer one into pieces of that
size; devpipe writes through `qwrite`. `Maxatomic` has been 64 KB at
least since the sources of 2011 (the first import); the page still said
32768.

### 0064 shr(3): a walk into a share's mounts without the share's lock

Superseded by 9front's `72e203661` (2026-12-16): the unions are arrays,
`uniondir` gives a reference to one member without holding the head's
lock across the walk; archived.

`shrwalk` held the share's `rlock` across the walk into each mount, an
RPC to the file server mounted there. A server that removes its entry
as it exits (ORCLOSE: `shrremove`'s `wlock`) then waited for that
`rlock` while the walk waited for the server's answer, which never
came: its pipe stays open until its exit, which waited. Both hung for
good. Found with a GPU driver posted in `/shr/gpu/N` (9space's gpu(4)),
killed while clients walk into its tree: about one run in ten, nearly
every run with a loop walking there across the kill. Kernel stacks:
the server's last proc in `pexit`, `closefgrp`, `cclose`, `shrremove`,
`wlock`; the client in `shrwalk`, `mntwalk`, `mountrpc`, `rpcattn`. The
walk now goes on references to the mounts' chans taken under the lock,
as `findmount` does with a name space: with it no hang in ten runs of
the loop that hung two in three.

### 0065 chan.c: createdir clones the mount without the mount head's lock

Superseded by 9front's `72e203661` (2026-12-16): `createdir` returns a
reference to the MCREATE mount, the caller clones it; archived.

`createdir` held the head's `rlock` across `cclone` of the MCREATE
mount, a walk: an RPC to the server mounted there. An unmount or a
share entry's removal (`wlock`) behind it then waited for a server that
may itself be waiting to go, the deadlock 0064 removes from shr(3)'s
walk. The clone now goes on a reference taken under the lock, as
`findmount` does. Not seen hanging; found reading for 0064's pattern.

### 0066 kernel: locals set after waserror() and read in its handler are volatile

After error()'s longjmp a local that changed after its waserror() is
indeterminate unless volatile (C11 7.13.2.1); a compiler that keeps it in
a register gives the handler its value at waserror() time. Built with gcc,
devmnt's mntwalk read `alloc` as 0 and lost the clone chan of every failed
walk: 300 failed walks leaked 524 KB in a union directory, a gcc-built
kernel ran out of heap during a build; a kencc kernel of the same source
leaked nothing. The others of the pattern, found by reading each handler
(tree's sys/src/build/host/check/find-clobbered.py lists the candidates): write (n:
the chan's offset not restored), tlswstat (d), wifictl
(cb), pcmread/pcmwrite (m). shrcreate's nc was one too until 9front's
`72e203661` (since then it is set before the waserror only). namec's c is not among them: its address goes
to walk and domount, so it lives in memory. Tested: the walk leak with a
gcc kernel on an installed 9space (gone, and a whole gccmk build kept the
kernel heap at 5.7-7.1 MB); the six files with `6c -FTVw` in a guest
(devmnt, devshr, devtls, sysfile from `upstream`; devi82365 and wifi in
`main`'s form, whose headers the guest has).

### 0067 ape: _dirfstat's second try with room for the stat's count

A stat reply too short for the buffer gives the size needed in its first
16 bits, without those two bytes. `_dirstat` asks again with
`BIT16SZ+nd`, `_dirfstat` asked with `nd` alone, two bytes short, and
failed a second time: fstat failed for every file whose stat outgrows the
first buffer (`STATFIXLEN+64`), a name of more than about 45 bytes for
glenda's files. gcc's cc1 opens a file and fstats it, and called such a
file missing (Mesa's `intel_nir_lower_non_uniform_barycentric_at_sample.c`,
found building 9space on itself on a ThinkPad X1; ratrace showed Fstat
returning 2). Tested with file names of 40 to 56 bytes and the native gcc
on the installed system: before the fix from 47 bytes on no such file,
after it (gcc relinked with the fixed libap) all compile.

### 0132 to 0140: found by 9space's own tests (`sys/src/tests`, atfrun(1), 2026-12-27)

- 0132 gefs, 0134 hjfs: a file cut by wstat and grown again showed its old data;
  gefs also never freed the blocks cut off. Cases `fs/t_gefs`, `fs/t_hjfs`.
- 0133 gefs: qid.vers of an open file after a write.
- 0135 dossrv: truncfile freed a cluster in use and left the chain without an end.
- 0136 dossrv: ORCLOSE. 0137 dossrv: directories opened for writing, DMDIR by wstat.
- 0138 libc: brk of the address space's end.
- 0139 libmemdraw/test/drawtest: the reference and x8.
- 0140 kernel: fixedseg gives back the pages of idle programs once before Enomem;
  9space's fixedseg differs, the change is carried over by hand.

Each applies alone.
The same code runs on 9space (gcc) on amd64, 386, arm64 and riscv64, except 0140.
Not for 9front: AES-GCM (libsec), sin's and awk's -0 and gefs's wstat mtime are gcc's
alone: with kencc long has 32 bits and -x is 0-x.

### 0141 to 0144: found by the tests for TLS and IP (`kernel/t_tls`, `kernel/t_ip`, 2026-12-27)

- 0141 devtls: after a close notify the second read said "tls error", not "tls hungup".
- 0142 dial(2): a netdir like /tmp/net without a connection server.
- 0143 ip: del of a route whose next hop no interface reaches any more.
- 0144 tcp: hangup over the loopback bypass left the other side reading forever.

Each applies alone.

### 0145 to 0163: found by the tests of the libraries (`sys/src/tests/lib`, 2026-12-27/28)

- 0145 libsec: a TLS server with a negative exponent in its certificate's RSA key
  ended every client in mpexp (`lib/t_tlshand:badkey`). The one to send first; it
  applies alone to `front`.
- 0146 libsunrpc: the server's connections over TCP were closed at once; an empty
  record ended the program. Nothing in the tree uses the server's side.
- 0147 libttf: use after free, damaged fonts.
- 0148 libhtml: a select's options. 0149 libhttpd: %U, xferenc, 505.
- 0150 libip: addresses that are none. 0151 libjson. 0152 libString.
- 0153 libndb: ndbsubstitute. 0154 libplumb: plumbdelattr. 0155 libflate:
  inflatezlibblock. 0156 libdisk: opendisk with noctl. 0157 libgeometry:
  lineXsphere. 0158 libcontrol: ctlerror. 0159 libfis, sdodin: strings of drives.
- 0160 libstdio, ape: scanf's EOF. 0161 libbin: alignment on 32 bit.
- 0162 libmach: ELF64 of arm64 (9space has riscv64 besides).
- 0163 libsec: ripemd160 in pieces; asn1encodeRSApriv's order of p and q.

Each applies alone. Written on `upstream` (0132 to 0163: up to `c4a8cf3e0`); exported 2026-12-28.

## Not included

- The rest of the `main` branch's (then `ui`) HiDPI: libdraw's `display->dpi` and
  `scalesize`, and acme, samterm, the menus, page, vt, vnc and
  image/histogram sizing their fixed pixels by it.  Without a window
  system that serves a `dpi` file (rio serves none) it changes
  nothing; it belongs with a rio that draws at a scale.

- TCP half close (ctl `shutdown`, the gcc branch's `tcpshutdown`): a new
  interface added for the Rust port (`shutdown(Write)`), not a fix.
- Everything about gcc (types, `#pragma pack`, `volatile` for device
  registers and loops, GAS ports, member paths, the build tool). The
  `volatile` locals around `waserror()` are no gcc matter (C11 7.13.2.1):
  0066, 0069, 0070, 0072 to 0074.

### 0068 devvmx: eventparse frees the copy it made, not where q moved to

`eventparse` (vmx's `event` and `exc` control messages) duplicates the
string into `q`, moves `q` past a leading `#` and over the vector number
(`strtoul(q, &q, 10)`), and then frees `q`, in its error handler and at
its end: a pointer into the middle of the allocation, for every message
with a number in it. The copy now has a variable of its own, which is
freed. Found by reading (a scan for locals changed after `waserror()`,
2026-11-27); compiled with gcc, not run (no test drives vmx(3) yet).


### 0069 namec: c, e and m are volatile (changed after waserror, used by its handler)

After `error()`'s jump back to `waserror()` a local that changed in
between is indeterminate unless it is volatile (C11 7.13.2.1, as for
setjmp; 0066 has the other places). In `namec`, `walk` and `domount`
replace `c` and the handler closes it; `parsename` and `walk` fill `e`,
whose allocations the handler frees; `findmount` and `domount` set `m`,
which the failed create puts. A compiler that keeps `c` in a register
(passing `&c` does not stop that once it sees `walk` and `domount` keep
no copy of the address) hands the handler `c` as it was at `waserror`:
`up->dot` or `up->slash`, closed again and freed while in use. Found with
9space's clang (riscv64 kernel: `walk` with `c->path` nil under memory
pressure, the guest's reservetest); narrowed down by mixing gcc's and
clang's kernel objects and per-function `optnone`. `walk`, `domount`
and `findmount` take pointers to volatile (`domount`'s `Path` too, since
`namec`'s `path` was volatile already), `growparse` and `parsename` an
`Elemlist volatile*`. kencc keeps these locals in memory, so 9front
does not show it. Reviewed by a second agent (every local changed after
the `waserror` and read in the handler, the callers in every kernel,
the qualifier conversions); compiled with gcc and clang with
`-Werror=discarded-qualifiers` and `-Wcast-qual`. On `gcc`, `c` volatile
runs in the clang-built riscv64 kernel (boot 12/12, guest tests 326/326,
reservetest no longer panics); `e` and `m` are compiled there, not yet
run.

### 0070 devfs: mconfig's cb and mp are volatile (set after waserror, used by its handler)

The same class in fs(3)'s `mconfig`: `parseconfig` sets `cb` and then
raises its usage errors, which reach a handler that frees `cb`; and
`devalloc` sets `mp` after the write lock's `waserror`, whose `Fail`
path deletes it. Without volatile the handler saw nil: the `Cmdbuf`
leaked, a half-made device stayed in its tree. Found by reading
(`cb`) and when writing the patch (`mp`); reviewed by a second agent;
compiled, not run.

### 0071 namec: the error handler frees e.off before nexterror too

`namec`'s handler freed `e.off` only on the way that builds the error
message: with `e.nerror` 0 it called `nexterror()` first and `e.off`
leaked, for every error with `e.nerror` 0 (a create of `/`, an open of
`/`, `.` or a bare `#x` the device refuses, a walk whose start is not a
directory). Found reviewing 0069; reviewed itself (nothing reads or
frees `e.off` after the `nexterror`); compiled, not run.

### 0072 mountfix: buf and nbuf are volatile (allocated after waserror, freed after its handler)

`mountfix` allocates `buf` after its `waserror()` and may free and
allocate it again; an error there goes to `Norewrite`, the loop goes on
and frees `buf` at the end. A stale `buf` is the freed one (used by the
next entry's stat, then freed again) or nil (a leak). Found by the
second review of 0069 to 0071; the `gcc` branch has had this since its
port; reviewed, compiled with gcc and clang, not run.

### 0073 syspipe: c is volatile (cclone, walk and open change it after waserror, its handler closes it)

`syspipe` clones, walks and opens `c[0]` and `c[1]` after its
`waserror()`, and its handler closes them: a stale `c[1]` of nil leaks
the clone, a stale `c[0]` is a chan the walk already closed. Lower risk
(the array's address goes to `walk` and `newfd2`), the same rule.
`newfd2` takes a `Chan *volatile c[2]`. Found by the first review of
0069; reviewed, compiled with gcc and clang, not run.

### 0074 kernel: more locals changed after waserror and read after the jump back are volatile

The rule of 0066 in four more places: `sdmmc`'s `retryproc` (a stale
try count retries `cardinit` for ever while it fails), `dosyscall`'s
`startns` (syscall tracing's time after an error) and `rproc` of
ether82598 and etherx550 (`rdh`; only `sleep` can raise there, on a note,
which these kprocs do not get today: a safeguard). kencc keeps such
locals in memory, 9front is not affected. The same lines have been on
`gcc` since 2026-11-15 and run in its kernels (gcc and clang). Reviewed
twice; compiled with gcc and clang (sdmmc, the drivers).

### 0075 mkrunetype: shift code points as uint; findlongchain follows an exception to its first code point

`mydecomp` holds a code point << 16, an int overflow from 0x8000 on and
for every exception (`DSTART+k`); `findlongchain` then indexed
`mydecomp` below its start. With gcc zeros lie there, with clang
`mytotitle`'s -1, a fixed point: `mkrunetype` never ended (9space's
self-build with clang hung in libc's `ucd` step). The shifts are `uint`;
that made `findlongchain`'s step for an exception run for the first
time, which went on at `mydecomp[k]` instead of the exception's first
code point (`mydespecial[k*3+1]`, as `runenorm.c` walks it): fixed too.
Maxdecomp stays 6, the four tables are byte for byte the same (built for
Linux with plan9port by gcc and clang; UBSan finds nothing). Found by the
self-build and its review; reviewed twice.

### 0076 tr2post: print pointers with %#p, not %x

Five debug prints (`findtfn`, `conv`, the font lookups in `utils.c`) gave
a `char *` or a `Biobufhdr *` to `0x%x`, which takes an int: on amd64 and
arm64 the pointer printed was cut to its low 32 bits. `%#p` takes a
pointer and keeps the `0x`. Found by clang's `-Wplan9-format` (kencc's
format check in clang, toolchain/clang NOTES.md part 9); the postscript
mkfiles build without `-F`, so kencc never checked these files. Compiled
with gcc and clang, not run.

### 0077 text2post: print the magnification with %g, not %s

With `-m` text2post wrote `/magnification %s def` with the double
`magnification`: print took it for a `char *` (a crash, or garbage in the
PostScript). `%g` writes the number PostScript wants. Found by clang's
`-Wplan9-format` (built without `-F`). Compiled with gcc and clang, not run.

### 0078 p9bitpost: c85 is a uchar array, cast it for %s

`cmap2ascii85`'s buffer `c85` is `uchar[6]`, and `%s` takes a `char *`.
The lines beside them cast it already (`strlen`, `strcmp`, `strcpy`), and
the two `Bprint`s do now too. What is printed does not change. Found by
clang's `-Wplan9-format` (built without `-F`).

### 0079 cpiofs: rdmagic's buf is uchar, cast it for %s

The `sysfatal` for an unknown header prints `buf`, a `uchar[8]`, with
`%s`. kencc warns about it too (`format mismatch s IND UCHAR`). What is
printed does not change. Found again by clang's `-Wplan9-format`.

### 0080 ethervgbe: print the descriptor's PCI address with %#08p

The `DumpTx` debug print gave `PCIWADDR(block->rp)` to `%#08ulx`. On pc
that is a ulong, but on pc64 it is a `uintptr` (uvlong), and `%ulx` takes
it as a ulong: the address printed was cut to its low 32 bits. `%#08p`
takes a `uintptr` on both. pc64's kernel does not configure ethervgbe, so
kencc never checked it there. Found by clang's `-Wplan9-format`; compiled
with gcc and clang for pc and pc64, not run. The file's BSD-4-Clause
notice is untouched.

### 0081 to 0084: memset with sizeof a pointer

Four `memset`s took `sizeof` of a pointer (a parameter declared as an
array, or a pointer to a struct) for the size of what it points to, found
by clang's `-Wsizeof-pointer-memaccess` and `-Wsizeof-array-argument`.
A second agent reviewed each one: what the code reads afterwards, the
callers, and that nothing else in the function has the same mistake.
They were compiled with gcc and clang on `gcc` (ether8003 for pc) and
not run.

- 0081, ether8003 (**withdrawn**, reverted on `upstream` and `gcc`): the
  second review found that clearing all 8 bytes zeroes `ic[Laar]`, which the
  8013EBT's 16-bit path then ors into the shared memory base: a new wrong
  address. The 4-byte clear is what has always run, and nothing here can
  test which value the card wants. Before the withdrawal the entry read:
  on 386, the only kernel with the driver, `ic[Laar]`
  kept the value read from the port. For an 8013EBT in a 16-bit slot that
  value then went into the shared memory base and the Laar write.
- 0082, cec: every field is set right after, so this changes nothing at
  run time. It is listed as a cleanup.
- 0083, spf: `q` is `main`'s automatic variable, so `cidrtail` and
  `ptrmatch` started as stack contents and were read by the first
  ip4/ip6/a/mx mechanism. The result could be garbage appended to an
  address, a wrong verdict or a fault.
- 0084, venti/fixarenas: for an arena past the partition's end the tail
  of the buffer was not set to 0xFB, so the hash over it was not
  deterministic. `pagein`'s lines of the same form stay unchanged: there
  `buf` is the global 4 MB array.

### 0085 usbuhci: drop the port guess that never ran; two root ports, as the BSDs

`init` counted ports 2 to 5 when `(sts & PSreserved1) == 1`.
`PSreserved1` is 0x0080, so the test was never true and every controller
kept its two ports. Fixing the test to `!= 0` (as Linux counts ports)
would probe and zero registers beyond the two that UHCI defines, and
could add phantom ports. The BSDs use two ports, and the loop is removed
here too. Behaviour is unchanged, apart from one read of a reserved
register that no longer happens. Found by gcc's
`-Wtautological-compare`, reviewed by a second agent, compiled with gcc
and clang for pc and pc64, not run.

### 0086 to 0114: found by gcc's and clang's warnings, second round

The amd64 sweep of 2026-11-28 ran each of the tree's compiles through gcc
(`-Wall -Wextra` and more) and clang. It found these: uninitialized
variables (0086 to 0090), comparisons that are always true or false
(`&&` for `||`, a function's address, a character against 9, a value
against itself), variables gcc's `-Wmaybe-uninitialized` found unset on one path (0112 to 0114), `sizeof` where `nelem` is meant on Rune and pointer
arrays, a stray semicolon after a `for`, a nil block used in a refill,
register offsets used as array indices, and a local array that a pointer
outlives. Each one comes from 9front's code. The kencc build has them too,
or they are undefined behaviour for any compiler. 9space-3e reviewed each
one, and each was compiled with gcc and clang (the kernel drivers for pc
and pc64). None was run. The commit messages give the effect.

### 0115 arm64/pciqemu: pcimaxdno is 31, the last device number

`pciscan` loops `dno <= pcimaxdno` and `MKBUS` keeps 5 bits of the device
number. With `pcimaxdno = 32`, device 32 became device 0, so every bus's
device 0 was scanned twice and got two Pcidevs: on QEMU virt the host
bridge, and behind a bridge its secondary bus as well. 31 is the last
device number, as in pcipc.c. 9space-83 found it on the VisionFive 2's
PCIe, in riscv64's pcivirt.c, which had taken the code from arm64.
Compiled with gcc for arm64, not run.

### 0116 usbxhci: power a port again after an over-current has passed

An over-current clears the port's power (PP) and sets OCC, and nothing
gave the power back. usbd powers each port once, devusb's root hub has no
clear-feature for the change bits, and portpower leaves OCC set. On the
VisionFive 2's VL805, two SuperSpeed ports latched one at usbd's power-on
and stayed off: there, switching VBUS on trips the VL805's over-current
input. When OCC is set, PP clear and OCA gone, `portstatus` now
acknowledges OCC and sets PP. It does that at most three times per port,
because a real short trips again, and prints a line each time. It does
nothing where no over-current latches. The fuller fix would be for
devusb's root hub to answer usbd's clear-feature and for usbd to power
the port again. The driver-local form is the smaller change. 9space-83
found it and tested it on the board; 9space-3e reviewed it. Compiled with
gcc and clang for pc64.

### 0117 ape: access(R_OK|X_OK) opens OEXEC, not ORDWR

APE's `access` maps the mode through a table of open modes, and it had 2
(ORDWR) for `R_OK|X_OK` where libc's `access` has OEXEC. Asking whether a
file can be read and executed therefore opened it for writing, which
failed on a read-only file system and for any user who may not write the
file. LLVM tests its tools with `access(path, R_OK|X_OK)`: clang on an
install CD found no `ld.lld` and linked nothing. The check -iso of the
X1's CD found it, and apetest now tests it.

### 0118 gefs: ctl's admin messages sent after the mutlk, not while holding it

A write to gefs's ctl file (`sync`, `halt`, `delsnap`, `retain`, `snap`,
`fork`) runs in the mutator with `fs->mutlk` held, and `writectl` sent its
admin message on `fs->admchan` right there. The admin proc takes the mutlk
while it syncs, and `runtasks` queues an `AOsync` every 5 seconds. On a
disk where one sync takes longer than that, admchan's 32 entries fill, and
the next ctl write blocks in `chsend` while holding the mutlk, for good.
9space-83 saw it three times on a VisionFive 2 (riscv64, an SD card at about
2 MB/s, copying 1.9 GB with `echo sync > ctl` each minute), read from the
board's ps, `/proc/N/regs` and stack words resolved with an unstripped gefs:
mutate in `Semacquire` under `chsend(admchan)`, holding the mutlk; adm in
`qlock(&fs->mutlk)` in its sync; tasks in `chsend(admchan)`; syncio idle in
`rsleep`. Nothing in it is riscv-specific. `writectl` now hands the message
back, and `runmutate` sends it after `qunlock`, as it already does for
wstat, remove and open ("can't block on a channel while holding the
mutlk"). 9space-83 found it; 9space-3e and the gcc/clang check session
reviewed it. Compiled with gcc and clang for amd64 and riscv64.

### 0119 usbxhci: a bulk or interrupt transfer's TRB does not cross 64 KB

xHCI 6.4.1: a Normal TRB's data buffer may not cross a 64 KB boundary, and
its length holds at most 64 KB. `epread` and `epwrite` queue a bulk or
interrupt transfer as one TRB; a transfer above 64 KB now goes in 64 KB
pieces (a multiple of every bulk packet size, so a write sends no short
packet before its end; a short read ends the transfer), and a buffer that
crosses a boundary goes through a bounce buffer that does not
(`mallocalign` with a 64 KB span). OpenBSD's xhci.c chains TRBs instead.
Conformance, not a seen failure: a VisionFive 2's VL805 moved 1 MB
transfers correctly without it too. Tried in QEMU (qemu-xhci, usb-storage
at SuperSpeed: reads of 4 KB to 1 MB and at an odd sector offset, writes of
64 KB to 1 MB, compared with cmp) and on the VL805 (9space-83: 4096 to
1048576 bytes at offsets of 3 blocks, 201 sectors at sector 2051, equal;
dd speed as before). 9space-3e wrote the draft; with 0120 it was measured
as one (sha256 8c74a3b0...).

### 0120 usb: SuperSpeed bulk endpoints get their companion's bMaxBurst

The endpoint context's Max Burst Size was ntds-1, 0 for bulk: a SuperSpeed
device then sends one packet per burst. As FreeBSD (usb_transfer.c's
max_packet_count, xhci.c's XHCI_EPCTX_1_MAXB_SET), nusb/lib takes the
SuperSpeed endpoint companion's bMaxBurst (descriptor 0x30, still kept with
the device-specific ones; of a merged in/out endpoint the smaller), openep
writes `maxburst n` to the endpoint's ctl, devusb takes it (0 to 15, not
while in use; usb(3)) and shows it in the status, and usbxhci puts it into
the context of SuperSpeed bulk endpoints. On the VL805 both bulk endpoints
showed maxburst 3 and dd ran as before (MiB/s before -> after, bs 32k:
write 13.1 -> 14.4, read 38.6 -> 38.6; bs 64k: write 18.9 -> 18.6, read
39.0 -> 37.6); QEMU: maxburst 15. Conformance, not a measured gain. The
board measured the draft; the descriptor kept in the list and the masked
comparison came after, not measured there.

### 0121 dossrv: a track's I/O stops at the volume's end

dossrv reads and writes whole tracks of the BPB's sectors per track
(iotrack.c's tread, twrite). A volume whose size is not a multiple of that
ends inside its last track, and the track's I/O ran past the volume's end:
once the free cluster pointer reached that track, the read failed ("dev 3
sector 20000, read: 0") and the write with it, and the file stayed short.
trksects clamps both the whole-track and the per-sector path at volsize.
Seen on the VisionFive 2's SD card (a FAT of 253952 sectors, 63 per track:
a kernel copy truncated at 2.6 MB). Test: a FAT16 image of 20000 sectors
(mkfs.fat -a -g 255/63; 20000 mod 63 = 29) filled with one file the size of
its free space: without the fix "error on fill.bin after 10092544 bytes";
with it cmp equal, also after a remount, the image stays 10240000 bytes,
fsck.fat clean (19811/19811 clusters), mcopy gives the same md5. Written by
the riscv session on `upstream` (772b55991).

### 0122 console: the window's kbmap is the system kbdfs's

In rio, console(1)'s window runs a kbdfs of its own, which only edits the
lines of runes rio sends; the system kbdfs (bootrc's /srv/cons) has
already mapped them, so a kbmap written in that window went to the
private kbdfs and changed nothing. console binds the system kbdfs's kbmap
over the window's /dev/kbmap; when that fails (no /srv/cons, the mount or
the bind refused) the window says "console: no system kbmap: <error>" and
goes on as before. Tested on the VisionFive 2 (console=0, rio): de and us
written in the window show in /srv/cons's kbmap; the bind in seven boots
of eight (the one miss most likely still ran the old file, replaced just
before the reboot; not seen again in six warm boots with a log: bootrc
posts /srv/cons long before riostart's window); each failure tried by
hand in a copy. Written by the riscv session on `upstream` (83c251bda).

### 0123 gefs: a tail superblock that is not a block does not stop the load

loadfs read the tail superblock with getblk(GBnochk), which still checks
the block type, so a block that is no gefs block at all ended the load in
sysfatal, though the tail superblock is only the fallback for the head one.
gefs -g meets exactly that: on a partition grown over old data its last
block is whatever was there ("load fs: invalid block type 134" on a
VisionFive 2's card grown from a 3.7 GB image to 238 GB). Now an
unreadable tail superblock is said ("unable to load tail superblock: ...")
and read raw; growfs or the next sync writes it anew. Test (riscv64 virt):
a 300 MB gefs with a file, grown to 600 MB with zeros and a random last MB;
before, gefs -g failed; with the fix it warns, adds four arenas, the grown
fs mounts without the warning, the file's md5 is equal, gefs check ok; an
unchanged gefs loads without the warning. Written by the riscv session on
`upstream` (8c30e71cc).

### 0124 sdmmc: sdswitchfunc reads the switch status before changing the clock

sdswitchfunc sent CMD6 and, for a set function, changed the bus clock
(with 10 ms waits around it) before it read the 64-byte switch status.
The switch takes effect after that status block (the SD spec's CMD6),
and Linux reads it completely before it sets the new timing and clock;
now the status is read first, at the old clock, then the clock changes.
Tested on the VisionFive 2 (riscv64, dw_mmc, an SD card switched to
50 MHz high speed): the status reads correctly (function group 1 in high
speed) in every boot and the card works at 50 MHz. Compiled for pc and
pc64. Not compiled or tested here: the other hosts that use sdmmc (bcm,
bcm64, imx8, zynq), nor with 9front's own compilers. Written by the riscv session on `upstream` (62dc72469).

### 0125 kernel: the mount cache is coherent within the machine

With `mount -C` (lib/namespace mounts the root so) the cache keeps an
entry per qid with its version, and cwrite and ctrunc changed only the
writing chan's entry. A process that had opened the file at another
version kept reading its own entry, without asking the server, while
another process wrote the file. Found with SQLite (a reader beside the
writers saw a state long gone); a C test (one writer pwrites a counter,
then publishes it in shared memory; two readers pread) had a reader stuck
on one value in 6 runs of 10, at millions of reads a second. cinvalidate,
after each Twrite (mntrdwr, mntbwrite) and in ctrunc, drops the data and
read ahead of the file's other entries; Mntcache.gen, raised by cwrite
and cinvalidate, keeps the reply of a Tread that was under way during a
write out of the cache (without it about one read in ten stayed stale).
bind(1) and bind(2) say it. Tested on 9space's main (the same code with
its markers, eaa417589): the C test 10 of 10 without a stale read,
SQLite's WAL and journal modes with writer processes and threads and a
crashed writer, the boot and guest tests. Compiled with 9front's own
compilers: the pc64 kernel and its libraries from `upstream`'s sources with
6c in the guest (`build-kencc.sh kernel` with `KENCC_SRC=../tree-upstream`,
no warning). Not run as a kencc kernel. Written on `upstream` (dd79e64d7).

### 0126 sdmmc: one block by the single-block commands, with the same retries

mmcbio read and wrote a single block with the multi-block commands
(CMD18/CMD25) and a stop (CMD12). Without a block count a multi-block
read goes on sending the next block until the stop comes (the SD spec's
CMD18); the single-block commands (CMD17/CMD24) need no stop, and
OpenBSD's dwmmc.c, like the other reference drivers, uses them for one
block. Now one block goes by CMD17/CMD24, several by CMD18/CMD25 and
the stop as before (mmcxfer). The three tries, which only the
multi-block path had, now cover both paths: a host without multi-block
writes (nomultiwrite) gets them too. tries is volatile: it changes after
waserror. Tested on the VisionFive 2 (riscv64, dw_mmc): 20 boots and the
card's reads and writes with it. It is not the cause of the dma read
errors seen there (a fix in that host's driver ends them without this
change). Compiled with 6c (pc64) and 8c (pc), and with gcc. Not compiled
or tested here: the other hosts that use sdmmc (bcm, bcm64, imx8, zynq).
Written on `upstream` (`15caf999e` before the rebase of 2026-12-17);
exported 2026-12-17.

### 0127 kernel: a new clock frequency counts from now, not from the last fixed point

todsetfreq replaced the multiplier that converts the fast ticks since
tod.last without fixing the ticks so far first, as todfix does: the time
since tod.last (up to two seconds) was converted anew, and nsec and the
time since boot jumped forward by the change's share of it, or stood
still as long (they never go back). timesync writes the frequency after
each sample; on a QEMU guest its first correction was +0.1% a minute
after boot, so the clocks stood still for up to 2 ms. Found by Mesa's
venus driver on 9space, which stamps its ring notifies with the time
since boot (APE's CLOCK_MONOTONIC) and left a ring idle with commands in
it. Shown by 9space's tests/guest todtest (the frequency set 1% up and
down six times, the clocks against the ticks of a millisecond after it):
before, the clocks stood still for the whole millisecond or jumped by up
to 38 ms; after, at most 10 µs off (1% of that millisecond). Compiled with
gcc (pc64) and run there (tests/guest, boot, gpu 211/211); compiled with 6c
in 9space's kencc build of the whole tree (pc64, the same code with the
port's `tod.Lock`); not with 8c. Written on `upstream` (`5d5065740`);
exported 2026-12-19.

### 0128 arm64: spllo returns the old level

spllo left R0 as it was. dosyscall does `s = spllo()` and `splx(s)` at
its end: the interrupt level after a system call came from what R0
happened to hold, and system calls could end with interrupts on. An
interrupt in fpukexit, between its look at up->fpstate and fpon, then
left the process running with another process's floating point
registers. The same in bcm64, imx8 and lx2k. Found on 9space's gcc-built
arm64 kernel (qemu, 6 processors): dune's bootstrap, a long parallel
build, failed every time, gcc, ocamlopt and gas with wrong values (gcc
copies a `va_list` through the vector registers). A check at each return
to user mode found 29 mismatches of the state and the registers in 50
minutes before, none after; the build is through, 9space's guest tests
565/565. That kernel has the same instruction in its GAS form (l.S);
this patch's four l.s are only assembled (7a, `main`'s files with the
same change), no kencc kernel built or run. Written on `upstream`
(`148bd8e31`, `bf6add080` after the rebase of 2026-12-24); exported 2026-12-24.

### 0129 etherigbe: the transmitter set up before lproc starts

igbeattach started lproc and then called igbetxinit; both read, change and
write Tctl (lproc the collision distance, igbetxinit Ten). lproc's old value
written last left Ten off, for good: the interface received and never sent.
Seen once on 9space, a guest with two e1000 of QEMU and 4 processors: Tctl
400f8 on the dead one, 400fa on the other, Tdh 0, Tdt 3d. The order only is
changed; 9space's gpu tests (some 30 boots with two such cards) pass with it.
Not built with 9front's compilers, not tried on hardware. Written on
`upstream` (`5d16a8e1f`); exported 2026-12-25.

### 0130 gefs: the name of a file renamed while it is open

fswstat left the Dent's name pointing into its own stack; a Tstat of the file
by another fid, or by a walk that found the same Dent, answered with what the
stack held next. The kernel hides it (stat(2) and fstat(2) return the path's
last element) unless the garbage is no valid name. 9space's test asks over 9P
itself (`tests/guest/renametest.c`, run by `tests/replica`): it failed before,
passes now. Not built with 9front's compilers on `front`. Written on
`upstream` (`8aefd5b41`); exported 2026-12-26.

### 0131 kernel: an exclusive-use file and the machine's own closes

cclose hands the close of a cached mount's chan to closeproc; a file made
DMEXCL after its open and opened again was still open for its server (some 280
of 300 tries, none on a mount without the cache). mntopencreate does the closes
of that file still queued first and waits for one under way. 9space's libctest
has the case. Not built with 9front's compilers on `front` (9space's kernel,
with the same change, is). Written on `upstream` (`47aeb2469`); exported 2026-12-26.

### 0164 to 0167: git, found with Nim's nimble (2026-12-30)

- 0164 git/pull: the first pull after git/init ran git/query without an argument.
- 0165 git/serve: no tags were advertised; a detached HEAD was a hash of zeros with an
  empty symref.
- 0166 packs: a ref to an annotated tag was left out with a warning, so git/repack lost
  the tag's object and git/serve did not send it.
- 0167 git/compat: checkout used a variable nobody sets, clone -b failed.

9space's `git/compat` has much more (its test: `cmd/git/test/compat.rc`); that is not in
these patches. Each applies alone. Written on `upstream` (up to `ce3f257d7`, before
the rebase onto `de0f71ba8`); exported 2026-12-30.
