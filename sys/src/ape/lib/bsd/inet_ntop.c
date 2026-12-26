/* posix */
#include <sys/types.h>
#include <unistd.h>
#include <stdlib.h>
#include <stdio.h>
#include <string.h>

/* bsd extensions */
#include <sys/uio.h>
#include <sys/socket.h>
#include <netinet/in.h>

#include <errno.h>

char*
inet_ntop(int af, const void *src, char *dst, int size)
{
	static unsigned char v4prefix[12] = {
		0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
		0x00, 0x00, 0xff, 0xff, };

	const unsigned char *p;
	char *t;
	int i, j, z, nz;

	if(af == AF_INET){
		p = (const unsigned char*)&(((const struct in_addr*)src)->s_addr);
Dot4:
		if(size < INET_ADDRSTRLEN){
			errno = ENOSPC;
			return 0;
		}
		snprintf(dst, size, "%d.%d.%d.%d", p[0], p[1], p[2], p[3]);
		return dst;
	}

	if(af != AF_INET6){
		errno = EAFNOSUPPORT;
		return 0;
	}

	p = ((const struct in6_addr*)src)->s6_addr;
	if(memcmp(p, v4prefix, 12) == 0){
		p += 12;
		goto Dot4;
	}

	if(size < INET6_ADDRSTRLEN){
		errno = ENOSPC;
		return 0;
	}

	/* 9space: the longest run of zeros, two at least, as :: (RFC 5952) */
	z = nz = 0;
	for(i=0; i<16; i += 2){
		for(j=i; j<16 && p[j] == 0 && p[j+1] == 0; j += 2)
			;
		if(j-i > nz && j-i > 2){
			z = i;
			nz = j-i;
		}
	}
	t = dst;
	for(i=0; i<16; i += 2){
		unsigned int w;

		if(nz > 0 && i == z){
			*t++ = ':';
			i += nz-2;
			if(i == 14)
				*t++ = ':';
			continue;
		}
		if(i > 0)
			*t++ = ':';
		w = p[i]<<8 | p[i+1];
		sprintf(t, "%x", w);
		t += strlen(t);
	}
	*t = 0;
	return dst;
}
