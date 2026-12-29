/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* compat/wordexp.h - the shell's words for a program: ~, $NAME, quotes, * and ?
 *
 * iOS has the header but refuses the functions, as they start a shell. This
 * needs none, so it has no $(command) and no $((sum)): both are WRDE_CMDSUB
 * and WRDE_SYNTAX errors. ${NAME} is there, without ${NAME:-word}; ~ is there,
 * without ~user. */

#ifndef LIBREIOS_WORDEXP_H
#define LIBREIOS_WORDEXP_H

#include <glob.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	size_t we_wordc;
	char **we_wordv;
	size_t we_offs;
} li_wordexp_t;

#define wordexp_t li_wordexp_t
#define wordexp li_wordexp
#define wordfree li_wordfree

#define WRDE_APPEND 0x1
#define WRDE_DOOFFS 0x2
#define WRDE_NOCMD 0x4
#define WRDE_REUSE 0x8
#define WRDE_SHOWERR 0x10
#define WRDE_UNDEF 0x20

#define WRDE_BADCHAR 1
#define WRDE_BADVAL 2
#define WRDE_CMDSUB 3
#define WRDE_NOSPACE 4
#define WRDE_NOSYS 5
#define WRDE_SYNTAX 6

/* the word that is being read, as a pattern of glob(): what was quoted has a
 * backslash there */
typedef struct {
	char *text;
	char *pattern;
	size_t n_text;
	size_t n_pattern;
	int begun;
	int has_glob;
} li_word_t;

__attribute__((unused)) static void
li_wordfree(li_wordexp_t *we)
{
	size_t i;

	if (we->we_wordv != NULL)
		for (i = 0; i < we->we_wordc; i++)
			free(we->we_wordv[we->we_offs + i]);
	free(we->we_wordv);
	we->we_wordv = NULL;
	we->we_wordc = 0;
}

static int
li_word_char(
	li_word_t	*word,
	char		 c,
	int		 quoted
)
{
	char *text = realloc(word->text, word->n_text + 2);
	char *pattern;

	if (text == NULL)
		return WRDE_NOSPACE;
	word->text = text;
	pattern = realloc(word->pattern, word->n_pattern + 3);
	if (pattern == NULL)
		return WRDE_NOSPACE;
	word->pattern = pattern;
	if (strchr("*?[", c) != NULL && !quoted)
		word->has_glob = 1;
	if (strchr("*?[]\\", c) != NULL && quoted)
		pattern[word->n_pattern++] = '\\';
	text[word->n_text++] = c;
	pattern[word->n_pattern++] = c;
	text[word->n_text] = pattern[word->n_pattern] = '\0';
	word->begun = 1;
	return 0;
}

static int
li_word_add(
	li_wordexp_t	*we,
	const char	*text
)
{
	char *copy = strdup(text);
	char **words = realloc(we->we_wordv, (we->we_offs + we->we_wordc + 2) * sizeof *words);

	if (words != NULL)
		we->we_wordv = words;
	if (copy == NULL || words == NULL) {
		free(copy);
		return WRDE_NOSPACE;
	}
	words[we->we_offs + we->we_wordc++] = copy;
	words[we->we_offs + we->we_wordc] = NULL;
	return 0;
}

static int
li_word_end(
	li_wordexp_t	*we,
	li_word_t	*word
)
{
	glob_t found;
	size_t i;
	int status = 0;

	if (word->begun && word->has_glob && glob(word->pattern, 0, NULL, &found) == 0) {
		for (i = 0; i < found.gl_pathc && status == 0; i++)
			status = li_word_add(we, found.gl_pathv[i]);
		globfree(&found);
	} else if (word->begun) {
		status = li_word_add(we, word->text != NULL ? word->text : "");
	}
	free(word->text);
	free(word->pattern);
	memset(word, 0, sizeof *word);
	return status;
}

