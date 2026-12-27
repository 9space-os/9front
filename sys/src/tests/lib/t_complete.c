/* libcomplete (complete(2)) */
#include <u.h>
#include <libc.h>
#include <complete.h>
#include <atf.h>

static void
mk(char *name, ulong perm)
{
	int fd;

	fd = create(name, OREAD, perm);
	REQUIRE(fd >= 0, "%s: %r", name);
	close(fd);
}

static void
files(void)
{
	Completion *c;

	mk("d", DMDIR|0777);
	CHECK(complete("d", "a") == nil, "an empty directory");
	mk("d/alpha", 0666);
	mk("d/alphabet", 0666);
	mk("d/beta", 0666);
	mk("d/dir", DMDIR|0777);

	c = complete("d", "al");
	REQUIRE(c != nil, "complete: %r");
	CHECK(c->advance && !c->complete && c->nmatch == 2 && c->nfile == 2, "al: %d %d %d", c->advance, c->complete, c->nmatch);
	CHECK(strcmp(c->string, "pha") == 0, "al: '%s'", c->string);
	CHECK(strcmp(c->filename[0], "alpha") == 0 && strcmp(c->filename[1], "alphabet") == 0, "the names: %s %s", c->filename[0], c->filename[1]);
	freecompletion(c);
	c = complete("d", "alpha");
	CHECK(c != nil && !c->advance && !c->complete && c->nmatch == 2 && c->string[0] == 0, "alpha");
	freecompletion(c);
	c = complete("d", "b");
	CHECK(c != nil && c->advance && c->complete && strcmp(c->string, "eta ") == 0, "b: '%s'", c != nil ? c->string : "");
	freecompletion(c);
	c = complete("d", "beta");
	CHECK(c != nil && c->complete && strcmp(c->string, " ") == 0, "beta: '%s'", c != nil ? c->string : "");
	freecompletion(c);
	c = complete("d", "di");
	CHECK(c != nil && c->complete && strcmp(c->string, "r/") == 0, "di: '%s'", c != nil ? c->string : "");
	CHECK(c != nil && strcmp(c->filename[0], "dir/") == 0, "the directory's name");
	freecompletion(c);
	c = complete("d", "x");
	CHECK(c != nil && !c->advance && !c->complete && c->nmatch == 0 && c->nfile == 4, "x");
	freecompletion(c);
	c = complete("d", "");
	CHECK(c != nil && c->nmatch == 4, "nothing typed");
	freecompletion(c);
	CHECK(complete("d", "a/b") == nil, "a slash");
	CHECK(complete("/no/such/dir", "a") == nil, "a directory that is not there");
	freecompletion(nil);
}

static Atfcase cases[] = {
	{"files", "one, several and no match", files},
	{nil},
};

void
main(int argc, char **argv)
{
	atfmain(argc, argv, cases);
}
