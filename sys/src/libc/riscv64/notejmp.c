#include <u.h>
#include <libc.h>
#include <ureg.h>

void
notejmp(void *vr, jmp_buf j, int ret)
{
	struct Ureg *r = vr;

	if(ret == 0)
		ret = 1;
	r->pc = j[JMPBUFPC];
	r->sp = j[JMPBUFSP];
#ifdef __GNUC__
	/*
	 * GCC port: the psABI's result is in a0 (r10; r8, kencc's, is s0), and
	 * the callee-saved registers setjmp saved (jmp_buf in
	 * riscv64/include/u.h): s0, s1, s2-s11; fs0-fs11 are not in the Ureg
	 */
	r->r10 = ret;
	r->r8 = j[2];
	r->r9 = j[3];
	memmove(&r->r18, &j[4], 10*sizeof(uintptr));
#else
	r->ret = ret;
#endif
	noted(NCONT);
}
