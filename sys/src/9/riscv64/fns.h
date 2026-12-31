#include "../port/portfns.h"
#define MMUFLUSHRANGE	1	/* mmu.c has mmuflushrange (proc.c) */

/* l.s */
extern int tas(void *);
extern int cmpswap(long*, long, long);
#ifdef __GNUC__
extern int cas(int*, int, int);	/* GCC port: 32 bits; cmpswap is 64 bits with gcc's long (l.S) */
#define semcas(p, o, n)	cas((p), (o), (n))	/* GCC port: 32-bit user semaphores (port/sysproc.c) */
#endif
extern void coherence(void);
extern void idlehands(void);
extern uvlong vcycles(void);
extern uvlong cpucycles(void);	/* l.S: the cycle csr */
#define cycles(ip) *(ip) = vcycles()
extern void touser(uintptr sp);
extern void forkret(void);
extern void noteret(void);
extern void fpon(void);
extern void fpoff(void);
extern void fpsaveregs(void*);
extern void fploadregs(void*);
extern void setsatp(uvlong);
extern void flushtlb(void);
extern void flushtlbva(uintptr);
extern void flushtlbasid(uintptr);
extern void fencei(void);
extern uvlong getsie(void);
extern void setsie(uvlong);
extern uvlong getsip(void);
extern void setsip(uvlong);
extern void setstvec(uintptr);
extern void setscounteren(uvlong);
extern vlong sbicall(uvlong, uvlong, uvlong, uvlong, uvlong, uvlong*);
extern void strap(void);
extern int peek(void*, void*, int);
extern void _peekend(void);

/* sbi */
extern void sbisettimer(uvlong);
extern void sbisendipi(int);
extern int sbihartstart(int, uintptr, uintptr);
extern void sbireset(int);
extern void sbihartstop(void);
extern void sbiputs(char*, int);

/* mmu */
#define	getpgcolor(a)	0
extern uintptr paddr(void*);
#define PADDR(a) paddr((void*)(a))
extern uintptr cankaddr(uintptr);
extern void* kaddr(uintptr);
#define KADDR(a) kaddr(a)
extern void kmapinval(void);
#define	VA(k)	((uintptr)(k))
extern KMap *kmap(Page*);
extern void kunmap(KMap*);
extern void kmapram(uintptr, uintptr);
extern volatile void* vmap(uvlong, vlong);	/* device registers: volatile (gcc moves, merges, narrows plain accesses) */
extern void vunmap(volatile void*, vlong);
extern void mmu1init(void);
extern void putasid(Proc*);
extern void meminit(void);

/* clock */
extern void clockinit(void);
extern void synccycles(void);
extern void clockshutdown(void);
extern void clockintr(Ureg*);

/* fpu */
extern void fpuinit(void);
extern void fpuprocsetup(Proc*);
extern void fpuprocfork(Proc*);
extern void fpuprocsave(Proc*);
extern void fpuprocrestore(Proc*);
extern void fpukenter(Ureg*);
extern void fpukexit(Ureg*);
extern void mathtrap(Ureg*);

/* trap */
extern void trapinit(void);
extern int userureg(Ureg*);
extern void evenaddr(uintptr);
extern void setkernur(Ureg*, Proc*);
extern void procfork(Proc*);
extern void procsetup(Proc*);
extern void procsave(Proc*);
extern void procrestore(Proc *);
extern void trap(Ureg*);
extern void syscall(Ureg*);
extern void dumpstack(void);
extern void dumpregs(Ureg*);

/* plic */
extern void intrinit(void);
extern void intrcpushutdown(void);
extern void intrsoff(void);
extern void intrenable(int, void (*)(Ureg*, void*), void*, int, char*);
extern void intrdisable(int, void (*)(Ureg*, void*), void*, int, char*);
extern int irq(Ureg*);

/* uart */
extern void uartconsinit(void);

/* dma */
extern void dmaflush(int, void*, ulong);

/* main */
extern char *getconf(char *name);
extern void setconfenv(void);
extern void writeconf(void);

extern int isaconfig(char*, int, ISAConf*);
extern void links(void);

/* pcivirt */
extern int pcicfgrw8(int tbdf, int rno, int data, int read);
extern int pcicfgrw16(int tbdf, int rno, int data, int read);
extern int pcicfgrw32(int tbdf, int rno, int data, int read);
extern void pciintrenable(int tbdf, void (*f)(Ureg*, void*), void *a);
extern void pciintrdisable(int tbdf, void (*f)(Ureg*, void*), void *a);
/* soc*.c */
Dirtab*	addarchfile(char*, int, long(*)(Chan*,void*,long,vlong), long(*)(Chan*,void*,long,vlong));	/* devarch.c */
extern void socinit(void);	/* the board's late setup, after the devices (main.c) */
extern void socreset(int);	/* arm the board's own reset in ms, if it has one */
extern void socetheron(int);	/* etherdwmac: the board's (socvf.c) */
extern void socmmcon(int);	/* sddwmmc: the board's (socvf.c) */
extern void socpcieon(int);	/* pcivf: the board's (socvf.c) */
extern void socpcieperst(int, int);
extern void jhclkon(int, int);	/* the jh7110's clocks and resets: crg (Crgsys...), id (jh7110crg.c) */
extern int jhclkison(int, int);
extern u32int jhclkget(int, int);
extern void jhclkset(int, int, u32int, u32int);
extern int jhrstoff(int, int);
extern int jhrstisoff(int, int);
extern int jhrstison(int, int);
extern u32int jhrststatus(int, int);
extern uintptr jhcrgpa(int);
extern u32int jhcrgword(int, int);
extern void jhpininit(int, int, int);
typedef struct Dmachan Dmachan;	/* the jh7110's AXI DMA controller (dwaxidma.c) */
extern Dmachan* dmaalloc(int, ulong, ulong);
extern uchar* dmabuf(Dmachan*);
extern int dmacyclic(Dmachan*, uintptr, int, void (*)(void*, int), void*);
extern void dmastop(Dmachan*);
extern void dmafree(Dmachan*);
extern char* dmadump(Dmachan*, char*, char*);
extern int jhpinfree(int);	/* the jh7110 sys pin controller (jh7110pin.c) */
extern void jhpinout(int, int);
extern void jhpinpadin(int, int);
extern void jhpinin(int);
extern int jhpinget(int);
extern u32int jhpinreg(int);
extern int jhpinmux(int, int, int, int, int, int);
extern uintptr jhpinpa(void);
extern u32int jhpinword(int);
extern void jhpinintrinit(void);
extern void jhpinintron(void);
extern int jhpintrigger(int, int, int);
extern void jhpinmask(int, int);
extern uvlong jhpinpending(void);
extern void voutinit(void);	/* vout.c: *vout= in plan9.ini, from socinit */
extern void voutblank(int);	/* vout.c: the HDMI output off or on, for screen.c's blankscreen */
extern void addkprocinit(void (*)(void));	/* main.c's init0 calls them: the board's kprocs (vout.c, socvf.c) */
extern void i2cdwinit(char*, uvlong, ulong, int, int);	/* ../pc/i2cdw.c: DesignWare i2c, a bus of i2c(3) */

/* bootargs */
extern void bootargsinit(void);
extern uintptr dtbpa;
extern uintptr fbmempa, fbmemsize;	/* *fbmem= (mmu.c) */
int	dthart(int);
