#include "lib.h"
#include <sys/types.h>
#include <unistd.h>
#include <errno.h>
#include <grp.h>
#include <pwd.h>
#include <string.h>

/* 9space: the user's groups of /adm/users, its own first (it was EINVAL) */
int
getgroups(int n, gid_t *list)
{
	struct group *g;
	struct passwd *p;
	char user[64];
	gid_t own;
	int i, k;

	if(n < 0){
		errno = EINVAL;
		return -1;
	}
	own = getgid();
	k = 1;
	if(n > 0)
		list[0] = own;
	if((p = getpwuid(getuid())) != 0 && strlen(p->pw_name) < sizeof user){
		strcpy(user, p->pw_name);
		setgrent();
		while((g = getgrent()) != 0){
			if(g->gr_gid == own)
				continue;
			for(i = 0; g->gr_mem != 0 && g->gr_mem[i] != 0; i++)
				if(strcmp(g->gr_mem[i], user) == 0){
					if(n > 0 && k >= n){
						endgrent();
						errno = EINVAL;
						return -1;
					}
					if(n > 0)
						list[k] = g->gr_gid;
					k++;
					break;
				}
		}
		endgrent();
	}
	return k;
}
