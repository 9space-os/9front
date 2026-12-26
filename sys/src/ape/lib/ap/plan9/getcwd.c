#include "lib.h"
#include <stddef.h>
#include <stdlib.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>

extern char*	_dotname(void);	/* chdir.c */

/* 9space: ERANGE for a name that does not fit (it was cut short); buf NULL: malloc'ed, as elsewhere */
char*
getcwd(char *buf, size_t len)
{
	char *s;
	size_t n;

	if(buf != NULL && len == 0){
		errno = EINVAL;
		return NULL;
	}
	_dotfix();
	if((s = _dotname()) == NULL){
		errno = EACCES;
		return NULL;
	}
/* RSC: is this necessary? */
	if(s[0] == 0)
		strcpy(s, "/");
	n = strlen(s)+1;
	if(buf == NULL && len == 0)
		return s;
	if(n > len){
		free(s);
		errno = ERANGE;
		return NULL;
	}
	if(buf == NULL && (buf = malloc(len)) == NULL){
		free(s);
		errno = ENOMEM;
		return NULL;
	}
	memmove(buf, s, n);
	free(s);
	return buf;
}
