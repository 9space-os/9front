/* what the tests of this directory run by exec, by option */
#include "apetest.h"

int
main(int argc, char **argv)
{
	/* t_fd: is fd argv[2] open? */
	if(argc == 3 && strcmp(argv[1], "-fd") == 0)
		return fcntl(atoi(argv[2]), F_GETFL) < 0;
	/* t_socket: a server on the listener it got */
	if(argc == 3 && strcmp(argv[1], "-accept") == 0){
		int c;

		if((c = accept(atoi(argv[2]), NULL, NULL)) < 0)
			return 1;
		write(c, "hello", 5);
		return 0;
	}
	/* t_shm: the object, mapped again after exec */
	if(argc == 2 && strcmp(argv[1], "-shm") == 0){
		char *p;
		int fd;

		fd = shm_open("/apegnutest.inherit", O_RDWR, 0);
		p = fd >= 0 ? mmap(NULL, 4096, PROT_READ|PROT_WRITE, MAP_SHARED, fd, 0) : MAP_FAILED;
		if(p == MAP_FAILED || strcmp(p, "inherited") != 0)
			return 1;
		strcpy(p, "child");
		return 0;
	}
	/* t_ansi: the arguments as given */
	if(argc == 4 && strcmp(argv[1], "-argv") == 0)
		return strcmp(argv[0], "h_ape") != 0 || strcmp(argv[2], "two words") != 0 || argv[3][0] != 0 || argv[4] != NULL;
	return 2;
}
