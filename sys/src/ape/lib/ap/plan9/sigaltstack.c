#include "lib.h"
#include "sys9.h"
#include <signal.h>
#include <errno.h>
#include <stdint.h>

/*
 * 9space: POSIX's sigaltstack by notestack(2): the kernel builds the note's
 * frame at the top of that stack unless the proc is on it already, and the
 * handler runs there (notetramp's noted(NSAVE) keeps the frame's stack).
 * The stack is the proc's: a thread (rfork with RFMEM) starts without one,
 * fork keeps it, exec drops it.
 */
int
sigaltstack(const stack_t *ss, stack_t *oss)
{
	uintptr_t cur[2], nw[2];
	char here;
	int on;

	if(_NOTESTACK(0, cur) < 0){
		_syserrno();
		return -1;
	}
	on = cur[1] != 0 && (uintptr_t)&here > cur[0] && (uintptr_t)&here <= cur[0]+cur[1];
	if(ss != 0){
		if(on){
			errno = EPERM;
			return -1;
		}
		if(ss->ss_flags & ~SS_DISABLE){
			errno = EINVAL;
			return -1;
		}
		if(ss->ss_flags & SS_DISABLE)
			nw[0] = nw[1] = 0;
		else{
			if(ss->ss_size < MINSIGSTKSZ){
				errno = ENOMEM;
				return -1;
			}
			nw[0] = (uintptr_t)ss->ss_sp;
			nw[1] = ss->ss_size;
		}
		if(_NOTESTACK(nw, 0) < 0){
			_syserrno();
			return -1;
		}
	}
	if(oss != 0){
		oss->ss_sp = (void*)cur[0];
		oss->ss_size = cur[1];
		oss->ss_flags = cur[1] == 0 ? SS_DISABLE : on ? SS_ONSTACK : 0;
	}
	return 0;
}
