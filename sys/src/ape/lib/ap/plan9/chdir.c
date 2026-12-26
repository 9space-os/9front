#define _LOCK_EXTENSION
#include "lib.h"
#include <lock.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include "sys9.h"

/*
 * 9space: the working directory is the program's (POSIX), Plan 9's is the
 * proc's, and a thread is a proc: a chdir says its new directory to the other
 * threads, which go there before their next system call with a file
 * name (_dotfix, in APE's functions that take one).
 */
int	*(*_dotself)(void);	/* the thread's count of the chdirs it has followed; NULL: no threads (gnu/pthread.c) */
int	_dotgen;	/* chdirs since there are threads */

static char	*dotpath;
static Lock	dotlock;

/* the working directory's name, malloc'ed; NULL: an error */
char*
_dotname(void)
{
	char *s;
	int fd, n;

	if((fd = _OPEN(".", OREAD)) < 0)
		return NULL;
	for(n = 1024; ; n *= 2){
		if((s = malloc(n)) == NULL)
			break;
		if(_FD2PATH(fd, s, n) < 0){
			free(s);
			s = NULL;
			break;
		}
		if(strlen(s) < n-8)	/* not cut short, in the middle of a character either */
			break;
		free(s);
	}
	_CLOSE(fd);
	return s;
}

/* go where the last chdir of another thread went; dotlock held */
static void
follow(int *g)
{
	if(*g != _dotgen){
		if(dotpath != NULL)
			_CHDIR(dotpath);
		*g = _dotgen;
	}
}

void
_dotfix(void)
{
	int *g;

	if(_dotself == NULL || _dotgen == 0)
		return;
	g = _dotself();
	if(*g == _dotgen)
		return;
	lock(&dotlock);
	follow(g);
	unlock(&dotlock);
}

/* a fork's child: the lock may have been another thread's */
void
_dotforkchild(void)
{
	dotlock.val = 0;
}

int
chdir(const char *f)
{
	int n, *g;
	char *s;

	if(_dotself == NULL){
		n = _CHDIR(f);
		if(n < 0)
			_syserrno();
		return n;
	}
	g = _dotself();
	lock(&dotlock);
	follow(g);
	n = _CHDIR(f);
	if(n < 0)
		_syserrno();
	else if((s = _dotname()) != NULL){
		free(dotpath);
		dotpath = s;
		*g = ++_dotgen;
	}
	unlock(&dotlock);
	return n;
}
