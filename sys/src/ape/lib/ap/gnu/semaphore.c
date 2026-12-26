/*
 * POSIX's semaphores on 9front's semacquire(2), which is what a
 * POSIX semaphore is: sem_wait takes one, waiting while there is none
 * (a note interrupts it: EINTR), sem_post gives one back. sem_timedwait's
 * time is CLOCK_REALTIME's (POSIX), tsemacquire waits by milliseconds.
 */
#include <semaphore.h>
#include <errno.h>
#include <fcntl.h>
#include <stdarg.h>
#include <string.h>
#include <time.h>
#include <unistd.h>
#include <sys/mman.h>
#include <sys/stat.h>

extern int _SEMACQUIRE(int *, int);
extern int _TSEMACQUIRE(int *, unsigned long);
extern int _SEMRELEASE(int *, int);

int
sem_init(sem_t *s, int pshared, unsigned v)
{
	(void)pshared;
	if(v > SEM_VALUE_MAX){
		errno = EINVAL;
		return -1;
	}
	s->__count = v;
	return 0;
}

int
sem_destroy(sem_t *s)
{
	(void)s;
	return 0;
}

int
sem_wait(sem_t *s)
{
	if(_SEMACQUIRE(&s->__count, 1) < 0){
		errno = EINTR;
		return -1;
	}
	return 0;
}

int
sem_trywait(sem_t *s)
{
	if(_SEMACQUIRE(&s->__count, 0) <= 0){
		errno = EAGAIN;
		return -1;
	}
	return 0;
}

int
sem_timedwait(sem_t *s, const struct timespec *t)
{
	struct timespec now;
	long long ms;
	int r;

	if(t->tv_nsec < 0 || t->tv_nsec >= 1000000000){
		errno = EINVAL;
		return -1;
	}
	if(_SEMACQUIRE(&s->__count, 0) > 0)
		return 0;
	clock_gettime(CLOCK_REALTIME, &now);
	ms = (t->tv_sec - now.tv_sec) * 1000LL + (t->tv_nsec - now.tv_nsec) / 1000000;
	if(ms <= 0){
		errno = ETIMEDOUT;
		return -1;
	}
	r = _TSEMACQUIRE(&s->__count, ms);
	if(r > 0)
		return 0;
	errno = r == 0 ? ETIMEDOUT : EINTR;
	return -1;
}

int
sem_post(sem_t *s)
{
	if(s->__count == SEM_VALUE_MAX){
		errno = EOVERFLOW;
		return -1;
	}
	_SEMRELEASE(&s->__count, 1);
	return 0;
}

int
sem_getvalue(sem_t *s, int *v)
{
	*v = s->__count < 0 ? 0 : s->__count;
	return 0;
}

/*
 * 9space: the named ones: each a shared memory object (shm_open's, a segment
 * of segment(3)) that holds the count. A new segment is zero and the first
 * value is released into it, so whoever opens it before that only waits.
 */
static int
semname(char *buf, size_t n, const char *name)
{
	while(*name == '/')
		name++;
	if(*name == 0 || strchr(name, '/') != NULL){
		errno = EINVAL;
		return -1;
	}
	if(strlen(name) + sizeof "sem." > n){
		errno = ENAMETOOLONG;
		return -1;
	}
	strcpy(buf, "sem.");
	strcat(buf, name);
	return 0;
}

sem_t*
sem_open(const char *name, int flags, ...)
{
	char buf[100];	/* mman.c: a segment's name with its prefix is below 128 */
	struct timespec ts;
	va_list va;
	mode_t mode;
	unsigned v;
	void *p;
	int fd, new, e, i;

	mode = 0;
	v = 0;
	if(flags & O_CREAT){
		va_start(va, flags);
		mode = va_arg(va, int);
		v = va_arg(va, unsigned);
		va_end(va);
		if(v > SEM_VALUE_MAX){
			errno = EINVAL;
			return SEM_FAILED;
		}
	}
	if(semname(buf, sizeof buf, name) < 0)
		return SEM_FAILED;
	new = 0;
	fd = -1;
	if(flags & O_CREAT){
		fd = shm_open(buf, O_RDWR|O_CREAT|O_EXCL, mode);
		if(fd >= 0)
			new = 1;
		else if(errno != EEXIST || (flags & O_EXCL))
			return SEM_FAILED;
	}
	if(fd < 0 && (fd = shm_open(buf, O_RDWR, 0)) < 0)
		return SEM_FAILED;
	p = MAP_FAILED;
	if(!new || ftruncate(fd, sizeof(sem_t)) == 0)
		for(i = 0; i < 1000; i++){
			p = mmap(NULL, sizeof(sem_t), PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0);
			if(p != MAP_FAILED || new || errno != ENXIO)
				break;
			ts.tv_sec = 0;		/* its maker has not given it a size yet */
			ts.tv_nsec = 1000000;
			nanosleep(&ts, NULL);
		}
	e = errno;
	close(fd);
	if(p == MAP_FAILED){
		if(new)
			shm_unlink(buf);
		errno = e;
		return SEM_FAILED;
	}
	if(new && v > 0)
		_SEMRELEASE(&((sem_t*)p)->__count, v);
	return p;
}

int
sem_close(sem_t *s)
{
	return munmap(s, sizeof *s);
}

int
sem_unlink(const char *name)
{
	char buf[100];

	if(semname(buf, sizeof buf, name) < 0)
		return -1;
	return shm_unlink(buf);
}
