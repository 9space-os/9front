/* the tests of APE (atfrun(1)): a case, a named check, and the headers of all */
#ifndef _BSD_EXTENSION
#define _BSD_EXTENSION
#endif
#include <stdio.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdarg.h>
#include <inttypes.h>
#include <string.h>
#include <strings.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <pthread.h>
#include <semaphore.h>
#include <setjmp.h>
#include <poll.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <sys/file.h>
#include <sys/mman.h>
#include <sys/resource.h>
#include <wchar.h>
#include <math.h>
#include <float.h>
#include <complex.h>
#include <sys/wait.h>
#include <sys/socket.h>
#include <sys/un.h>
#include <netdb.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <arpa/inet.h>
#include <glob.h>
#include <spawn.h>
#include <fnmatch.h>
#include <langinfo.h>
#include <pwd.h>
#include <grp.h>
#include <dirent.h>
#include <sys/ioctl.h>
#include <sys/time.h>
#include <time.h>
#include <threads.h>
#include <getopt.h>
#include <uchar.h>
#include <locale.h>
#include <syslog.h>
#include <byteswap.h>
#include <regex.h>
#include <signal.h>
#include <sys/uio.h>
#include <sys/timerfd.h>
#include <sys/eventfd.h>
#include <pty.h>
#include <termios.h>
#include <sys/epoll.h>
#include <sys/signalfd.h>
#include <sys/un.h>
#include <sys/un.h>	/* 9space: twice, it had no guard */
#include <atf-c.h>

/* CASE(name, "what it is about"){ ... } */
#define	CASE(name, descr) \
	ATF_TC(name); \
	ATF_TC_HEAD(name, tc){ atf_tc_set_md_var(tc, "descr", "%s", descr); } \
	ATF_TC_BODY(name, tc)
/* one that opens a pty: APE starts ptyfs for it, a server for all who come after */
#define	PTYCASE(name, descr) \
	ATF_TC(name); \
	ATF_TC_HEAD(name, tc){ atf_tc_set_md_var(tc, "descr", "%s", descr); atf_tc_set_md_var(tc, "leaves", "ptyfs"); } \
	ATF_TC_BODY(name, tc)
/* the same over the loopback */
#define	NETCASE(name, descr) \
	ATF_TC(name); \
	ATF_TC_HEAD(name, tc){ atf_tc_set_md_var(tc, "descr", "%s", descr); atf_tc_set_md_var(tc, "require.net", "loopback"); } \
	ATF_TC_BODY(name, tc)

/*
 * The condition first, then the message's arguments: C leaves the order of
 * a call's arguments open, and gcc evaluated strerror(errno) before the
 * call that sets errno (a stale errno in the message)
 */
#define	check(name, cond, ...)	do { if(cond) atf_tc_holds(); else badcheck(name, __VA_ARGS__); } while(0)

static inline void
badcheck(const char *name, const char *fmt, ...)
{
	char buf[512];
	va_list arg;

	buf[0] = 0;
	if(fmt != NULL){
		va_start(arg, fmt);
		vsnprintf(buf, sizeof buf, fmt, arg);
		va_end(arg);
	}
	atf_tc_fail_nonfatal("%s: %s", name, buf);
}

/* the helper program h_ape beside the test */
static inline char*
helper(const atf_tc_t *tc)
{
	static char path[256];

	snprintf(path, sizeof path, "%s/h_ape", atf_tc_get_config_var(tc, "srcdir"));
	return path;
}

static inline struct sockaddr_in
loop(int port)
{
	struct sockaddr_in a;

	memset(&a, 0, sizeof a);
	a.sin_family = AF_INET;
	a.sin_port = htons(port);
	a.sin_addr.s_addr = htonl(0x7f000001);
	return a;
}

/* a signal's handler that only interrupts */
static inline void
noexit1(int s)
{
	(void)s;
}
