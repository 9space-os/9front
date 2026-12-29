#ifndef __netinet_in__
#define __netinet_in__

#ifdef __cplusplus
extern "C" {
#endif

/*
 * Copyright (c) 1982, 1986, 1990 Regents of the University of California.
 * All rights reserved.
 *
 * Redistribution is only permitted until one year after the first shipment
 * of 4.4BSD by the Regents.  Otherwise, redistribution and use in source and
 * binary forms are permitted provided that: (1) source distributions retain
 * this entire copyright notice and comment, and (2) distributions including
 * binaries display the following acknowledgement:  This product includes
 * software developed by the University of California, Berkeley and its
 * contributors'' in the documentation or other materials provided with the
 * distribution and in all advertising materials mentioning features or use
 * of this software.  Neither the name of the University nor the names of
 * its contributors may be used to endorse or promote products derived from
 * this software without specific prior written permission.
 * THIS SOFTWARE IS PROVIDED AS IS'' AND WITHOUT ANY EXPRESS OR IMPLIED
 * WARRANTIES, INCLUDING, WITHOUT LIMITATION, THE IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE.
 *
 *	@(#)in.h	7.10 (Berkeley) 6/28/90 plus MULTICAST 1.1
 */

/*
 * Constants and structures defined by the internet system,
 * Per RFC 790, September 1981.
 */

/*
 * Protocols
 */
#define	IPPROTO_IP		0		/* dummy for IP */
#define	IPPROTO_ICMP		1		/* control message protocol */
#define	IPPROTO_GGP		3		/* gateway^2 (deprecated) */
#define	IPPROTO_TCP		6		/* tcp */
#define	IPPROTO_EGP		8		/* exterior gateway protocol */
#define	IPPROTO_PUP		12		/* pup */
#define	IPPROTO_UDP		17		/* user datagram protocol */
#define	IPPROTO_IDP		22		/* xns idp */
#define	IPPROTO_TP		29 		/* tp-4 w/ class negotiation */
#define	IPPROTO_EON		80		/* ISO cnlp */

#define	IPPROTO_IPV6		41		/* 9space: IPv6's options */
#define	IPPROTO_ICMPV6		58
#define	IPV6_V6ONLY		26		/* setsockopt: kept, no effect */
#define	IPPROTO_RAW		255		/* raw IP packet */
#define	IPPROTO_MAX		256


/*
 * Local port number conventions:
 * Ports < IPPORT_RESERVED are reserved for
 * privileged processes (e.g. root).
 * Ports > IPPORT_USERRESERVED are reserved
 * for servers, not necessarily privileged.
 */
#define	IPPORT_RESERVED		1024
#define	IPPORT_USERRESERVED	5000

/*
 * Internet address (a structure for historical reasons)
 */
/* 9space: 32 bits, as the address is (was unsigned long: 8 bytes under gcc, and
 * inet_pton wrote 8 over a destination of 4) */
typedef unsigned int	in_addr_t;
typedef unsigned short	in_port_t;
struct in_addr {
	in_addr_t s_addr;
};

/*
 * Definitions of bits in internet address integers.
 * On subnets, the decomposition of addresses to host and net parts
 * is done according to subnet mask, not the masks here.
 */
#define	IN_CLASSA(i)		(((long)(i) & 0x80000000) == 0)
#define	IN_CLASSA_NET		0xff000000
#define	IN_CLASSA_NSHIFT	24
#define	IN_CLASSA_HOST		0x00ffffff
#define	IN_CLASSA_MAX		128

#define	IN_CLASSB(i)		(((long)(i) & 0xc0000000) == 0x80000000)
#define	IN_CLASSB_NET		0xffff0000
#define	IN_CLASSB_NSHIFT	16
#define	IN_CLASSB_HOST		0x0000ffff
#define	IN_CLASSB_MAX		65536

#define	IN_CLASSC(i)		(((long)(i) & 0xe0000000) == 0xc0000000)
#define	IN_CLASSC_NET		0xffffff00
#define	IN_CLASSC_NSHIFT	8
#define	IN_CLASSC_HOST		0x000000ff

#define	IN_CLASSD(i)		(((long)(i) & 0xf0000000) == 0xe0000000)
#define	IN_MULTICAST(i)		IN_CLASSD(i)

#define	IN_EXPERIMENTAL(i)	(((long)(i) & 0xe0000000) == 0xe0000000)
#define	IN_BADCLASS(i)		(((long)(i) & 0xf0000000) == 0xf0000000)

#define	INADDR_ANY		((in_addr_t)0x00000000)
#define	INADDR_LOOPBACK		((in_addr_t)0x7f000001)
#define	INADDR_BROADCAST	((in_addr_t)0xffffffff)	/* must be masked */
#define INADDR_NONE		((in_addr_t)0xffffffff)	/* -1 return */

#define	IN_LOOPBACKNET		127			/* official! */

/*
 * IPv6 internet address.
 */ 
struct in6_addr {
	unsigned char s6_addr[16];
};

extern struct in6_addr in6addr_any;
extern struct in6_addr in6addr_loopback;

#define IN6ADDR_ANY_INIT \
	{{ 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
	   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 }}

#define IN6ADDR_LOOPBACK_INIT \
	{{ 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, \
	   0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01 }}

/*
 * Socket address, internet style.
 */
struct sockaddr_in {
	short		sin_family;
	unsigned short	sin_port;
	struct in_addr	sin_addr;
	char		sin_zero[8];
};

struct sockaddr_in6 {
	short		sin6_family;
	unsigned short	sin6_port;
	unsigned int	sin6_flowinfo;
	struct in6_addr	sin6_addr;
	unsigned int	sin6_scope_id;
};

/*
 * Structure used to describe IP options.
 * Used to store options internally, to pass them to a process,
 * or to restore options retrieved earlier.
 * The ip_dst is used for the first-hop gateway when using a source route
 * (this gets put into the header proper).
 */
struct ip_opts {
	struct	in_addr ip_dst;		/* first hop, 0 w/o src rt */
	char	ip_opts[40];		/* actually variable in size */
};

/*
 * Options for use with [gs]etsockopt at the IP level.
 * First word of comment is data type; bool is stored in int.
 */
#define	IP_OPTIONS	1	/* buf/ip_opts; set/get IP per-packet options */
#define	IP_HDRINCL	7	/* int; header is included with data (raw) */
#define	IP_TOS		8	/* int; IP type of service and precedence */
#define	IP_TTL		9	/* int; IP time to live */

extern unsigned int	ntohl(unsigned int x);
extern unsigned short	ntohs(unsigned short x);
extern unsigned int	htonl(unsigned int x);
extern unsigned short	htons(unsigned short x);
extern in_addr_t	inet_addr(const char*);
extern int		inet_aton(const char*, struct in_addr*);
extern char*		inet_ntoa(struct in_addr);

extern char*		inet_ntop(int af, const void *src, char *dst, int size);	/* 9space: src const, as POSIX's */
extern int		inet_pton(int af, const char *src, void *dst);

#define INET_ADDRSTRLEN		16
#define INET6_ADDRSTRLEN	46

#ifdef __cplusplus
}
#endif

