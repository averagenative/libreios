/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* ui.h - the part of the loop test that calls UIKit */

#ifndef LOOPTEST_UI_H
#define LOOPTEST_UI_H

#include <glib.h>

/* where UIKit's side calls a function from */
typedef enum {
	UI_FROM_MAIN_QUEUE,
	UI_FROM_TIMER,
	UI_FROM_DISPLAY_LINK,
	UI_FROM_BLOCK,
	UI_FROM_LAYOUT,
	UI_N_FROM
} UiFrom;

typedef void (*UiFunc)(gpointer data);

const gchar *ui_from_name(UiFrom from);

/* A window with a long list, and @log for what happens to the app. */
void ui_start(void (*log)(const gchar *line));

/* Call @func from @from, after @delay milliseconds, from outside of GLib. */
void ui_call(
	UiFrom		from,
	guint		delay,
	UiFunc		func,
	gpointer	data
);

/* Hold the main thread in a run loop inside of a callback. */
void ui_run_loop(guint milliseconds);

/* @done runs when UIKit says that it is finished. */
void ui_sheet(
	gboolean	show,
	UiFunc		done,
	gpointer	data
);

/* Log the gaps of a 10 ms timer of UIKit's own, to compare. */
void ui_log_gaps(void);

/* Stop the run loop, as UIKit does when a scroll begins, but with none. */
void ui_stop_run_loop(gpointer data);

void ui_rotate(gboolean landscape);

/* the state of the app and the size of its window */
gchar *ui_state(void);

/* the pools of autoreleased objects: how many of @n are still there */
void ui_autorelease(guint n);
gint ui_autoreleased(void);

#endif /* LOOPTEST_UI_H */
