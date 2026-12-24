#include "lib.h"
#include <sys/stat.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>
#include "sys9.h"

/*
 * 9space: advisory file locks, the kernel's: commands written to the
 * descriptor's ctl file, dup(3).  They hold between the processes of
 * one machine, and go with the process.
 *
 * _filelock: one command for fd; -1 and errno if it fails, and in err,
 * if there is one, the kernel's words.
 */
int
_filelock(int fd, char *cmd, char *err, int nerr)
{
	char name[32], buf[ERRMAX], *p;
	int cfd, n;

	strcpy(name, "#d/");
	p = _ultoa(name+3, fd);
	strcpy(p, "ctl");
	cfd = _OPEN(name, OWRITE|OCEXEC);
	if(cfd < 0){
		_syserrno();
		return -1;
	}
	n = strlen(cmd);
	if(_WRITE(cfd, cmd, n) == n){
		_CLOSE(cfd);
		return 0;
	}
	buf[0] = 0;
	_ERRSTR(buf, sizeof buf);
	_CLOSE(cfd);
	if(err != 0){
		strncpy(err, buf, nerr);
		err[nerr-1] = 0;
	}
	if(strncmp(buf, "file is locked", 14) == 0)
		errno = EAGAIN;
	else if(strncmp(buf, "interrupted", 11) == 0)
		errno = EINTR;
	else if(strncmp(buf, "waiting for the lock", 20) == 0)
		errno = EDEADLK;
	else if(strncmp(buf, "fd out of range", 15) == 0)
		errno = EBADF;
	else
		errno = ENOLCK;	/* too many; or a kernel without file locks (9front's) */
	return -1;
}

static char*
vtoa(char *p, long long v)
{
	char s[24];
	int i;

	i = sizeof s;
	do{
		s[--i] = '0' + (int)(v%10);
		v /= 10;
	}while(v > 0);
	memcpy(p, s+i, sizeof s - i);
	return p + sizeof s - i;
}

static long long
atov(char **pp)
{
	char *p;
	long long v;

	v = 0;
	for(p = *pp; *p == ' '; p++)
		;
	for(; *p >= '0' && *p <= '9'; p++)
		v = v*10 + (*p-'0');
	*pp = p;
	return v;
}

/* fcntl's F_GETLK, F_SETLK, F_SETLKW */
int
_fcntllock(int fd, int cmd, struct flock *lk)
{
	char buf[128], err[ERRMAX], *p;
	struct stat st;
	long long start, len;
	int acc;

	if(lk == 0){
		errno = EFAULT;
		return -1;
	}
	if(lk->l_type != F_RDLCK && lk->l_type != F_WRLCK && (lk->l_type != F_UNLCK || cmd == F_GETLK)){
		errno = EINVAL;
		return -1;
	}
	acc = _fdinfo[fd].oflags & O_ACCMODE;
	if(cmd != F_GETLK)
	if((lk->l_type == F_RDLCK && acc == O_WRONLY) || (lk->l_type == F_WRLCK && acc == O_RDONLY)){
		errno = EBADF;
		return -1;
	}

	start = lk->l_start;
	switch(lk->l_whence){
	case SEEK_SET:
		break;
	case SEEK_CUR:
		start += lseek(fd, 0, SEEK_CUR);
		break;
	case SEEK_END:
		if(fstat(fd, &st) < 0)
			return -1;
		start += st.st_size;
		break;
	default:
		errno = EINVAL;
		return -1;
	}
	len = lk->l_len;
	if(len < 0){	/* the bytes before */
		start += len;
		len = -len;
	}
	if(start < 0 || len < 0){
		errno = EINVAL;
		return -1;
	}

	p = buf;
	strcpy(p, cmd == F_GETLK ? "test " : "lock ");
	p += 5;
	strcpy(p, lk->l_type == F_RDLCK ? "rd " : lk->l_type == F_WRLCK ? "wr " : "un ");
	p += 3;
	p = vtoa(p, start);
	*p++ = ' ';
	p = vtoa(p, len);
	strcpy(p, cmd == F_SETLK ? " nb" : "");

	err[0] = 0;
	if(_filelock(fd, buf, err, sizeof err) == 0){
		if(cmd == F_GETLK)
			lk->l_type = F_UNLCK;
		return 0;
	}
	if(cmd != F_GETLK || errno != EAGAIN)
		return -1;

	/* who is in the way: "file is locked: wr start length pid" */
	p = strchr(err, ':');
	if(p == 0 || strlen(p) < 5){
		errno = ENOLCK;
		return -1;
	}
	lk->l_type = p[2] == 'w' ? F_WRLCK : F_RDLCK;
	lk->l_whence = SEEK_SET;
	p += 4;
	lk->l_start = atov(&p);
	lk->l_len = atov(&p);
	lk->l_pid = atov(&p);
	return 0;
}