/* @at is after the $; returns what is after the name */
static const char *
li_word_variable(
	li_wordexp_t	*we,
	li_word_t	*word,
	const char	*at,
	int		 flags,
	int		 quoted,
	int		*status
)
{
	const char *start = at, *end, *value;
	int braces = *at == '{';
	char *name;

	if (*at == '(') {
		*status = at[1] == '(' ? WRDE_SYNTAX : WRDE_CMDSUB;
		return at;
	}
	if (braces)
		start++;
	for (end = start; (*end >= 'a' && *end <= 'z') || (*end >= 'A' && *end <= 'Z') || *end == '_' ||
	    (end > start && *end >= '0' && *end <= '9'); end++)
		;
	if (end == start && !braces) {
		*status = li_word_char(word, '$', 1);
		return at;
	}
	if (end == start || (braces && *end != '}')) {
		*status = WRDE_SYNTAX;
		return at;
	}
	name = strndup(start, end - start);
	if (name == NULL) {
		*status = WRDE_NOSPACE;
		return at;
	}
	value = getenv(name);
	free(name);
	if (value == NULL && (flags & WRDE_UNDEF))
		*status = WRDE_BADVAL;
	for (; value != NULL && *value != '\0' && *status == 0; value++) {
		if (!quoted && strchr(" \t\n", *value) != NULL)
			*status = li_word_end(we, word);
		else
			*status = li_word_char(word, *value, quoted);
	}
	return braces ? end + 1 : end;
}

__attribute__((unused)) static int
li_wordexp(
	const char	*words,
	li_wordexp_t	*we,
	int		 flags
)
{
	li_wordexp_t all;
	li_word_t word;
	const char *at = words;
	const char *home;
	char quote = '\0';
	int status = 0;
	size_t i;

	if (flags & WRDE_REUSE)
		li_wordfree(we);
	memset(&all, 0, sizeof all);
	memset(&word, 0, sizeof word);
	all.we_offs = (flags & WRDE_DOOFFS) ? we->we_offs : 0;
	all.we_wordv = calloc(all.we_offs + 1, sizeof *all.we_wordv);
	if (all.we_wordv == NULL)
		return WRDE_NOSPACE;
	while (*at != '\0' && status == 0) {
		char c = *at++;

		if (quote == '\'') {
			if (c == '\'')
				quote = '\0';
			else
				status = li_word_char(&word, c, 1);
		} else if (c == '`') {
			status = WRDE_CMDSUB;
		} else if (c == '$') {
			at = li_word_variable(&all, &word, at, flags, quote != '\0', &status);
		} else if (c == '\\' && *at == '\n') {
			at++;
		} else if (c == '\\' && *at != '\0' && (quote == '\0' || strchr("$`\"\\", *at) != NULL)) {
			status = li_word_char(&word, *at++, 1);
		} else if (c == '"') {
			quote = quote == '\0' ? '"' : '\0';
			word.begun = 1;
		} else if (quote != '\0') {
			status = li_word_char(&word, c, 1);
		} else if (c == '\'') {
			quote = c;
			word.begun = 1;
		} else if (c == ' ' || c == '\t') {
			status = li_word_end(&all, &word);
		} else if (strchr("\n|&;<>(){}", c) != NULL) {
			status = WRDE_BADCHAR;
		} else if (c == '~' && !word.begun && strchr("/ \t", *at) != NULL && (home = getenv("HOME")) != NULL) {
			while (*home != '\0' && status == 0)
				status = li_word_char(&word, *home++, 1);
		} else {
			status = li_word_char(&word, c, 0);
		}
	}
	if (status == 0 && quote != '\0')
		status = WRDE_SYNTAX;
	if (status == 0)
		status = li_word_end(&all, &word);
	free(word.text);
	free(word.pattern);
	if (status == 0 && (flags & WRDE_APPEND)) {
		for (i = 0; i < all.we_wordc && status == 0; i++)
			status = li_word_add(we, all.we_wordv[all.we_offs + i]);
		li_wordfree(&all);
	} else if (status == 0) {
		*we = all;
	} else {
		li_wordfree(&all);
		/* a caller frees it after an error too */
		if (!(flags & WRDE_APPEND))
			memset(we, 0, sizeof *we);
	}
	return status;
}

#endif /* LIBREIOS_WORDEXP_H */