#if defined(__GNUC__) || defined(_APE_GNU)
/* GCC port: the IPv6 address tests of RFC 3493 APE has not had */
#ifndef IN6_IS_ADDR_UNSPECIFIED	/* 9space: these four */
#define IN6_IS_ADDR_UNSPECIFIED(a)	__in6_head((const unsigned char *)(a), 0, 0)
#endif
#ifndef IN6_IS_ADDR_LOOPBACK
#define IN6_IS_ADDR_LOOPBACK(a)	__in6_head((const unsigned char *)(a), 0, 1)
#endif
#ifndef IN6_IS_ADDR_V4MAPPED
#define IN6_IS_ADDR_V4MAPPED(a)	__in6_head((const unsigned char *)(a), 1, 0)
#endif
#ifndef IN6_IS_ADDR_V4COMPAT
#define IN6_IS_ADDR_V4COMPAT(a)	__in6_head((const unsigned char *)(a), 2, 0)
#endif
/* kind 0: all zeros, the last byte last; 1: ::ffff:a.b.c.d; 2: ::a.b.c.d but not :: or ::1 */
static __inline__ int
__in6_head(const unsigned char *a, int kind, int last)
{
	int i;

	for(i = 0; i < 10; i++)
		if(a[i] != 0)
			return 0;
	if(kind == 1)
		return a[10] == 0xff && a[11] == 0xff;
	if(a[10] != 0 || a[11] != 0)
		return 0;
	i = a[12] != 0 || a[13] != 0 || a[14] != 0;
	return kind == 2 ? i || a[15] > 1 : !i && a[15] == last;
}
#ifndef IN6_IS_ADDR_LINKLOCAL
#define IN6_IS_ADDR_LINKLOCAL(a) \
	(((const unsigned char *)(a))[0] == 0xfe && (((const unsigned char *)(a))[1] & 0xc0) == 0x80)
#endif
#ifndef IN6_IS_ADDR_SITELOCAL
#define IN6_IS_ADDR_SITELOCAL(a) \
	(((const unsigned char *)(a))[0] == 0xfe && (((const unsigned char *)(a))[1] & 0xc0) == 0xc0)
#endif
#ifndef IN6_IS_ADDR_MULTICAST
#define IN6_IS_ADDR_MULTICAST(a) (((const unsigned char *)(a))[0] == 0xff)
#endif
#endif
#endif /* __netinet_in__ */
