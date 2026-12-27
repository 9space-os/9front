/* atf_utils_...: files and children of a test (atf-c(3)) */
#include <errno.h>
#include <fcntl.h>
#include <regex.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <sys/stat.h>
#include <sys/wait.h>
#include <unistd.h>
#include <atf-c.h>

static const char Out[] = "atf_utils_fork_out.txt";
static const char Err[] = "atf_utils_fork_err.txt";

/* the file's bytes and a NUL, to be freed */
static char *
contents(const char *name, size_t *len)
{
	struct stat st;
	char *buf;
	size_t n, max;
	ssize_t m;
	int fd;

	fd = open(name, O_RDONLY);
	ATF_REQUIRE_MSG(fd >= 0, "%s: %s", name, strerror(errno));
	ATF_REQUIRE_MSG(fstat(fd, &st) == 0, "%s: %s", name, strerror(errno));
	max = st.st_size + 1024;
	buf = NULL;
	for (n = 0;; n += m) {
		if (buf == NULL || n == max) {
			max *= 2;
			buf = realloc(buf, max + 1);
			ATF_REQUIRE(buf != NULL);
		}
		m = read(fd, buf + n, max - n);
		ATF_REQUIRE_MSG(m >= 0, "read %s: %s", name, strerror(errno));
		if (m == 0)
			break;
	}
	close(fd);
	buf[n] = 0;
	*len = n;
	return buf;
}

static void
create(const char *name, const char *buf, size_t len, int mode)
{
	int fd;

	fd = open(name, O_WRONLY | O_CREAT | O_TRUNC, mode);
	ATF_REQUIRE_MSG(fd >= 0, "create %s: %s", name, strerror(errno));
	ATF_REQUIRE_MSG(len == 0 || write(fd, buf, len) == (ssize_t)len, "write %s: %s", name, strerror(errno));
	close(fd);
}

void
atf_utils_cat_file(const char *name, const char *prefix)
{
	char *buf, *p, *e;
	size_t len;

	buf = contents(name, &len);
	for (p = buf; *p != 0; p = e) {
		e = strchr(p, '\n');
		e = e != NULL ? e + 1 : p + strlen(p);
		printf("%s%.*s", prefix, (int)(e - p), p);
	}
	free(buf);
}

bool
atf_utils_compare_file(const char *name, const char *want)
{
	char *buf;
	size_t len;
	bool same;

	buf = contents(name, &len);
	same = len == strlen(want) && memcmp(buf, want, len) == 0;
	free(buf);
	return same;
}

void
atf_utils_copy_file(const char *from, const char *to)
{
	struct stat st;
	char *buf;
	size_t len;

	buf = contents(from, &len);
	create(to, buf, len, 0777);
	free(buf);
	ATF_REQUIRE_MSG(stat(from, &st) == 0, "%s: %s", from, strerror(errno));
	ATF_REQUIRE_MSG(chmod(to, st.st_mode & 0777) == 0, "chmod %s: %s", to, strerror(errno));
}

void
atf_utils_create_file(const char *name, const char *fmt, ...)
{
	va_list arg;
	char *s;
	int n;

	va_start(arg, fmt);
	n = vasprintf(&s, fmt, arg);
	va_end(arg);
	ATF_REQUIRE(n >= 0);
	create(name, s, n, 0644);
	free(s);
}

bool
atf_utils_file_exists(const char *path)
{
	if (access(path, F_OK) == 0)
		return true;
	if (errno != ENOENT)
		atf_tc_fail("%s: %s", path, strerror(errno));
	return false;
}

pid_t
atf_utils_fork(void)
{
	pid_t pid;

	pid = fork();
	if (pid < 0)
		atf_tc_fail("fork: %s", strerror(errno));
	if (pid == 0) {
		atf_utils_redirect(1, Out);
		atf_utils_redirect(2, Err);
	}
	return pid;
}

