#include "lib.h"
#include <unistd.h>
#include "sys9.h"

pid_t
setsid(void)
{
	if(_RFORK(RFNAMEG|RFNOTEG) < 0){
		_syserrno();
		return -1;
	}
	_sessleader = 1;
	setpgid(0, 0);	/* 9space: the group's number is the leader's pid: kill(-pid) */
	return getpgrp();
}
