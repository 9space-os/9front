/*
 * 9space: the users of /adm/users, one a call (users(6): id:name:leader:members).
 * Was /etc/passwd, which Plan 9 has not. The entry is getpwnam's, so both say the
 * same; without the file (gefs) the logged-in user alone, as there.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <pwd.h>

static FILE	*pwf;
static int	selfdone;

void
setpwent(void)
{
	if(pwf != NULL)
		rewind(pwf);
	selfdone = 0;
}

void
endpwent(void)
{
	if(pwf != NULL)
		fclose(pwf);
	pwf = NULL;
	selfdone = 0;
}

struct passwd*
getpwent(void)
{
	static char line[8192];
	struct passwd *pw;
	char *name, *e;
	int c;

	if(pwf == NULL && (pwf = fopen("/adm/users", "r")) == NULL){
		if(selfdone || (name = getlogin()) == NULL)
			return NULL;
		selfdone = 1;
		return getpwnam(name);
	}
	while(fgets(line, sizeof line, pwf) != NULL){
		if(strchr(line, '\n') == NULL)
			while((c = getc(pwf)) != EOF && c != '\n')
				;	/* a long member list */
		if(line[0] == '#' || (name = strchr(line, ':')) == NULL)
			continue;
		if((e = strchr(++name, ':')) == NULL)
			continue;
		*e = 0;
		if((pw = getpwnam(name)) != NULL)
			return pw;
	}
	return NULL;
}
