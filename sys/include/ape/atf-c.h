/*
 * Automated Testing Framework (atf)
 *
 * Copyright (c) 2008 The NetBSD Foundation, Inc.
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE NETBSD FOUNDATION, INC. AND
 * CONTRIBUTORS ``AS IS'' AND ANY EXPRESS OR IMPLIED WARRANTIES,
 * INCLUDING, BUT NOT LIMITED TO, THE IMPLIED WARRANTIES OF
 * MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE ARE DISCLAIMED.
 * IN NO EVENT SHALL THE FOUNDATION OR CONTRIBUTORS BE LIABLE FOR ANY
 * DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE
 * GOODS OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS
 * INTERRUPTION) HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER
 * IN CONTRACT, STRICT LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR
 * OTHERWISE) ARISING IN ANY WAY OUT OF THE USE OF THIS SOFTWARE, EVEN
 * IF ADVISED OF THE POSSIBILITY OF SUCH DAMAGE.
 */

/*
 * 9space: atf-c(3)'s interface for APE's tests, over libatf (sys/src/ape/lib/atf)
 * with the protocol of atfrun(1).  The macros ATF_REQUIRE... and ATF_CHECK... are
 * NetBSD's (atf-c/macros.h); the rest is smaller: a case is one static struct.
 */
#ifndef _ATF_C_H
#define _ATF_C_H
#pragma lib "/$M/lib/ape/libatf.a"

#include <stdbool.h>
#include <stddef.h>
#include <string.h>
#include <sys/types.h>

#ifdef __cplusplus
extern "C" {
#endif

#define ATF_DEFS_ATTRIBUTE_UNUSED	__attribute__((__unused__))
#define ATF_DEFS_ATTRIBUTE_NORETURN	__attribute__((__noreturn__))
#define ATF_DEFS_ATTRIBUTE_FORMAT_PRINTF(a, b)	__attribute__((__format__(__printf__, a, b)))

typedef struct atf_tc atf_tc_t;
typedef struct atf_tp atf_tp_t;
typedef const char *atf_error_t;	/* the message, or NULL */

struct atf_tc {
	const char	*ident;
	void	(*head)(atf_tc_t *);
	void	(*body)(const atf_tc_t *);
	void	(*cleanup)(const atf_tc_t *);
	struct atf_var	*vars;		/* what the head sets */
	atf_tc_t	*next;
};

struct atf_tp {
	atf_tc_t	*first, **last;
};

#define atf_no_error()	((atf_error_t)NULL)
#define atf_is_error(e)	((e) != NULL)

int	atf_tp_main(int, char **, atf_error_t (*)(atf_tp_t *));
atf_error_t	atf_tp_add_tc(atf_tp_t *, atf_tc_t *);

/* a case's head */
atf_error_t	atf_tc_set_md_var(atf_tc_t *, const char *, const char *, ...) ATF_DEFS_ATTRIBUTE_FORMAT_PRINTF(3, 4);
const char	*atf_tc_get_ident(const atf_tc_t *);
const char	*atf_tc_get_md_var(const atf_tc_t *, const char *);
bool	atf_tc_has_md_var(const atf_tc_t *, const char *);

/* atfrun -v name=value */
bool	atf_tc_has_config_var(const atf_tc_t *, const char *);
const char	*atf_tc_get_config_var(const atf_tc_t *, const char *);
const char	*atf_tc_get_config_var_wd(const atf_tc_t *, const char *, const char *);
bool	atf_tc_get_config_var_as_bool(const atf_tc_t *, const char *);
bool	atf_tc_get_config_var_as_bool_wd(const atf_tc_t *, const char *, const bool);
long	atf_tc_get_config_var_as_long(const atf_tc_t *, const char *);
long	atf_tc_get_config_var_as_long_wd(const atf_tc_t *, const char *, const long);

/* a case's body */
void	atf_tc_fail(const char *, ...) ATF_DEFS_ATTRIBUTE_FORMAT_PRINTF(1, 2) ATF_DEFS_ATTRIBUTE_NORETURN;
void	atf_tc_fail_nonfatal(const char *, ...) ATF_DEFS_ATTRIBUTE_FORMAT_PRINTF(1, 2);
void	atf_tc_pass(void) ATF_DEFS_ATTRIBUTE_NORETURN;
void	atf_tc_skip(const char *, ...) ATF_DEFS_ATTRIBUTE_FORMAT_PRINTF(1, 2) ATF_DEFS_ATTRIBUTE_NORETURN;
void	atf_tc_require_prog(const char *);
void	atf_tc_expect_pass(void);
void	atf_tc_expect_fail(const char *, ...) ATF_DEFS_ATTRIBUTE_FORMAT_PRINTF(1, 2);
void	atf_tc_expect_exit(const int, const char *, ...) ATF_DEFS_ATTRIBUTE_FORMAT_PRINTF(2, 3);
void	atf_tc_expect_signal(const int, const char *, ...) ATF_DEFS_ATTRIBUTE_FORMAT_PRINTF(2, 3);
void	atf_tc_expect_death(const char *, ...) ATF_DEFS_ATTRIBUTE_FORMAT_PRINTF(1, 2);
void	atf_tc_expect_timeout(const char *, ...) ATF_DEFS_ATTRIBUTE_FORMAT_PRINTF(1, 2);

/* the macros' */
void	atf_tc_holds(void);
void	atf_tc_fail_check(const char *, const size_t, const char *, ...) ATF_DEFS_ATTRIBUTE_FORMAT_PRINTF(3, 4);
void	atf_tc_fail_requirement(const char *, const size_t, const char *, ...) ATF_DEFS_ATTRIBUTE_FORMAT_PRINTF(3, 4) ATF_DEFS_ATTRIBUTE_NORETURN;
void	atf_tc_check_errno(const char *, const size_t, const int, const char *, const bool);
void	atf_tc_require_errno(const char *, const size_t, const int, const char *, const bool);

void	atf_utils_cat_file(const char *, const char *);
bool	atf_utils_compare_file(const char *, const char *);
void	atf_utils_copy_file(const char *, const char *);
void	atf_utils_create_file(const char *, const char *, ...) ATF_DEFS_ATTRIBUTE_FORMAT_PRINTF(2, 3);
bool	atf_utils_file_exists(const char *);
pid_t	atf_utils_fork(void);
void	atf_utils_free_charpp(char **);
bool	atf_utils_grep_file(const char *, const char *, ...) ATF_DEFS_ATTRIBUTE_FORMAT_PRINTF(1, 3);
bool	atf_utils_grep_string(const char *, const char *, ...) ATF_DEFS_ATTRIBUTE_FORMAT_PRINTF(1, 3);
char	*atf_utils_readline(int);
void	atf_utils_redirect(const int, const char *);
void	atf_utils_wait(const pid_t, const int, const char *, const char *);

#ifdef __cplusplus
}
#endif