void
atf_utils_free_charpp(char **v)
{
	char **p;

	for (p = v; *p != NULL; p++)
		free(*p);
	free(v);
}

static bool
grep(const char *re, const char *str)
{
	regex_t r;
	int m;

	ATF_REQUIRE_MSG(regcomp(&r, re, REG_EXTENDED | REG_NOSUB) == 0, "bad expression: %s", re);
	m = regexec(&r, str, 0, NULL, 0);
	regfree(&r);
	ATF_REQUIRE_MSG(m == 0 || m == REG_NOMATCH, "regexec %s: %d", re, m);
	return m == 0;
}

/* any of the file's lines */
bool
atf_utils_grep_file(const char *fmt, const char *file, ...)
{
	va_list arg;
	char *buf, *re, *p, *e;
	size_t len;
	bool found;
	int n;

	va_start(arg, file);
	n = vasprintf(&re, fmt, arg);
	va_end(arg);
	ATF_REQUIRE(n >= 0);
	buf = contents(file, &len);
	found = false;
	for (p = buf; !found && p < buf + len; p = e) {
		e = strchr(p, '\n');
		if (e != NULL)
			*e++ = 0;
		else
			e = buf + len;
		found = grep(re, p);
	}
	free(buf);
	free(re);
	return found;
}

bool
atf_utils_grep_string(const char *fmt, const char *str, ...)
{
	va_list arg;
	char *re;
	bool found;
	int n;

	va_start(arg, str);
	n = vasprintf(&re, fmt, arg);
	va_end(arg);
	ATF_REQUIRE(n >= 0);
	found = grep(re, str);
	free(re);
	return found;
}

/* a line without its newline, NULL at the end */
char *
atf_utils_readline(int fd)
{
	char *buf, c;
	size_t len, max;
	ssize_t n;

	len = 0;
	max = 128;
	buf = malloc(max);
	ATF_REQUIRE(buf != NULL);
	while ((n = read(fd, &c, 1)) == 1 && c != '\n') {
		buf[len++] = c;
		if (len == max) {
			max *= 2;
			buf = realloc(buf, max);
			ATF_REQUIRE(buf != NULL);
		}
	}
	ATF_REQUIRE_MSG(n >= 0, "read: %s", strerror(errno));
	if (n == 0 && len == 0) {
		free(buf);
		return NULL;
	}
	buf[len] = 0;
	return buf;
}

/* in a child: it ends when this fails */
void
atf_utils_redirect(const int target, const char *name)
{
	int fd;

	if (target == 1)
		fflush(stdout);
	else if (target == 2)
		fflush(stderr);
	fd = open(name, O_WRONLY | O_CREAT | O_TRUNC, 0644);
	if (fd < 0 || (fd != target && dup2(fd, target) < 0)) {
		fprintf(stderr, "atf: %s: %s\n", name, strerror(errno));
		exit(1);
	}
	if (fd != target)
		close(fd);
}

static void
output(const char *file, const char *want)
{
	if (strncmp(want, "save:", 5) == 0 && want[5] != 0)
		atf_utils_copy_file(file, want + 5);
	else
		ATF_REQUIRE_MSG(atf_utils_compare_file(file, want), "%s is not: %s", file, want);
	ATF_REQUIRE(unlink(file) == 0);
}

void
atf_utils_wait(const pid_t pid, const int status, const char *out, const char *err)
{
	int st;

	ATF_REQUIRE_MSG(waitpid(pid, &st, 0) == pid, "waitpid: %s", strerror(errno));
	atf_utils_cat_file(Out, "subprocess stdout: ");
	atf_utils_cat_file(Err, "subprocess stderr: ");
	ATF_REQUIRE_MSG(WIFEXITED(st), "the child did not exit: status %#x", st);
	ATF_REQUIRE_MSG(WEXITSTATUS(st) == status, "the child's exit status is %d, not %d", WEXITSTATUS(st), status);
	output(Out, out);
	output(Err, err);
}
