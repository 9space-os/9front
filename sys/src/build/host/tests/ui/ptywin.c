/*
 * ptywin: a pty of ptyfs (posix_openpt: APE's _getpty starts ptyfs when
 * there is none), then out. Run in a window of wsys by term.rc: ptyfs
 * outlives it and must not hold the window (no window left).
 */
#include <stdlib.h>
#include <stdio.h>
#include <fcntl.h>
#include <unistd.h>

int
main(void)
{
	int m;

	m = posix_openpt(O_RDWR|O_NOCTTY);
	if(m < 0){
		perror("posix_openpt");
		return 1;
	}
	printf("ptywin: %s\n", ptsname(m));
	return 0;
}
