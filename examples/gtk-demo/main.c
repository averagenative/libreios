/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* main.c - a GTK program with one of each thing that a phone app needs. It
 * writes what happened to state.ini in its data directory, for the tests. */

#include <gtk/gtk.h>

static GKeyFile *state;

/* With GTK_DEMO_SCROLL=SECONDS the list scrolls by itself, and the program
 * prints how long the frames took. */
static struct {
	gint64	 end;
	gint64	 last;
	gint64	 start;
	GArray	*gaps;
	GArray	*work;
} timing;

static void
save_state(void)
{
	gchar *path = g_build_filename(g_get_user_data_dir(), "state.ini", NULL);
	GError *error = NULL;

	g_mkdir_with_parents(g_get_user_data_dir(), 0700);
	if (!g_key_file_save_to_file(state, path, &error)) {
		g_warning("cannot save the state: %s", error->message);
		g_clear_error(&error);
	}
	g_free(path);
}

static void
note(
	const gchar	*key,
	const gchar	*value
)
{
	g_key_file_set_string(state, "demo", key, value);
	save_state();
}

static void
count(const gchar *key)
{
	g_key_file_set_integer(state, "demo", key, g_key_file_get_integer(state, "demo", key, NULL) + 1);
	save_state();
}

static void
on_clicked(
	GtkButton	*button,
	gpointer	 user_data
)
{
	gchar *text;

	(void)user_data;
	count("clicks");
	text = g_strdup_printf("Clicked %d", g_key_file_get_integer(state, "demo", "clicks", NULL));
	gtk_button_set_label(button, text);
	g_free(text);
}

static void
on_changed(
	GtkEditable	*editable,
	gpointer	 user_data
)
{
	(void)user_data;
	note("text", gtk_editable_get_text(editable));
}

static void
on_buffer_changed(
	GtkTextBuffer	*buffer,
	gpointer	 user_data
)
{
	gchar *text;

	(void)user_data;
	g_object_get(buffer, "text", &text, NULL);
	note("lines", text);
	g_free(text);
}

static void
on_scrolled(
	GtkAdjustment	*adjustment,
	gpointer	 user_data
)
{
	gchar *value;

	(void)user_data;
	if (timing.gaps != NULL)
		return;
	value = g_strdup_printf("%d", (gint)gtk_adjustment_get_value(adjustment));
	note("scroll", value);
	g_free(value);
}

static gint
compare_times(
	gconstpointer	a,
	gconstpointer	b
)
{
	gint64 x = *(const gint64 *)a, y = *(const gint64 *)b;

	return (x > y) - (x < y);
}

static void
print_times(
	const gchar	*name,
	GArray		*times
)
{
	guint i, in_time = 0;

	if (times->len == 0)
		return;
	g_array_sort(times, compare_times);
	/* half a millisecond for the jitter of the clock */
	for (i = 0; i < times->len; i++)
		in_time += g_array_index(times, gint64, i) <= 17200;
	g_print("%s: %u frames, median %.1f ms, 95%% %.1f ms, 99%% %.1f ms, longest %.1f ms, in time %.1f%%\n",
		name, times->len,
		g_array_index(times, gint64, times->len / 2) / 1000.0,
		g_array_index(times, gint64, times->len * 95 / 100) / 1000.0,
		g_array_index(times, gint64, times->len * 99 / 100) / 1000.0,
		g_array_index(times, gint64, times->len - 1) / 1000.0,
		100.0 * in_time / times->len);
}

static void
on_before_paint(
	GdkFrameClock	*clock,
	gpointer	 user_data
)
{
	(void)clock;
	(void)user_data;
	timing.start = g_get_monotonic_time();
}

static void
on_after_paint(
	GdkFrameClock	*clock,
	gpointer	 user_data
)
{
	gint64 now = g_get_monotonic_time(), took = now - timing.start, gap = timing.start - timing.last;

	(void)clock;
	(void)user_data;
	if (timing.last != 0 && now < timing.end) {
		g_array_append_val(timing.work, took);
		g_array_append_val(timing.gaps, gap);
	}
	timing.last = timing.start;
}

