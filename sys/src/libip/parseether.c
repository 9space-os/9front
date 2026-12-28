#include <u.h>
#include <libc.h>
#include <ctype.h>

static int
hexdigit(int c)
{
	return c != 0 && strchr("0123456789abcdefABCDEF", c) != nil;
}

/* six bytes of two digits, or of one or two with : between them */
int
parseether(uchar *to, char *from)
{
	char nip[4];
	char *p;
	int i;

	p = from;
	for(i = 0; i < 6; i++){
		if(!hexdigit(*p))
			return -1;
		nip[0] = *p++;
		nip[1] = 0;
		nip[2] = 0;
		if(hexdigit(*p))
			nip[1] = *p++;
		else if(*p != ':' && (i < 5 || p[-2] != ':' || isalnum((uchar)*p)))
			return -1;
		to[i] = strtoul(nip, 0, 16);
		if(*p == ':')
			p++;
	}
	return 0;
}
