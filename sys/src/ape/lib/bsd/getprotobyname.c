/* posix */
#include <sys/types.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <fcntl.h>
#include <string.h>
#include <errno.h>

/* bsd extensions */
#include <sys/uio.h>
#include <sys/socket.h>
#include <netinet/in.h>
#include <netdb.h>

#include "priv.h"

extern int h_errno;

enum
{
	Nname= 6,
};

static struct protoent r;

/*
 * ask cs(8) for the protocol's tuple (query: the database query, as
 * "!protocol=tcp ipv4proto=*"): its names and its number
 */
static struct protoent*
protoquery(char *query)
{
	int fd, i, m;
	char *p, *bp;
	int nn, na;
	static char buf[1024];
	static char *nptr[Nname+1];

	/* connect to server */
	fd = open("/net/cs", O_RDWR);
	if(fd < 0){
		h_errno = NO_RECOVERY;
		return 0;
	}

	snprintf(buf, sizeof buf, "%s", query);

	/* query the server */
	if(write(fd, buf, strlen(buf)) < 0){
		h_errno = TRY_AGAIN;
		close(fd);
		return 0;
	}
	lseek(fd, 0, 0);
	for(i = 0; i < sizeof(buf)-1; i += m){
		m = read(fd, buf+i, sizeof(buf) - 1 - i);
		if(m <= 0)
			break;
		buf[i+m++] = ' ';
	}
	close(fd);
	buf[i] = 0;

	/* parse the reply */
	nn = na = 0;
	for(bp = buf;;){
		p = strchr(bp, '=');
		if(p == 0)
			break;
		*p++ = 0;
		if(strcmp(bp, "protocol") == 0){
			if(!nn)
				r.p_name = p;
			if(nn < Nname)
				nptr[nn++] = p;
		} else if(strcmp(bp, "ipv4proto") == 0){
			r.p_proto = atoi(p);
			na++;
		}
		while(*p && *p != ' ')
			p++;
		if(*p)
			*p++ = 0;
		bp = p;
	}
	nptr[nn] = 0;
	r.p_aliases = nptr;
	if (nn+na == 0)
		return 0;

	return &r;
}

struct protoent*
getprotobyname(const char *name)
{
	char q[256];

	/* always expect a protocol# back */
	snprintf(q, sizeof q, "!protocol=%s ipv4proto=*", name);
	return protoquery(q);
}

/* 9space: by its number, the same query the other way round */
struct protoent*
getprotobynumber(int proto)
{
	char q[64];

	snprintf(q, sizeof q, "!ipv4proto=%d protocol=*", proto);
	return protoquery(q);
}