#define ATF_TC_NAME(tc)	(atfu_ ## tc ## _tc)
#define ATF_TC_HEAD_NAME(tc)	(atfu_ ## tc ## _head)
#define ATF_TC_BODY_NAME(tc)	(atfu_ ## tc ## _body)
#define ATF_TC_CLEANUP_NAME(tc)	(atfu_ ## tc ## _cleanup)

#define ATF_TC_WITHOUT_HEAD(tc) \
    static void atfu_ ## tc ## _body(const atf_tc_t *); \
    static atf_tc_t atfu_ ## tc ## _tc = { #tc, NULL, atfu_ ## tc ## _body, NULL, NULL, NULL }

#define ATF_TC(tc) \
    static void atfu_ ## tc ## _head(atf_tc_t *); \
    static void atfu_ ## tc ## _body(const atf_tc_t *); \
    static atf_tc_t atfu_ ## tc ## _tc = { #tc, atfu_ ## tc ## _head, atfu_ ## tc ## _body, NULL, NULL, NULL }

#define ATF_TC_WITH_CLEANUP(tc) \
    static void atfu_ ## tc ## _head(atf_tc_t *); \
    static void atfu_ ## tc ## _body(const atf_tc_t *); \
    static void atfu_ ## tc ## _cleanup(const atf_tc_t *); \
    static atf_tc_t atfu_ ## tc ## _tc = { #tc, atfu_ ## tc ## _head, atfu_ ## tc ## _body, atfu_ ## tc ## _cleanup, NULL, NULL }

#define ATF_TC_HEAD(tc, tcptr) \
    static void atfu_ ## tc ## _head(atf_tc_t *tcptr ATF_DEFS_ATTRIBUTE_UNUSED)

#define ATF_TC_BODY(tc, tcptr) \
    static void atfu_ ## tc ## _body(const atf_tc_t *tcptr ATF_DEFS_ATTRIBUTE_UNUSED)

#define ATF_TC_CLEANUP(tc, tcptr) \
    static void atfu_ ## tc ## _cleanup(const atf_tc_t *tcptr ATF_DEFS_ATTRIBUTE_UNUSED)

