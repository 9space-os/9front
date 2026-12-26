/*
 * 9space: the groups of /adm/users: every user of Plan 9 is a group too
 * (users(6)). Was /etc/group. The entry is getgrnam's.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <grp.h>

static FILE	*grf;
static int	selfdone;

void
setgrent(void)
{
	if(grf != NULL)
		rewind(grf);
	selfdone = 0;
}

void
endgrent(void)
{
	if(grf != NULL)
		fclose(grf);
	grf = NULL;
	selfdone = 0;
}

struct group*
getgrent(void)
{
	static char line[8192];
	struct group *gr;
	char *name, *e;
	int c;

	if(grf == NULL && (grf = fopen("/adm/users", "r")) == NULL){
		if(selfdone || (name = getlogin()) == NULL)
			return NULL;
		selfdone = 1;
		return getgrnam(name);
	}
	while(fgets(line, sizeof line, grf) != NULL){
		if(strchr(line, '\n') == NULL)
			while((c = getc(grf)) != EOF && c != '\n')
				;	/* a long member list */
		if(line[0] == '#' || (name = strchr(line, ':')) == NULL)
			continue;
		if((e = strchr(++name, ':')) == NULL)
			continue;
		*e = 0;
		if((gr = getgrnam(name)) != NULL)
			return gr;
	}
	return NULL;
}
