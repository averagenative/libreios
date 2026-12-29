/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* test-wordexp.c - shell/c/compat/wordexp.h against the one of macOS */

#include <glib.h>
#include <wordexp.h>

static int
mac(
	const char	 *words,
	char		***list
)
{
	wordexp_t we;
	int status;

	memset(&we, 0, sizeof we);
	status = wordexp(words, &we, WRDE_NOCMD);
	*list = status == 0 && we.we_wordc > 0 ? g_strdupv(we.we_wordv) : g_new0(char *, 1);
	if (status == 0)
		wordfree(&we);
	return status;
}

#undef WRDE_APPEND
#undef WRDE_DOOFFS
#undef WRDE_NOCMD
#undef WRDE_REUSE
#undef WRDE_SHOWERR
#undef WRDE_UNDEF
#undef WRDE_BADCHAR
#undef WRDE_BADVAL
#undef WRDE_CMDSUB
#undef WRDE_NOSPACE
#undef WRDE_NOSYS
#undef WRDE_SYNTAX
#include "../shell/c/compat/wordexp.h"

static void
test_same(void)
{
	static const char *const cases[] = { "", "a", "a b  c", "~", "~/x", "a~", "~/'x y'", "'~/x'", "\"~\"", "\\~/x",
		"$HOME/x", "${HOME}x", "\"$HOME\"", "'$HOME'", "\\$HOME", "$LI_EMPTY", "\"$LI_EMPTY\"", "$LI_NONE", "$LI_WORDS",
		"\"$LI_WORDS\"", "x$LI_WORDS.y", "a\\ b", "'a'\"b\"c", "\"a\\\"b\\n\"", "''", "\"\" x", "/etc/host?", "/etc/hos*",
		"'/etc/hos*'", "/etc/hos\\*", "/no/such*", "/etc/[h]osts", "a#b", "$(ls)", "`ls`", "a|b", "a;b", "(a",
		"\"a", "'a", "\303\244\303\266 \360\237\230\200" };
	guint i;

	for (i = 0; i < G_N_ELEMENTS(cases); i++) {
		wordexp_t we;
		char **expected;
		int status = mac(cases[i], &expected);
		int mine;

		memset(&we, 0, sizeof we);
		mine = wordexp(cases[i], &we, WRDE_NOCMD);
		g_test_message("%s: macOS %d, here %d", cases[i], status, mine);
		g_assert_cmpint(mine, ==, status);
		if (mine == 0) {
			g_assert_cmpuint(we.we_wordc, ==, g_strv_length(expected));
			g_assert_true(g_strv_equal((const char *const *)we.we_wordv, (const char *const *)expected));
		}
		wordfree(&we);
		g_strfreev(expected);
	}
}

static void
test_flags(void)
{
	wordexp_t we;

	memset(&we, 0, sizeof we);
	we.we_offs = 2;
	g_assert_cmpint(wordexp("a b", &we, WRDE_DOOFFS), ==, 0);
	g_assert_null(we.we_wordv[0]);
	g_assert_null(we.we_wordv[1]);
	g_assert_cmpstr(we.we_wordv[3], ==, "b");
	g_assert_cmpint(wordexp("c", &we, WRDE_DOOFFS | WRDE_APPEND), ==, 0);
	g_assert_cmpuint(we.we_wordc, ==, 3);
	g_assert_cmpstr(we.we_wordv[4], ==, "c");
	g_assert_cmpint(wordexp("$(x)", &we, WRDE_DOOFFS | WRDE_APPEND), ==, WRDE_CMDSUB);
	g_assert_cmpuint(we.we_wordc, ==, 3);
	g_assert_cmpint(wordexp("d", &we, WRDE_REUSE), ==, 0);
	g_assert_cmpuint(we.we_wordc, ==, 1);
	g_assert_cmpstr(we.we_wordv[0], ==, "d");
	wordfree(&we);
	/* macOS reads on after the end here, and answers now this, now that */
	g_assert_cmpint(wordexp("a$", &we, 0), ==, 0);
	g_assert_cmpstr(we.we_wordv[0], ==, "a$");
	wordfree(&we);
	g_assert_cmpint(wordexp("$LI_NONE", &we, WRDE_UNDEF), ==, WRDE_BADVAL);
	wordfree(&we);
}

int
main(
	int	argc,
	char	**argv
)
{
	g_test_init(&argc, &argv, NULL);
	g_setenv("LI_EMPTY", "", TRUE);
	g_setenv("LI_WORDS", "one two", TRUE);
	g_unsetenv("LI_NONE");
	g_test_add_func("/wordexp/same", test_same);
	g_test_add_func("/wordexp/flags", test_flags);
	return g_test_run();
}
