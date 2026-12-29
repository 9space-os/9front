// SPDX-License-Identifier: MIT
//
// ufs: the 9P file server the PXE laptops and the QEMU guests take their
// root from (sys/src/build/host/hw/pxe.sh, sys/src/build/host/guest/boot-cli.sh). Harvey's
// cmd/ufs (github.com/Harvey-OS/ninep, BSD-3-Clause: its LICENSE in vendor/),
// written anew around its filesystem package, with one difference: no TCP
// keepalive. net.Listen turns it on (Go: 15 s idle, then 9 probes 15 s
// apart), so the host dropped the connection of a laptop asleep for more
// than ~150 s, and its root with it (suspend to RAM). A client
// that is gone for good is noticed at its next request instead.
// And what arrives is acknowledged at once (quickack below).
// And fixes in the vendored package: protocol/server.go reads a message's
// header whole (io.ReadFull), not by one Read that TCP may cut short;
// filesystem/filesystem.go removes a file opened or created with ORCLOSE
// at its clunk (Harvey's ignored the bit: APE's unlink of an open file,
// which renames it and reopens it ORCLOSE, left an empty file behind).
//
// Flags as Harvey's: -addr, -ntype, and the filesystem package's -root,
// -user, -debug. The module is vendored (go build -mod=vendor): no network
// at build time.
package main

import (
	"context"
	"flag"
	"log"
	"net"
	"syscall"

	ufs "github.com/Harvey-OS/ninep/filesystem"
	"github.com/Harvey-OS/ninep/protocol"
)

var (
	ntype = flag.String("ntype", "tcp4", "network type")
	naddr = flag.String("addr", ":5640", "network address")
)

// quickack acknowledges what it read at once. A guest's 8 KB write comes through
// QEMU's user network as two pieces: the first, and the rest once the first is
// acknowledged (Nagle). Linux delays that by 40 ms, so every write took 40 ms:
// 200 KB/s. The option does not last: set after each read.
type quickack struct {
	net.Conn
	raw syscall.RawConn
}

func (c quickack) Read(b []byte) (int, error) {
	n, err := c.Conn.Read(b)
	c.raw.Control(func(fd uintptr) {
		syscall.SetsockoptInt(int(fd), syscall.IPPROTO_TCP, syscall.TCP_QUICKACK, 1)
	})
	return n, err
}

type listener struct{ net.Listener }

func (l listener) Accept() (net.Conn, error) {
	c, err := l.Listener.Accept()
	if err != nil {
		return nil, err
	}
	if t, ok := c.(*net.TCPConn); ok {
		if raw, err := t.SyscallConn(); err == nil {
			return quickack{c, raw}, nil
		}
	}
	return c, nil
}

func main() {
	flag.Parse()

	lc := net.ListenConfig{KeepAlive: -1}	// no keepalive on the accepted connections
	ln, err := lc.Listen(context.Background(), *ntype, *naddr)
	if err != nil {
		log.Fatalf("listen: %v", err)
	}
	srv, err := ufs.NewUFS(func(l *protocol.Listener) error {
		l.Trace = nil
		return nil
	})
	if err != nil {
		log.Fatal(err)
	}
	if err := srv.Serve(listener{ln}); err != nil {
		log.Fatal(err)
	}
}
