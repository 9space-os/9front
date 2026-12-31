/*
 * SPDX-License-Identifier: MIT
 *
 * uipeek x,y...: the screen's pixels as x,y rrggbb, read through draw(3)
 * uipeek -n x0,y0,x1,y1 rrggbb: how many pixels of the rectangle are that colour
 * uipeek -s ...: either from /mnt/wsys/screen, the screen as wsys composed it (on
 * the GPU the draw(3) screen lacks the pixels of GPU windows)
 * (typing: aux/kbdtype, kbdtype(8))
 */
#include <u.h>
#include <libc.h>
#include <draw.h>

static int	snap = -1;	/* /mnt/wsys/screen, its rectangle and bytes a pixel */
static Rectangle	snapr;
static int	snapbpp;

static void
opensnap(void)
{
	char h[5*12+1], *f[5];

	if((snap = open("/mnt/wsys/screen", OREAD)) < 0)
		sysfatal("/mnt/wsys/screen: %r");
	if(readn(snap, h, 5*12) != 5*12)
		sysfatal("/mnt/wsys/screen: no header");
	h[5*12] = 0;
	if(tokenize(h, f, 5) != 5)
		sysfatal("/mnt/wsys/screen: not an image");
	snapr = Rect(atoi(f[1]), atoi(f[2]), atoi(f[3]), atoi(f[4]));
	snapbpp = strcmp(f[0], "r8g8b8") == 0 ? 3 : strcmp(f[0], "r5g6b5") == 0 ? 2 : 4;
}

/* r's pixels of the screen, as unloadimage */
static int
peek(Image *s, Rectangle r, uchar *buf, int len)
{
	int y, n;

	if(snap < 0)
		return unloadimage(s, r, buf, len);
	n = Dx(r)*snapbpp;
	for(y = r.min.y; y < r.max.y; y++, buf += n)
		if(seek(snap, 5*12 + ((vlong)(y-snapr.min.y)*Dx(snapr) + r.min.x-snapr.min.x)*snapbpp, 0) < 0
		|| readn(snap, buf, n) != n)
			return -1;
	return Dy(r)*n;
}

void
main(int argc, char **argv)
{
	Display *d;
	Image *s;
	uchar px[4];
	ulong v;
	int i, x, y, depth;
	char *p;

	if(argc > 1 && strcmp(argv[1], "-s") == 0){
		opensnap();
		s = nil;
		depth = 8*snapbpp;
		argc--;
		argv++;
	}else{
		if((d = initdisplay(nil, nil, nil)) == nil)
			sysfatal("initdisplay: %r");
		s = d->image;
		depth = s->depth;
	}
	if(argc == 4 && strcmp(argv[1], "-n") == 0){
		Rectangle r;
		uchar *buf;
		ulong want, n, bpp;
		int len;

		r.min.x = strtol(argv[2], &p, 10);
		r.min.y = strtol(p+1, &p, 10);
		r.max.x = strtol(p+1, &p, 10);
		r.max.y = strtol(p+1, &p, 10);
		want = strtoul(argv[3], nil, 16);
		bpp = depth/8;
		len = Dx(r)*Dy(r)*bpp;
		if((buf = malloc(len)) == nil || peek(s, r, buf, len) != len)
			sysfatal("unloadimage: %r");
		n = 0;
		for(i = 0; i < Dx(r)*Dy(r); i++){
			if(bpp == 2){
				v = buf[2*i] | buf[2*i+1]<<8;
				v = ((v>>11&31)<<3)<<16 | ((v>>5&63)<<2)<<8 | (v&31)<<3;
			}else
				v = buf[bpp*i+2]<<16 | buf[bpp*i+1]<<8 | buf[bpp*i];
			if(v == want)
				n++;
		}
		print("%lud\n", n);
		exits(nil);
	}
	for(i = 1; i < argc; i++){
		x = strtol(argv[i], &p, 10);
		y = strtol(p+1, nil, 10);
		if(peek(s, Rect(x, y, x+1, y+1), px, sizeof px) != depth/8)
			sysfatal("unloadimage: %r");
		if(depth == 16){
			v = px[0] | px[1]<<8;
			v = ((v>>11&31)<<3)<<16 | ((v>>5&63)<<2)<<8 | (v&31)<<3;
		}else
			v = px[2]<<16 | px[1]<<8 | px[0];
		print("%d,%d %06lux\n", x, y, v);
	}
	exits(nil);
}
