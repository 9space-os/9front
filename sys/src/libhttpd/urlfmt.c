#include <u.h>
#include <libc.h>
#include <bin.h>
#include <httpd.h>

int
hurlfmt(Fmt *f)
{
	char buf[HMaxWord*2];
	char *s;
	int c, t;

	s = va_arg(f->args, char*);
	for(t = 0; t < sizeof(buf) - 8; ){
		c = *s++ & 0xff;
		if(c == 0)
			break;
		/* the bytes of the utf; what would end the url in html too */
		if(c <= ' ' || c >= 0x7f || strchr("%\"<>", c) != nil)
			t += snprint(&buf[t], sizeof(buf)-t, "%%%2.2x", c);
		else
			buf[t++] = c;
	}
	buf[t] = 0;
	return fmtstrcpy(f, buf);
}
