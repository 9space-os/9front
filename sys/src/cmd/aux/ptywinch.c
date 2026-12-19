/*
 * 9space: ptywinch n pgrp — the size of ptyfs(4)'s pty n for native
 * programs, as vt(1) gives it.  Reads pwinchn ("gen rows cols xpixels
 * ypixels winchon") at once and at each change of the size and puts WINCH
 * (the generation, from 1), LINES, COLS, XPIXELS and YPIXELS in /env, the
 * environment group it was started in, the terminal's; when a program
 * wrote winchon to the pty's consctl (ssh(1) does), it posts interrupt to
 * the note group pgrp, as vt(1) does.  It ends with the master (end of
 * file).  Started by APE's TIOCSCTTY and by term(1) for the program in
 * their pty; its own note group and no files of the caller's.  It returns
 * once the size is in /env (the program started next finds it there) and
 * goes on in the background.
 */
#include <u.h>
#include <libc.h>

static void
putenvint(char *name, long v)
{
	char buf[24];

	snprint(buf, sizeof buf, "%ld", v);
	putenv(name, buf);
}

static void
usage(void)
{
	fprint(2, "usage: aux/ptywinch n pgrp\n");
	exits("usage");
}

void
main(int argc, char **argv)
{
	char path[64], buf[128], *s;
	long v[6];
	int fd, k, i, pgrp, first;

	if(argc != 3)
		usage();
	pgrp = atoi(argv[2]);
	rfork(RFNOTEG|RFCFDG);
	snprint(path, sizeof path, "/dev/pwinch%d", atoi(argv[1]));
	if((fd = open(path, OREAD)) < 0)
		exits("pwinch");
	for(first = 1; (k = read(fd, buf, sizeof buf - 1)) > 0; first = 0){
		buf[k] = 0;
		s = buf;
		for(i = 0; i < 6; i++)
			v[i] = strtol(s, &s, 10);
		putenvint("XPIXELS", v[3]);
		putenvint("YPIXELS", v[4]);
		putenvint("LINES", v[1]);
		putenvint("COLS", v[2]);
		/* from 1, as vt(1): ssh(1) takes the size only when it differs from 0 */
		putenvint("WINCH", v[0] + 1);
		if(v[5] && v[0] > 0 && pgrp > 0){
			snprint(path, sizeof path, "/proc/%d/notepg", pgrp);
			if((k = open(path, OWRITE)) >= 0){
				write(k, "interrupt", 9);
				close(k);
			}
		}
		if(first)
			switch(rfork(RFPROC|RFNOWAIT)){
			case -1:
				break;
			case 0:
				continue;
			default:
				exits(nil);
			}
	}
	exits(nil);
}
