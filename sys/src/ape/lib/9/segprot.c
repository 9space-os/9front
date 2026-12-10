#include <lib9.h>

extern	int	_SEGPROT(void*, unsigned long, int);

/* 9space: segflush(2) */
int
segprot(void *va, unsigned long len, int prot)
{
	return _SEGPROT(va, len, prot);
}
