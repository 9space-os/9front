typedef struct Rock Rock;

enum
{
	Ctlsize=	128,
	Srvname=	128,		/* a socket's file in /srv */
	Connname=	32,		/* 9space: what connect writes to a Unix listener: a name of /srv, zeros after it */

	/* states */
	Sopen=	0,
	Sbound,
	Sconnected,

	/* types of name */
	Tsys=	0,
	Tip,
	Tdom,
};

/*
 *  since BSD programs expect to perform both control and data functions
 *  through a single fd, we need to hide enough info under a rock to
 *  be able to open the control file when we need it.
 */
#ifndef nelem
#define nelem(x)	(sizeof(x)/sizeof((x)[0]))
#endif

struct Rock
{
	Rock		*next;
	unsigned long	dev;		/* inode & dev of data file */
	unsigned long	inode;		/* ... */
	int		domain;		/* from socket call */
	int		stype;		/* ... */
	int		protocol;	/* ... */
	struct sockaddr	addr;		/* address from bind */
	int		reserved;	/* use a priveledged port # (< 1024) */
	struct sockaddr	raddr;		/* peer address */
	char		ctl[Ctlsize];	/* name of control file (if any) */
	char		srv[Srvname];	/* 9space: a Unix socket's file in /srv, from bind */
	int		other;		/* fd of the remote end for Unix domain */
	int		hdr;		/* 9space: UDP, announced with headers (dgram.c) */
	int		listening;	/* 9space: fd is listenproc's pipe */
	int		lpid, lowner;	/* 9space: listenproc, and the program that called listen */
	int		srvfd;		/* 9space: a Unix socket's entry in /srv, ORCLOSE: a listener's; no APE descriptor */
	char		conn[Connname];	/* 9space: a Unix client's entry in /srv, till accept removes it */
	struct {	/* 9space: sockopt.c */
		int	set, level, opt, len;
		long	val[2];
	} opts[12];
	int		rest;		/* 9front-ng: bytes of a sendmsg's message still in the pipe (sendmsg.c) */
};

/*
 * 9space: what goes with a socket's descriptor over SCM_RIGHTS (sendmsg.c):
 * the program that gets it knows the socket as one of its own
 */
typedef struct Rockmsg Rockmsg;
struct Rockmsg
{
	int		domain;
	int		stype;
	int		protocol;
	int		reserved;
	int		hdr;
	int		listening;
	int		rest;
	struct sockaddr	addr;
	struct sockaddr	raddr;
	char		ctl[Ctlsize];
	char		srv[Srvname];
};

/*
 * 9space: steps in the middle of a call (accept, sendmsg, recvmsg): a signal
 * must not end it there, when a part of it is done and could not be done again
 */
extern int	_sock_open(char*, int);
extern int	_sock_read(int, void*, int);	/* all n bytes, or what there is before the end */

extern int	_sock_export(int, Rockmsg*);
extern void	_sock_import(int, Rockmsg*);
extern Rock*	_sock_findrock(int, struct stat*);
extern Rock*	_sock_newrock(int);
extern void	__fdsocket(int);	/* 9space: libap's _fdinfo.c: fstat says S_IFSOCK */
extern void	_sock_not(int);	/* socket.c */
extern int	_sock_udpopen(Rock*);	/* 9space: dgram.c */
extern void	_sock_dgram(int);
extern void	_sock_unconn(char*);
extern void	_sock_srvdone(Rock*);	/* 9space: _sock_srv.c */
extern int	_sock_recv(int, void*, size_t, int, struct sockaddr*, int*);
extern int	_sock_send(int, const void*, size_t, int, struct sockaddr*);
extern void	_sock_addrout(struct sockaddr*, void*, int*);
extern void	_sock_srvname(char*, char*);
extern void	_sock_srvtmp(char*, char*);
extern int	_sock_srv(char*, int, int*);
extern int	_sock_data(int, char*, int, int, int, Rock**);
extern int	_sock_ipattr(char*);
extern void*	_sock_inip(const struct sockaddr*);
extern int	_sock_inport(const struct sockaddr*);
extern int	_sock_inisany(int af, void *addr);
extern int	_sock_inaddr(int, char*, char*, void*, int*);
extern int	_sock_inlocal(Rock*);
extern void	_sock_ingetaddr(Rock*, void*, int*, char*);
extern char*	_sock_inaddr2string(Rock *r, char *dest, int dlen);
