#include <sys/types.h>
#include <sys/limits.h>
#include <fcntl.h>
#include <ureg.h>

typedef struct Ureg Ureg;

/* mux buf for selecting (see _buf.c) */
enum {
	READMAX = 8192,			/* read at most this much with _READ */
	PERFDMAX = 2*READMAX,		/* stop _READing an fd when it has this much */
	INITBUFS = 4,			/* allow enough room for this many PERFDMAX */
};

typedef struct Muxbuf {
	int n;				/* # unprocessed chars in buf */
	unsigned char*	putnext;	/* place for copy process to put next data */
	unsigned char*	getnext;	/* place for parent process to get next data */
	char		fd;		/* fd for which this is a buffer */
	unsigned char	eof;		/* true if eof after current data exhausted */
	unsigned char	roomwait;	/* true if copy process is waiting for room */
	unsigned char	datawait;	/* true if parent process is waiting for data */
	int		copypid;	/* pid of copyproc */
	unsigned char	data[PERFDMAX];
} Muxbuf;

/* be sure to change _fdinfo[] init in _fdinfo if you change this */
typedef struct Fdinfo{
	unsigned long	flags;
	unsigned long	oflags;
	uid_t	uid;
	gid_t	gid;	
	char		*name;
	/*
	 * the following is used if flags&FD_BUFFERED
	 */
	Muxbuf	*buf;	/* holds buffered data and state */
	unsigned long	gen;	/* 9space: one more at each close: the number held by another file after it */
} Fdinfo;

/* #define FD_CLOEXEC 1 is in fcntl.h */

#define FD_ISOPEN	0x2
#define FD_BUFFERED	0x4
#define FD_BUFFEREDX	0x8
#define FD_ISTTY	0x20
#define FD_EVENTFD	0x40	/* GCC port: an eventfd (gnu/epoll.c): write goes to its pipe's other end */
#define FD_TIMERFD	0x80	/* GCC port: a timerfd (gnu/epoll.c): read gives the count of expirations */
#define MAXIO	0x40000000	/* 9space: bytes of one read or write */
#define FD_DGRAM	0x800	/* 9space: a UDP socket: read and write by libbsd's dgram.c, its poll buffer keeps the datagrams apart */
#define RAWPEEK	1	/* _rawread's flags */
#define RAWNOWAIT	2
#define FD_NOROOM	0x200	/* 9space: a write would wait now (_fdroom) */
#define FD_ALLROOM	0x400	/* 9space: the kernel can't say: neither pipe nor connection */
#define FD_DIRECT	0x1000	/* 9space: a pipe whose data the kernel tells of (dup(3)'s data): no copy proc reads it */
#define FD_COPIED	0x2000	/* 9space: asked: not one */
#define FD_ISSOCK	0x100	/* 9space: a socket of libbsd's (__fdsocket): fstat says S_IFSOCK */

#define MAXSIG SIGWINCH

extern	int	_procpid(void);	/* 9space: getpid.c: the calling thread's proc */
extern	int	_leaderpid;
extern	void	_dotfix(void);	/* 9space: chdir.c: before a system call with a file name */
extern Fdinfo	_fdinfo[];

extern int	_finishing;
extern int	_sessleader;
extern void	(*_sighdlr[])(int, char*, Ureg*);
extern char	*_sigstring(int);
extern int	_stringsig(char *);
extern long	_psigblocked;
extern int	_isdirect(int);	/* gnu/buf.c, as _directread */
extern int	_directread(int, void*, int, int, int);
extern int	_startbuf(int);
extern int	_selbuf(int);
extern void	_closebuf(int);
extern void	_dupclose(int);
extern int _readbuf(int, void*, int, int);
extern void	_detachbuf(void);
extern void	_finish(int, char *);
extern char	*_ultoa(char *, unsigned long);
extern int	_notehandler(void *, char *);
extern void	_notetramp(int, void (*)(int, char*, Ureg*), Ureg*);
extern void	_syserrno(void);
extern int	_getpw(int *, char **, char **);
extern int _isatty(int);
extern int _filelock(int, char *, char *, int);	/* 9space: filelock.c */
extern int _fcntllock(int, int, struct flock *);
extern void _fdinit(char*, char*);


void checkbug(char *, int);