#define ATF_TP_ADD_TCS(tps) \
    static atf_error_t atfu_tp_add_tcs(atf_tp_t *); \
    int main(int argc, char **argv) \
    { \
        return atf_tp_main(argc, argv, atfu_tp_add_tcs); \
    } \
    static atf_error_t atfu_tp_add_tcs(atf_tp_t *tps)

#define ATF_TP_ADD_TC(tp, tc) \
    do { \
        atf_error_t atfu_err = atf_tp_add_tc(tp, &atfu_ ## tc ## _tc); \
        if (atf_is_error(atfu_err)) \
            return atfu_err; \
    } while (0)

#define ATF_REQUIRE_MSG(x, fmt, ...) \
    do { \
        if (x) atf_tc_holds(); else \
            atf_tc_fail_requirement(__FILE__, __LINE__, fmt, ##__VA_ARGS__); \
    } while(0)

#define ATF_CHECK_MSG(x, fmt, ...) \
    do { \
        if (x) atf_tc_holds(); else \
            atf_tc_fail_check(__FILE__, __LINE__, fmt, ##__VA_ARGS__); \
    } while(0)

#define ATF_REQUIRE(x) \
    do { \
        if (x) atf_tc_holds(); else \
            atf_tc_fail_requirement(__FILE__, __LINE__, "%s", #x " not met"); \
    } while(0)

#define ATF_CHECK(x) \
    do { \
        if (x) atf_tc_holds(); else \
            atf_tc_fail_check(__FILE__, __LINE__, "%s", #x " not met"); \
    } while(0)

#define ATF_REQUIRE_EQ(x, y) \
    ATF_REQUIRE_MSG((x) == (y), "%s != %s", #x, #y)

#define ATF_CHECK_EQ(x, y) \
    ATF_CHECK_MSG((x) == (y), "%s != %s", #x, #y)

#define ATF_REQUIRE_EQ_MSG(x, y, fmt, ...) \
    ATF_REQUIRE_MSG((x) == (y), "%s != %s: " fmt, #x, #y, ##__VA_ARGS__)

#define ATF_CHECK_EQ_MSG(x, y, fmt, ...) \
    ATF_CHECK_MSG((x) == (y), "%s != %s: " fmt, #x, #y, ##__VA_ARGS__)

#define ATF_REQUIRE_STREQ(x, y) \
    ATF_REQUIRE_MSG(strcmp(x, y) == 0, "%s != %s (%s != %s)", #x, #y, x, y)

#define ATF_CHECK_STREQ(x, y) \
    ATF_CHECK_MSG(strcmp(x, y) == 0, "%s != %s (%s != %s)", #x, #y, x, y)

#define ATF_REQUIRE_STREQ_MSG(x, y, fmt, ...) \
    ATF_REQUIRE_MSG(strcmp(x, y) == 0, "%s != %s (%s != %s): " fmt, \
                    #x, #y, x, y, ##__VA_ARGS__)

#define ATF_CHECK_STREQ_MSG(x, y, fmt, ...) \
    ATF_CHECK_MSG(strcmp(x, y) == 0, "%s != %s (%s != %s): " fmt, \
                    #x, #y, x, y, ##__VA_ARGS__)

#define ATF_REQUIRE_MATCH(regexp, string) \
    ATF_REQUIRE_MSG(atf_utils_grep_string("%s", string, regexp), \
                    "'%s' not matched in '%s'", regexp, string)

#define ATF_CHECK_MATCH(regexp, string) \
    ATF_CHECK_MSG(atf_utils_grep_string("%s", string, regexp), \
                  "'%s' not matched in '%s'", regexp, string)

#define ATF_REQUIRE_MATCH_MSG(regexp, string, fmt, ...) \
    ATF_REQUIRE_MSG(atf_utils_grep_string("%s", string, regexp), \
                    "'%s' not matched in '%s': " fmt, regexp, string, \
                    ##__VA_ARGS__)

#define ATF_CHECK_MATCH_MSG(regexp, string, fmt, ...) \
    ATF_CHECK_MSG(atf_utils_grep_string("%s", string, regexp), \
                  "'%s' not matched in '%s': " fmt, regexp, string, \
                  ##__VA_ARGS__)

#define ATF_CHECK_ERRNO(exp_errno, bool_expr) \
    atf_tc_check_errno(__FILE__, __LINE__, exp_errno, #bool_expr, bool_expr)

#define ATF_REQUIRE_ERRNO(exp_errno, bool_expr) \
    atf_tc_require_errno(__FILE__, __LINE__, exp_errno, #bool_expr, bool_expr)

#endif