static gboolean
scroll_step(
	GtkWidget	*scrolled,
	GdkFrameClock	*clock,
	gpointer	 user_data
)
{
	GtkAdjustment *adjustment = gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scrolled));

	(void)clock;
	(void)user_data;
	if (g_get_monotonic_time() >= timing.end) {
		g_print("renderer: %s\n", G_OBJECT_TYPE_NAME(gtk_native_get_renderer(gtk_widget_get_native(scrolled))));
		print_times("between frames", timing.gaps);
		print_times("work per frame", timing.work);
		g_print("scroll test: done\n");
		return G_SOURCE_REMOVE;
	}
	gtk_adjustment_set_value(adjustment, gtk_adjustment_get_value(adjustment) + 12);
	return G_SOURCE_CONTINUE;
}

static gboolean
start_scroll(gpointer scrolled)
{
	GdkFrameClock *clock = gtk_widget_get_frame_clock(scrolled);

	timing.gaps = g_array_new(FALSE, FALSE, sizeof(gint64));
	timing.work = g_array_new(FALSE, FALSE, sizeof(gint64));
	timing.end = g_get_monotonic_time() + g_ascii_strtoll(g_getenv("GTK_DEMO_SCROLL"), NULL, 10) * G_USEC_PER_SEC;
	g_signal_connect(clock, "before-paint", G_CALLBACK(on_before_paint), NULL);
	g_signal_connect(clock, "after-paint", G_CALLBACK(on_after_paint), NULL);
	gtk_widget_add_tick_callback(scrolled, scroll_step, NULL, NULL);
	return G_SOURCE_REMOVE;
}

static void
draw(
	GtkDrawingArea	*area,
	cairo_t		*cr,
	gint		 width,
	gint		 height,
	gpointer	 user_data
)
{
	(void)area;
	(void)user_data;
	cairo_set_source_rgb(cr, 0.20, 0.45, 0.85);
	cairo_paint(cr);
	cairo_set_source_rgb(cr, 1, 1, 1);
	cairo_set_line_width(cr, 1);
	cairo_move_to(cr, 0, 0);
	cairo_line_to(cr, width, height);
	cairo_move_to(cr, width, 0);
	cairo_line_to(cr, 0, height);
	cairo_stroke(cr);
}

static void
on_answer(
	GObject		*source,
	GAsyncResult	*result,
	gpointer	 user_data
)
{
	gint button = gtk_alert_dialog_choose_finish(GTK_ALERT_DIALOG(source), result, NULL);

	(void)user_data;
	note("dialog", button == 1 ? "yes" : "no");
}

static void
on_dialog(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 user_data
)
{
	const gchar *buttons[] = { "No", "Yes", NULL };
	GtkAlertDialog *dialog = gtk_alert_dialog_new("Is this a dialog?");

	(void)action;
	(void)parameter;
	gtk_alert_dialog_set_buttons(dialog, buttons);
	gtk_alert_dialog_set_cancel_button(dialog, 0);
	gtk_alert_dialog_choose(dialog, gtk_application_get_active_window(user_data), NULL, on_answer, NULL);
	g_object_unref(dialog);
}

static void
on_quit(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 user_data
)
{
	(void)action;
	(void)parameter;
	note("quit", "yes");
	g_application_quit(user_data);
}

static void
on_suspended(
	GObject		*window,
	GParamSpec	*pspec,
	gpointer	 user_data
)
{
	(void)pspec;
	(void)user_data;
	note("suspended", gtk_window_is_suspended(GTK_WINDOW(window)) ? "yes" : "no");
}

