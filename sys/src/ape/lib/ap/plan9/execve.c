#include "lib.h"
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include <signal.h>
#include "sys9.h"

extern char **environ;

void (*_sockexec)(void);	/* 9space: libbsd's (socket.c), if the program has sockets */

/*
 * 9space: a command to the descriptor's ctl file, dup(3): cloexec: the
 * kernel closes the descriptor at the exec (dup(3)'s ctl
 * file), not before: an exec that fails leaves it open, as POSIX, and a
 * pipe's end says no earlier than the exec that there was one
 */
int
_fdctl(int fd, char *cmd)
{
	char name[32];
	int f, n, r;

	strcpy(name, "#d/");
	strcpy(_ultoa(name+3, fd), "ctl");
	f = _OPEN(name, OWRITE|OCEXEC);
	if(f < 0)
		return -1;
	n = strlen(cmd);
	r = _WRITE(f, cmd, n) == n ? 0 : -1;
	_CLOSE(f);
	return r;
}

int
execve(const char *name, const char *argv[], const char *envp[])
{
	int n, f, i;
	char **e, *ss, *se;
	Fdinfo *fi;
	unsigned long flags;
	char buf[1024];

	{
		extern void _winchexec(void);

		_winchexec();	/* 9space: no SIGWINCH for the program after (signal.c) */
	}
	_RFORK(RFCENVG);
	/*
	 * To pass _fdinfo[] across exec, put lines like
	 *   fd flags oflags
	 * in $_fdinfo (for open fd's)
	 */

	f = _CREATE("/env/_fdinfo", OWRITE|OCEXEC, 0666);
	ss = buf;
	for(i = 0; i<OPEN_MAX; i++){
		if(i == f)
			continue;
		fi = &_fdinfo[i];
		flags = fi->flags;
		if(flags&FD_CLOEXEC){
			if(_fdctl(i, "cloexec") == 0)
				continue;
			_CLOSE(i);	/* 9front's kernel */
			fi->flags = 0;
			fi->oflags = 0;
		}else if(flags&FD_ISOPEN){
			if(f < 0)
				continue;
			ss = _ultoa(ss, i);
			*ss++ = ' ';
			ss = _ultoa(ss, flags);
			*ss++ = ' ';
			ss = _ultoa(ss, fi->oflags);
			*ss++ = '\n';
			n = ss-buf;
			if(n > sizeof(buf)-50){
				if(_WRITE(f, buf, n) != n)
					break;
				ss = buf;
			}
		}
	}
	if(f >= 0){
		if(ss > buf)
			_WRITE(f, buf, ss-buf);
		_CLOSE(f);
	}

	/*
	 * To pass _sighdlr[] across exec, set $_sighdlr
	 * to list of blank separated fd's that have
	 * SIG_IGN (the rest will be SIG_DFL).
	 * We write the variable, even if no signals
	 * are ignored, in case the current value of the
	 * variable ignored some.
	 */
	f = _CREATE("/env/_sighdlr", OWRITE|OCEXEC, 0666);
	if(f >= 0){
		ss = buf;
		for(i = 0; i <=MAXSIG; i++) {
			if(_sighdlr[i] == SIG_IGN) {
				ss = _ultoa(ss, i);
				*ss++ = ' ';
				n = ss-buf;
				if(n > sizeof(buf)-20){
					if(_WRITE(f, buf, n) != n)
						break;
					ss = buf;
				}
			}
		}
		if(ss > buf)
			_WRITE(f, buf, ss-buf);
		_CLOSE(f);
	}
	if(_sockexec)
		_sockexec();	/* 9space: $_sockinfo */
	if(envp){
		for(e = (char**)envp; (ss = *e); e++) {
			/* 9space: not the ones this program got: they were written just now */
			if(strncmp(ss, "_fdinfo=", 8) == 0 || strncmp(ss, "_sighdlr=", 9) == 0 || strncmp(ss, "_sockinfo=", 10) == 0)
				continue;
			if(strncmp(ss, "#()fn ", 6)==0){
				if((se = strchr(ss+6, '{'))==0)
					continue;
				while(se[-1]==' ') se--;
				n = se-(ss+6);
				if(n <= 0 || n >= sizeof(buf)-8)
					continue;	/* name too long */
				memcpy(buf, "/env/fn#", 8);
				memcpy(buf+8, ss+6, n);
				buf[8+n] = '\0';
				f = _CREATE(buf, OWRITE|OCEXEC, 0666);
				if(f < 0)
					continue;
				ss += 3;	/* past #() */
				_WRITE(f, ss, strlen(ss));
				_CLOSE(f);
			} else {
				if((se = strchr(ss, '='))==0)
					continue;
				n = se-ss;
				if(n <= 0 || n >= sizeof(buf)-5)
					continue;	/* name too long */
				memcpy(buf, "/env/", 5);
				memcpy(buf+5, ss, n);
				buf[5+n] = '\0';
				f = _CREATE(buf, OWRITE|OCEXEC, 0666);
				if(f < 0)
					continue;
				ss = ++se;	/* past = */
				se += strlen(se);
				while((n = (se - ss)) > 0){
					if(n > sizeof(buf))
						n = sizeof(buf);
					/* decode nulls (see _envsetup()) */
					for(i=0; i<n; i++)
						if((buf[i] = ss[i]) == 1)
							buf[i] = 0;
					if(_WRITE(f, buf, n) != n)
						break;
					ss += n;
				}
				_CLOSE(f);
			}
		}
	}
	{	/* GCC port: SIGCHLD's watcher is the old program's (gnu/sigchld.c) */
		extern void __sigchld_exec(void);

		__sigchld_exec();
	}
	_dotfix();	/* 9space: the new program begins there */
	n = _EXEC(name, argv);
	_syserrno();
	f = errno;
	for(i = 0; i<OPEN_MAX; i++)	/* a later F_SETFD may keep it */
		if(_fdinfo[i].flags & FD_CLOEXEC)
			_fdctl(i, "nocloexec");
	errno = f;
	return n;
}
