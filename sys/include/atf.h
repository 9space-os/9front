#pragma lib "libatf.a"
#pragma src "/sys/src/libatf"

/* tests as cases of a program, each run in a process of its own by atfrun(1): atf(2) */
typedef struct Atfcase Atfcase;
struct Atfcase
{
	char	*name;		/* letters, digits, _ and - */
	char	*descr;
	void	(*fn)(void);
	int	timeout;	/* seconds, 0: atfrun's default */
	char	*require;	/* "name=value;name=value" */
	void	(*cleanup)(void);
};

/* the table's end is an entry without a name */
void	atfmain(int, char**, Atfcase*);

/* what, whether it holds, the detail when not (print(2)'s format or nil) */
void	atfcheck(char*, int, char*, ...);
void	atfrequire(char*, int, char*, ...);

void	atffail(char*, ...);
void	atfpass(void);
void	atfskip(char*, ...);
void	atfxfail(char*, ...);
char*	atfvar(char*, char*);

/* ends the program: exits, or a libthread program's threadexitsall */
extern	void	(*atfexits)(char*);

/* the message's arguments are evaluated after the condition, and only if it is false */
#ifdef __FILE__
#define	ATFLINE	__FILE__, __LINE__
#else
#define	ATFLINE	nil, 0	/* 6c and the others know the two only with -p */
#endif
#define	CHECK(c, ...)	do{ if(c) atfcheck(nil, 1, nil); else atfcheckat(ATFLINE, 0, __VA_ARGS__); }while(0)
#define	REQUIRE(c, ...)	do{ if(c) atfcheck(nil, 1, nil); else atfcheckat(ATFLINE, 1, __VA_ARGS__); }while(0)
void	atfcheckat(char*, int, int, char*, ...);

#pragma	varargck	argpos	atfcheck	3
#pragma	varargck	argpos	atfrequire	3
#pragma	varargck	argpos	atffail		1
#pragma	varargck	argpos	atfskip		1
#pragma	varargck	argpos	atfxfail	1
#pragma	varargck	argpos	atfcheckat	4