static void
on_activate(
	GtkApplication	*app,
	gpointer	 user_data
)
{
	GtkWidget *window = gtk_application_window_new(app);
	GtkWidget *header = gtk_header_bar_new();
	GtkWidget *menu_button = gtk_menu_button_new();
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
	GtkWidget *label = gtk_label_new("Hello \342\200\224 \331\205\330\261\330\255\330\250\330\247 \344\275\240\345\245\275 \360\237\230\200");
	GtkWidget *button = gtk_button_new_with_label("Click me");
	GtkWidget *entry = gtk_entry_new();
	GtkWidget *area = gtk_drawing_area_new();
	GtkWidget *text_scrolled = gtk_scrolled_window_new();
	GtkWidget *text_view = gtk_text_view_new();
	GtkWidget *scrolled = gtk_scrolled_window_new();
	GtkWidget *list = gtk_list_box_new();
	GMenu *menu = g_menu_new();
	gint i;

	(void)user_data;
	g_menu_append(menu, "Ask", "app.dialog");
	g_menu_append(menu, "Quit", "app.quit");
	gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(menu_button), "open-menu-symbolic");
	gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(menu_button), G_MENU_MODEL(menu));
	g_object_unref(menu);
	gtk_header_bar_pack_end(GTK_HEADER_BAR(header), menu_button);

	gtk_entry_set_placeholder_text(GTK_ENTRY(entry), "Type here");
	gtk_drawing_area_set_draw_func(GTK_DRAWING_AREA(area), draw, NULL, NULL);
	gtk_drawing_area_set_content_height(GTK_DRAWING_AREA(area), 60);
	gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(text_view), GTK_WRAP_WORD_CHAR);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(text_scrolled), text_view);
	gtk_scrolled_window_set_min_content_height(GTK_SCROLLED_WINDOW(text_scrolled), 70);
	for (i = 1; i <= 1000; i++) {
		gchar *text = g_strdup_printf("Row %d", i);

		gtk_list_box_append(GTK_LIST_BOX(list), gtk_label_new(text));
		g_free(text);
	}
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), list);
	gtk_widget_set_vexpand(scrolled, TRUE);

	gtk_widget_set_margin_top(box, 12);
	gtk_widget_set_margin_bottom(box, 12);
	gtk_widget_set_margin_start(box, 12);
	gtk_widget_set_margin_end(box, 12);
	gtk_box_append(GTK_BOX(box), label);
	gtk_box_append(GTK_BOX(box), button);
	gtk_box_append(GTK_BOX(box), entry);
	gtk_box_append(GTK_BOX(box), area);
	gtk_box_append(GTK_BOX(box), text_scrolled);
	gtk_box_append(GTK_BOX(box), scrolled);

	g_signal_connect(button, "clicked", G_CALLBACK(on_clicked), NULL);
	g_signal_connect(entry, "changed", G_CALLBACK(on_changed), NULL);
	g_signal_connect(gtk_text_view_get_buffer(GTK_TEXT_VIEW(text_view)), "changed",
		G_CALLBACK(on_buffer_changed), NULL);
	g_signal_connect(gtk_scrolled_window_get_vadjustment(GTK_SCROLLED_WINDOW(scrolled)), "value-changed",
		G_CALLBACK(on_scrolled), NULL);
	g_signal_connect(window, "notify::suspended", G_CALLBACK(on_suspended), NULL);

	gtk_window_set_title(GTK_WINDOW(window), "GTK demo");
	gtk_window_set_titlebar(GTK_WINDOW(window), header);
	gtk_window_set_child(GTK_WINDOW(window), box);
	gtk_window_present(GTK_WINDOW(window));
	note("window", "shown");
	if (g_getenv("GTK_DEMO_SCROLL") != NULL)
		g_timeout_add_seconds(2, start_scroll, scrolled);
}

int
main(
	int	 argc,
	char	*argv[]
)
{
	static const GActionEntry actions[] = {
		{ "dialog", on_dialog, NULL, NULL, NULL, { 0 } },
		{ "quit", on_quit, NULL, NULL, NULL, { 0 } }
	};
	GtkApplication *app;
	int status;

	state = g_key_file_new();
	app = gtk_application_new("org.libreios.gtkdemo", G_APPLICATION_DEFAULT_FLAGS);
	g_action_map_add_action_entries(G_ACTION_MAP(app), actions, G_N_ELEMENTS(actions), app);
	g_signal_connect(app, "activate", G_CALLBACK(on_activate), NULL);
	status = g_application_run(G_APPLICATION(app), argc, argv);
	g_object_unref(app);
	g_key_file_unref(state);
	return status;
}
