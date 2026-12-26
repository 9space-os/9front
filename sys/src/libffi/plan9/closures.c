/*
 * SPDX-License-Identifier: MIT
 *
 * libffi's closures for 9space (its closures.c and tramp.c, by hand): memory is
 * never writable and executable at once (segprot(2)). libffi's static
 * trampolines need neither: a table of the same code, each reading its closure and
 * its target from a block one table's size after it. A table here is a copy
 * of that code, made executable, and the page of blocks behind it, writable.
 */
#include <fficonfig.h>
#include <ffi.h>
#include <ffi_common.h>
#include <tramp.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>

extern void *ffi_tramp_arch(size_t *, size_t *);	/* the port's ffi.c: the code */

typedef struct Parm Parm;
typedef struct Slot Slot;

struct Parm {	/* the assembly reads it */
	void	*data;
	void	*target;
};

struct Slot {
	char	*code;
	Parm	*parm;
	Slot	*next;	/* free */
};

static pthread_mutex_t lk = PTHREAD_MUTEX_INITIALIZER;
static Slot *freeslots;

/* one more table; tables stay for good */
static int
grow(void)
{
	size_t tsize, msize, i, n;
	char *code, *p;
	Slot *s;

	code = ffi_tramp_arch(&tsize, &msize);
	n = msize/tsize;
	if((s = malloc(n*sizeof *s)) == NULL)
		return -1;
	p = mmap(NULL, 2*msize, PROT_READ|PROT_WRITE, MAP_PRIVATE|MAP_ANONYMOUS, -1, 0);
	if(p == MAP_FAILED){
		free(s);
		return -1;
	}
	memcpy(p, code, msize);
	__builtin___clear_cache(p, p+msize);
	if(mprotect(p, msize, PROT_READ|PROT_EXEC) < 0){
		munmap(p, 2*msize);
		free(s);
		return -1;
	}
	for(i = 0; i < n; i++){
		s[i].code = p + i*tsize;
		s[i].parm = (Parm*)(p + msize + i*tsize);
		s[i].next = freeslots;
		freeslots = &s[i];
	}
	return 0;
}

int
ffi_tramp_is_supported(void)
{
	return 1;
}

void*
ffi_tramp_alloc(int flags)
{
	Slot *s;

	(void)flags;
	pthread_mutex_lock(&lk);
	s = NULL;
	if(freeslots != NULL || grow() == 0){
		s = freeslots;
		freeslots = s->next;
	}
	pthread_mutex_unlock(&lk);
	return s;
}

void
ffi_tramp_set_parms(void *tramp, void *target, void *data)
{
	Slot *s = tramp;

	s->parm->data = data;
	s->parm->target = target;
}

void*
ffi_tramp_get_addr(void *tramp)
{
	return ((Slot*)tramp)->code;
}

void
ffi_tramp_free(void *tramp)
{
	Slot *s = tramp;

	pthread_mutex_lock(&lk);
	s->next = freeslots;
	freeslots = s;
	pthread_mutex_unlock(&lk);
}

void*
ffi_closure_alloc(size_t size, void **code)
{
	ffi_closure *c;

	if(code == NULL)
		return NULL;
	if(size < sizeof *c)
		size = sizeof *c;
	if((c = calloc(1, size)) == NULL)
		return NULL;
	if((c->ftramp = ffi_tramp_alloc(0)) == NULL){
		free(c);
		return NULL;
	}
	*code = ffi_tramp_get_addr(c->ftramp);
	return c;
}

void
ffi_closure_free(void *p)
{
	ffi_closure *c = p;

	if(c == NULL)
		return;
	ffi_tramp_free(c->ftramp);
	free(c);
}

/* a closure is ours, or it cannot be called at all */
int FFI_HIDDEN
ffi_tramp_is_present(void *p)
{
	return ((ffi_closure*)p)->ftramp != NULL;
}

/* the writable closure is the only one: no second mapping */
void* FFI_HIDDEN
ffi_data_to_code_pointer(void *data)
{
	return data;
}
