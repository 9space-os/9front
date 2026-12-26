/* 9space: 32 bits, as POSIX's (htonl left the upper half of a 64-bit long unset) */
unsigned int
ntohl(unsigned int n)
{
	unsigned char *p;
	unsigned int h;

	p = (unsigned char*)&n;
	h = p[0];
	return h<<24|p[1]<<16|p[2]<<8|p[3];
}

unsigned int
htonl(unsigned int h)
{
	unsigned int n;
	unsigned char *p;

	p = (unsigned char*)&n;
	p[0] = h>>24;
	p[1] = h>>16;
	p[2] = h>>8;
	p[3] = h;
	return n;
}

unsigned short
ntohs(int x)
{
	unsigned short n;
	unsigned char *p;

	n = x;
	p = (unsigned char*)&n;
	return (p[0]<<8)|p[1];
}

unsigned short
htons(unsigned short h)
{
	unsigned short n;
	unsigned char *p;

	p = (unsigned char*)&n;
	p[0] = h>>8;
	p[1] = h;
	return n;
}
