#include <u.h>
#include <libc.h>
#include <thread.h>
#include <sunrpc.h>

typedef struct SunMsgFd SunMsgFd;
struct SunMsgFd
{
	SunMsg msg;
	int fd;
};

typedef struct Arg Arg;
struct Arg
{
	SunSrv *srv;
	SunConn *conn;
	Channel *csync;
	int fd;
};

static void
sunFdRead(void *v)
{
	uint n, tot;
	int done;
	uchar buf[4], *p;
	Arg arg = *(Arg*)v;
	SunMsgFd *msg;

	sendp(arg.csync, 0);

	p = nil;
	tot = 0;
	for(;;){
		n = readn(arg.fd, buf, 4);
		if(n != 4)
			break;
		n = (buf[0]<<24)|(buf[1]<<16)|(buf[2]<<8)|buf[3];
if(arg.srv->chatty) fprint(2, "%.8ux...", n);
		done = n&0x80000000;
		n &= ~0x80000000;
		if(n > SunMaxRecord-tot)
			break;
		p = erealloc(p, tot+n+1);	/* not 0: an empty record */
		if(readn(arg.fd, p+tot, n) != n)
			break;
		tot += n;
		if(done){
			msg = emalloc(sizeof(SunMsgFd));
			msg->msg.data = p;
			msg->msg.count = tot;
			msg->msg.creply = arg.conn->creply;
			msg->msg.conn = arg.conn;
			incref(&arg.conn->ref);
			sendp(arg.srv->crequest, msg);
			p = nil;
			tot = 0;
		}
	}
	free(p);
	/* the connection is over: sunFdWrite writes what is left and closes it */
	chanclose(arg.conn->creply);
	sunConnDrop(arg.conn);
}

static void
sunFdWrite(void *v)
{
	uchar buf[4];
	u32int n;
	Arg arg = *(Arg*)v;
	SunMsgFd *msg;

	sendp(arg.csync, 0);

	while((msg = recvp(arg.conn->creply)) != nil){
		n = msg->msg.count;
		buf[0] = (n>>24)|0x80;
		buf[1] = n>>16;
		buf[2] = n>>8;
		buf[3] = n;
		if(write(arg.fd, buf, 4) != 4
		|| write(arg.fd, msg->msg.data, msg->msg.count) != msg->msg.count)
			fprint(2, "sunFdWrite: %r\n");
		sunMsgDrop(&msg->msg);
	}
	close(arg.fd);
	sunConnDrop(arg.conn);
}

void
sunConnDrop(SunConn *c)
{
	if(decref(&c->ref) == 0){
		chanfree(c->creply);
		free(c);
	}
}

int
sunSrvFd(SunSrv *srv, int fd)
{
	Arg *arg;

	arg = emalloc(sizeof(Arg));
	arg->fd = fd;
	arg->srv = srv;
	arg->csync = chancreate(sizeof(void*), 0);
	arg->conn = emalloc(sizeof(SunConn));
	arg->conn->creply = chancreate(sizeof(SunMsg*), 10);
	arg->conn->ref.ref = 2;	/* sunFdRead, sunFdWrite */

	proccreate(sunFdRead, arg, SunStackSize);
	proccreate(sunFdWrite, arg, SunStackSize);
	recvp(arg->csync);
	recvp(arg->csync);

	chanfree(arg->csync);
	free(arg);
	return 0;
}
