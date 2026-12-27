#include "apetest.h"

/* what musl 1.2.6 corrects of APE's part: %a's rounding at a long double's last hex digit, fma's sign, catan near pi/2 */
CASE(musl126, "%a's rounding, fma's sign, catan")
{
	char buf[80], want[80];
	volatile long double one = 1.0L;
	volatile double tiny = DBL_MIN, big = 1e17;
	int p = (LDBL_MANT_DIG-1)/4;	/* 15 (x87), 28 (binary128): the last whole hex digit */
	int n;

	/* 1 + 3/4 of the last of n digits rounds up to 1 there (n < the digits there are) */
	n = (LDBL_MANT_DIG-1) % 4 == 0 ? p-1 : p;
#if defined(__i386__) || defined(__x86_64__)
	/* the x87 starts with 53 bits (the kernel's fldcw 0x232): all 64 for this check */
	unsigned short cw, cwext;

	__asm__ volatile("fnstcw %0" : "=m"(cw));
	cwext = cw | 0x300;
	__asm__ volatile("fldcw %0" : : "m"(cwext));
#endif
	snprintf(buf, sizeof buf, "%.*La", n, one + scalbnl(3.0L, -4*n-2));
#if defined(__i386__) || defined(__x86_64__)
	__asm__ volatile("fldcw %0" : : "m"(cw));
#endif
	snprintf(want, sizeof want, "0x1.%0*dp+0", n, 1);
	check("printf %La rounds at the last hex digit", strcmp(buf, want) == 0, "%s, want %s", buf, want);
	check("fma(-tiny, tiny, 0) is -0", fma(-tiny, tiny, 0.0) == 0 && signbit(fma(-tiny, tiny, 0.0)), NULL);
	check("catan(1e17) is pi/2", fabs(creal(catan(big)) - M_PI_2) < 1e-15, "%g", creal(catan(big)));
	check("catanf(1e10) is pi/2", fabsf(crealf(catanf(1e10f)) - (float)M_PI_2) < 1e-6f, "%g", (double)crealf(catanf(1e10f)));
}

CASE(stdio, "C99's printf, wide functions, stdio")
{
	char buf[128];
	wchar_t wb[32];
	int n;

	n = snprintf(buf, sizeof buf, "%Lf %a %zu %jd %hhd", 1.5L, 1.0, sizeof(int), (intmax_t)-3, (char)300);
	check("C99 printf (long double, %a, z, j, hh)", strcmp(buf, "1.500000 0x1p+0 4 -3 44") == 0 && n == (int)strlen(buf),
		"%s", buf);
	check("snprintf(NULL, 0) counts", snprintf(NULL, 0, "%d", 12345) == 5, NULL);
	check("strtold", strtold("2.5", NULL) == 2.5L, NULL);
	check("C99 math (float, long double)", sqrtf(16.0f) == 4.0f && fabsl(-2.0L) == 2.0L, NULL);
	{
		/* APE's sin, cos, tan (fdlibm's since 2026-12-02): Plan 9's gave
		 * cos(M_PI) 2 ulp off and sin(M_PI) -0; volatile: no folding */
		volatile double pi = M_PI, big = 1e22, q = M_PI/4;
		double c = cos(pi), s = sin(pi), sb = sin(big), t = tan(q);

		check("sin, cos, tan (double) correctly reduced",
			c == -0x1p+0 && s == 0x1.1a62633145c07p-53 && sb == -0x1.b453ab76bf397p-1 && t == 0x1.fffffffffffffp-1,
			"cos(pi) %a sin(pi) %a sin(1e22) %a tan(pi/4) %a", c, s, sb, t);
	}
	swprintf(wb, 32, L"%ls-%d", L"ab", 7);
	check("swprintf", wcscmp(wb, L"ab-7") == 0, NULL);

	/*
	 * setvbuf with no buffer and size 0: stdio picks one (it was a buffer of
	 * no bytes the writes ran past, into the block after it: free aborted)
	 */
	{
		FILE *f;
		char *p;
		int i;

		if((f = fopen("/tmp/apegnutest.vbuf", "w")) == NULL){
			check("setvbuf(NULL, 0)", 0, "fopen: %s", strerror(errno));
			return;
		}
		setvbuf(f, NULL, _IOLBF, 0);
		p = malloc(2);
		for(i = 0; i < 20; i++)
			fprintf(f, "a line longer than no buffer at all, number %d\n", i);
		free(p);
		fclose(f);
		f = fopen("/tmp/apegnutest.vbuf", "r");
		n = f != NULL ? (int)fread(buf, 1, sizeof buf, f) : -1;
		if(f != NULL)
			fclose(f);
		check("setvbuf(NULL, 0): a buffer of stdio's, the heap whole", n == sizeof buf && strncmp(buf, "a line longer", 13) == 0, "%d", n);
		remove("/tmp/apegnutest.vbuf");
	}
}

CASE(scanf, "what the scanf functions return")
{
	char w[20], c;
	float f;
	int i, j;

	check("a word is no number", sscanf("word", "%d", &i) == 0 && sscanf("word", "%f", &f) == 0 && sscanf("word", "%[0-9]", w) == 0, NULL);
	check("nothing is EOF", sscanf("", "%d", &i) == EOF && sscanf("  ", "%s", w) == EOF && sscanf("", "%c", &c) == EOF && sscanf("", "%[a]", w) == EOF, NULL);
	check("a number and a word", sscanf("5 word", "%d %d", &i, &j) == 1 && i == 5, NULL);
	check("a number and nothing", sscanf("5", "%d %d", &i, &j) == 1, NULL);
}

ATF_TP_ADD_TCS(tp)
{
	ATF_TP_ADD_TC(tp, musl126);
	ATF_TP_ADD_TC(tp, stdio);
	ATF_TP_ADD_TC(tp, scanf);
	return atf_no_error();
}
