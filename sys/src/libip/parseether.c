#include <u.h>
#include <libc.h>

static int
hexdigit(int c)
{
	return c != 0 && strchr("0123456789abcdefABCDEF", c) != nil;
}

/* six bytes of one or two digits, with or without : between them */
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
		if(!hexdigit(*p) && *p != ':')
			return -1;
		nip[1] = *p++;
		nip[2] = 0;
		to[i] = strtoul(nip, 0, 16);
		if(*p == ':')
			p++;
	}
	return 0;
}
