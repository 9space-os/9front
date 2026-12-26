#include "lib.h"
#include <sys/stat.h>
#include <errno.h>
#include "sys9.h"
#include "dir.h"

/* fi is non-null if there is an fd associated with s */
void
_dirtostat(struct stat *s, Dir *d, Fdinfo *fi)
{
	int num;
	char *nam;

	/* 9space: the device whole (dev_t is 32 bits, ino_t 64: qid.path) */
	s->st_dev = (d->type<<16)|(d->dev&0xFFFF);
	s->st_ino = d->qid.path;
	s->st_mode = d->mode&0777;
	if(fi && (fi->flags&FD_ISTTY))
		s->st_mode |= S_IFCHR;
	else if((d->qid.path>>40) == 0x505459 && ((d->qid.path&0xF) == 2 || (d->qid.path&0xF) == 3))
		s->st_mode |= S_IFCHR;	/* 9space: a pty of ptyfs, either side (tcgetattr.c, _ptynum) */
	else if(fi && (fi->flags&FD_ISSOCK))
		s->st_mode |= 0140000;	/* 9space: S_IFSOCK (sys/stat.h has it with _BSD_EXTENSION) */
	else if(d->type == 'g' && fi)
		s->st_mode |= S_IFREG;	/* 9space: a shared memory object (gnu/mman.c) */
	else if(d->mode & 0x80000000)
		s->st_mode |= S_IFDIR;
	else if(d->type == '|' || d->type == 's')
		s->st_mode |= S_IFIFO;
	else if(d->type != 'M')
		s->st_mode |= S_IFCHR;
	else
		s->st_mode |= S_IFREG;
	s->st_nlink = 1;
	s->st_uid = 1;
	s->st_gid = 1;
	s->st_rdev = 0;
	s->st_size = d->length;
	if(fi && (fi->flags&FD_BUFFERED)){
#ifdef __GNUC_MINOR__
		extern int _bufn(int);

		s->st_size += _bufn(fi - _fdinfo);	/* 9space: read ahead, not taken yet */
#else
		if(fi->buf != 0)
			s->st_size = fi->buf->n;
#endif
	}
	s->st_atime = d->atime;
	s->st_mtime = d->mtime;
	s->st_ctime = d->mtime;
	if(fi && fi->uid != -2){
		s->st_uid = fi->uid;
		s->st_gid = fi->gid;
	} else {
		nam = d->uid;
		if(_getpw(&num, &nam, 0))
			s->st_uid = num;
		nam = d->gid;
		if(_getpw(&num, &nam, 0))
			s->st_gid = num;
		if(fi){
			fi->uid = s->st_uid;
			fi->gid = s->st_gid;
		}
	}
}
