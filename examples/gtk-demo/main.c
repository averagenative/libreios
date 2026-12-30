/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* main.c - a GTK program with one of each thing that a phone app needs. It
 * writes what happened to state.ini in its data directory, for the tests. */

#include <cairo-pdf.h>
#include <glib/gi18n.h>
#include <string.h>
#include <time.h>

#include <gtk/gtk.h>
#ifdef HAVE_RECORD
#include <libreios-record.h>
#endif
#ifdef HAVE_KEY
#include <libreios-device-key.h>
#endif
#include <locale.h>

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

/* Whether GLib has the time zone of the phone */
static void
note_clock(void)
{
	GDateTime *now = g_date_time_new_now_local();
	time_t seconds = (time_t)g_date_time_to_unix(now);
	struct tm local;
	gchar *text;

	localtime_r(&seconds, &local);
	text = g_strdup_printf("%ld", (glong)(g_date_time_get_utc_offset(now) / G_TIME_SPAN_MINUTE));
	note("utc-minutes", text);
	g_free(text);
	note("zone", g_time_zone_get_identifier(g_date_time_get_timezone(now)));
	note("clock", g_date_time_get_utc_offset(now) / G_TIME_SPAN_SECOND == local.tm_gmtoff ?
		"of the phone" : "other");
	g_date_time_unref(now);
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
on_launched(
	GObject		*source,
	GAsyncResult	*result,
	gpointer	 user_data
)
{
	GError *error = NULL;

	if (gtk_uri_launcher_launch_finish(GTK_URI_LAUNCHER(source), result, &error))
		note(user_data, "opened");
	else
		note(user_data, error->message);
	g_clear_error(&error);
}

static void
on_link(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 user_data
)
{
	static const gchar *const names[][2] = {
		{ "web", "https://www.gtk.org/" },
		{ "unknown", "no-such-app:something" }
	};
	guint i;

	(void)action;
	(void)parameter;
	for (i = 0; i < G_N_ELEMENTS(names); i++) {
		GtkUriLauncher *launcher = gtk_uri_launcher_new(names[i][1]);

		gtk_uri_launcher_launch(launcher, gtk_application_get_active_window(user_data), NULL, on_launched, (gpointer)names[i][0]);
		g_object_unref(launcher);
	}
}

/* What the person set on the phone */
static void
on_setting(
	GtkSettings	*settings,
	GParamSpec	*pspec,
	gpointer	 user_data
)
{
	gint scheme, contrast, motion, dpi;

	(void)pspec;
	(void)user_data;
	g_object_get(settings, "gtk-interface-color-scheme", &scheme, "gtk-interface-contrast", &contrast,
		"gtk-interface-reduced-motion", &motion, "gtk-xft-dpi", &dpi, NULL);
	g_key_file_set_string(state, "demo", "scheme", scheme == GTK_INTERFACE_COLOR_SCHEME_DARK ? "dark" : "light");
	g_key_file_set_boolean(state, "demo", "more-contrast", contrast == GTK_INTERFACE_CONTRAST_MORE);
	g_key_file_set_boolean(state, "demo", "less-motion", motion == GTK_REDUCED_MOTION_REDUCE);
	g_key_file_set_integer(state, "demo", "text-percent", (gint)(dpi / 1024.0 / 96 * 100 + 0.5));
	save_state();
}

static gchar *
last_file_path(void)
{
	return g_build_filename(g_get_user_data_dir(), "last-file", NULL);
}

/* The next start of the program looks whether it can still read FILE */
static void
remember_file(GFile *file)
{
	gchar *path = last_file_path();
	gchar *uri = g_file_get_uri(file);

	g_file_set_contents(path, uri, -1, NULL);
	g_free(uri);
	g_free(path);
}

static void
note_last_file(void)
{
	gchar *path = last_file_path();
	gchar *uri;

	if (g_file_get_contents(path, &uri, NULL, NULL)) {
		GFile *file = g_file_new_for_uri(uri);
		GError *error = NULL;
		GFileInputStream *stream = g_file_read(file, NULL, &error);

		note("last-file", stream != NULL ? "readable" : error->message);
		g_clear_error(&error);
		g_clear_object(&stream);
		g_object_unref(file);
		g_free(uri);
	}
	g_free(path);
}

/* What came back from a file dialog: the names, and the start of the first */
static void
note_files(
	GListModel	*files,
	GError		*error
)
{
	GString *names = g_string_new(NULL);
	guint i;

	if (files == NULL) {
		note("files", g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED) ? "dismissed" : error->message);
		g_error_free(error);
		g_string_free(names, TRUE);
		return;
	}
	for (i = 0; i < g_list_model_get_n_items(files); i++) {
		GFile *file = g_list_model_get_item(files, i);
		gchar *name = g_file_get_basename(file);
		gchar *content = NULL;
		gsize length = 0;

		if (i == 0)
			remember_file(file);
		if (i == 0 && g_file_load_contents(file, NULL, &content, &length, NULL, &error)) {
			g_key_file_set_uint64(state, "demo", "size", length);
			if (length < 100 && g_utf8_validate(content, length, NULL))
				note("content", content);
		} else if (i == 0) {
			note("content", error->message);
			g_clear_error(&error);
		}
		g_string_append_printf(names, "%s%s", i > 0 ? "," : "", name);
		g_free(content);
		g_free(name);
		g_object_unref(file);
	}
	note("files", names->str);
	g_string_free(names, TRUE);
	g_object_unref(files);
}

static void
on_opened(
	GObject		*source,
	GAsyncResult	*result,
	gpointer	 user_data
)
{
	GError *error = NULL;

	(void)user_data;
	note_files(gtk_file_dialog_open_multiple_finish(GTK_FILE_DIALOG(source), result, &error), error);
}

static void
on_folder(
	GObject		*source,
	GAsyncResult	*result,
	gpointer	 user_data
)
{
	GError *error = NULL;
	GFile *folder = gtk_file_dialog_select_folder_finish(GTK_FILE_DIALOG(source), result, &error);
	GFileEnumerator *children;
	GFileInfo *info;
	GString *names = g_string_new(NULL);

	(void)user_data;
	if (folder == NULL) {
		note("folder", "dismissed");
		g_error_free(error);
	} else {
		children = g_file_enumerate_children(folder, G_FILE_ATTRIBUTE_STANDARD_NAME, 0, NULL, &error);
		while (children != NULL && (info = g_file_enumerator_next_file(children, NULL, NULL)) != NULL) {
			if (g_file_info_get_name(info)[0] != '.')
				g_string_append_printf(names, "%s;", g_file_info_get_name(info));
			g_object_unref(info);
		}
		note("folder", children != NULL ? names->str : error->message);
		g_clear_object(&children);
		g_clear_error(&error);
		g_object_unref(folder);
	}
	g_string_free(names, TRUE);
}

static void
on_saved(
	GObject		*source,
	GAsyncResult	*result,
	gpointer	 user_data
)
{
	static const gchar content[] = "written by the demo";
	GError *error = NULL;
	GFile *file = gtk_file_dialog_save_finish(GTK_FILE_DIALOG(source), result, &error);

	(void)user_data;
	if (file == NULL)
		note("saved", "dismissed");
	else if (g_file_replace_contents(file, content, sizeof content - 1, NULL, FALSE, 0, NULL, NULL, &error)) {
		remember_file(file);
		note("saved", "yes");
	} else {
		note("saved", error->message);
	}
	g_clear_error(&error);
	g_clear_object(&file);
}

static void
on_file_action(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 user_data
)
{
	const gchar *name = g_action_get_name(G_ACTION(action));
	GtkWindow *window = gtk_application_get_active_window(user_data);
	GtkFileDialog *dialog = gtk_file_dialog_new();

	(void)parameter;
	if (g_str_equal(name, "save")) {
		gtk_file_dialog_set_initial_name(dialog, "demo.txt");
		gtk_file_dialog_save(dialog, window, NULL, on_saved, NULL);
	} else if (g_str_equal(name, "folder")) {
		gtk_file_dialog_select_folder(dialog, window, NULL, on_folder, NULL);
	} else {
		GtkFileFilter *filter = gtk_file_filter_new();
		GListStore *filters = g_list_store_new(GTK_TYPE_FILE_FILTER);

		gtk_file_filter_add_mime_type(filter, g_str_equal(name, "photo") ? "image/*" : "text/plain");
		g_list_store_append(filters, filter);
		gtk_file_dialog_set_filters(dialog, G_LIST_MODEL(filters));
		gtk_file_dialog_open_multiple(dialog, window, NULL, on_opened, NULL);
		g_object_unref(filters);
		g_object_unref(filter);
	}
	g_object_unref(dialog);
}

/* Where the widget with the focus is, once the keyboard has come */
static gboolean
note_place(gpointer window)
{
	GtkWidget *focus = gtk_window_get_focus(window);
	graphene_rect_t bounds;
	graphene_point_t cursor = GRAPHENE_POINT_INIT(0, 0);

	if (focus == NULL || !gtk_widget_compute_bounds(focus, window, &bounds))
		return G_SOURCE_CONTINUE;
	if (GTK_IS_TEXT_VIEW(focus)) {
		GdkRectangle strong;
		gint x, y;

		gtk_text_view_get_cursor_locations(GTK_TEXT_VIEW(focus), NULL, &strong, NULL);
		gtk_text_view_buffer_to_window_coords(GTK_TEXT_VIEW(focus), GTK_TEXT_WINDOW_WIDGET,
			strong.x, strong.y + strong.height, &x, &y);
		cursor.y = y;
		bounds.origin.y += cursor.y;
		bounds.size.height = 0;
	}
	g_key_file_set_integer(state, "demo", "focus-top", (gint)bounds.origin.y);
	g_key_file_set_integer(state, "demo", "focus-bottom", (gint)(bounds.origin.y + bounds.size.height));
	g_key_file_set_integer(state, "demo", "window-height", gtk_widget_get_height(window));
	save_state();
	return G_SOURCE_CONTINUE;
}

static void
on_form(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 user_data
)
{
	GtkWindow *window = gtk_application_get_active_window(user_data);
	GtkWidget *scrolled = gtk_scrolled_window_new();
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
	GtkWidget *notes = gtk_text_view_new();
	gint i;

	(void)action;
	(void)parameter;
	for (i = 1; i <= 14; i++) {
		GtkWidget *entry = gtk_entry_new();
		gchar *text = g_strdup_printf("Field %d", i);

		gtk_entry_set_placeholder_text(GTK_ENTRY(entry), text);
		g_signal_connect(entry, "changed", G_CALLBACK(on_changed), NULL);
		gtk_box_append(GTK_BOX(box), entry);
		g_free(text);
	}
	gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(notes), GTK_WRAP_WORD_CHAR);
	gtk_widget_set_size_request(notes, -1, 200);
	gtk_box_append(GTK_BOX(box), notes);
	gtk_scrolled_window_set_child(GTK_SCROLLED_WINDOW(scrolled), box);
	gtk_window_set_child(window, scrolled);
	note("page", "form");
	if (g_getenv("GTK_DEMO_FORM") != NULL)
		gtk_widget_grab_focus(notes);
	g_timeout_add(500, note_place, window);
}

static void
on_pasted_image(
	GObject		*source,
	GAsyncResult	*result,
	gpointer	 picture
)
{
	GError *error = NULL;
	GdkTexture *texture = gdk_clipboard_read_texture_finish(GDK_CLIPBOARD(source), result, &error);
	gchar *text;

	if (texture == NULL) {
		note("image", error->message);
		g_error_free(error);
		return;
	}
	text = g_strdup_printf("%dx%d", gdk_texture_get_width(texture), gdk_texture_get_height(texture));
	gtk_picture_set_paintable(picture, GDK_PAINTABLE(texture));
	note("image", text);
	g_free(text);
	g_object_unref(texture);
}

static void
on_pasted_files(
	GObject		*source,
	GAsyncResult	*result,
	gpointer	 user_data
)
{
	GError *error = NULL;
	const GValue *value = gdk_clipboard_read_value_finish(GDK_CLIPBOARD(source), result, &error);
	GListStore *files = NULL;
	GSList *list, *i;

	(void)user_data;
	if (value != NULL) {
		files = g_list_store_new(G_TYPE_FILE);
		list = gdk_file_list_get_files(g_value_get_boxed(value));
		for (i = list; i != NULL; i = i->next)
			g_list_store_append(files, i->data);
		g_slist_free(list);
	}
	note_files(files != NULL ? G_LIST_MODEL(files) : NULL, error);
}

/* A red picture of 60 by 40, or two files, for the clipboard */
static void
on_clipboard_button(
	GtkButton	*button,
	gpointer	 picture
)
{
	const gchar *name = gtk_button_get_label(button);
	GdkClipboard *clipboard = gtk_widget_get_clipboard(GTK_WIDGET(button));
	guint i;

	if (g_str_equal(name, "Copy picture")) {
		guchar *pixels = g_malloc(60 * 40 * 3);
		GBytes *bytes;
		GdkTexture *texture;

		for (i = 0; i < 60 * 40 * 3; i++)
			pixels[i] = i % 3 == 0 ? 220 : 30;
		bytes = g_bytes_new_take(pixels, 60 * 40 * 3);
		texture = gdk_memory_texture_new(60, 40, GDK_MEMORY_R8G8B8, bytes, 60 * 3);
		gdk_clipboard_set_texture(clipboard, texture);
		g_object_unref(texture);
		g_bytes_unref(bytes);
	} else if (g_str_equal(name, "Copy files")) {
		static const gchar *const names[] = { "one.txt", "two words.txt" };
		GFile *files[G_N_ELEMENTS(names)];
		GdkFileList *list;

		for (i = 0; i < G_N_ELEMENTS(names); i++) {
			gchar *path = g_build_filename(g_get_user_data_dir(), names[i], NULL);

			g_file_set_contents(path, names[i], -1, NULL);
			files[i] = g_file_new_for_path(path);
			g_free(path);
		}
		list = gdk_file_list_new_from_array(files, G_N_ELEMENTS(files));
		gdk_clipboard_set(clipboard, GDK_TYPE_FILE_LIST, list);
		g_boxed_free(GDK_TYPE_FILE_LIST, list);
		for (i = 0; i < G_N_ELEMENTS(names); i++)
			g_object_unref(files[i]);
	} else if (g_str_equal(name, "Paste picture")) {
		gdk_clipboard_read_texture_async(clipboard, NULL, on_pasted_image, picture);
	} else {
		gdk_clipboard_read_value_async(clipboard, GDK_TYPE_FILE_LIST, G_PRIORITY_DEFAULT, NULL,
			on_pasted_files, NULL);
	}
	note("clipboard", name);
}

static void
on_formats(
	GdkClipboard	*clipboard,
	GParamSpec	*pspec,
	gpointer	 user_data
)
{
	gchar *text = gdk_content_formats_to_string(gdk_clipboard_get_formats(clipboard));

	(void)pspec;
	(void)user_data;
	note("formats", text);
	g_free(text);
}

static void
on_clipboard(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 user_data
)
{
	static const gchar *const names[] = { "Copy picture", "Copy files", "Paste picture", "Paste files" };
	GtkWindow *window = gtk_application_get_active_window(user_data);
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
	GtkWidget *picture = gtk_picture_new();
	GtkWidget *entry = gtk_entry_new();
	GdkClipboard *clipboard = gtk_widget_get_clipboard(GTK_WIDGET(window));
	guint i;

	(void)action;
	(void)parameter;
	for (i = 0; i < G_N_ELEMENTS(names); i++) {
		GtkWidget *button = gtk_button_new_with_label(names[i]);

		g_signal_connect(button, "clicked", G_CALLBACK(on_clipboard_button), picture);
		gtk_box_append(GTK_BOX(box), button);
	}
	g_signal_connect(entry, "changed", G_CALLBACK(on_changed), NULL);
	gtk_box_append(GTK_BOX(box), entry);
	gtk_widget_set_size_request(picture, -1, 200);
	gtk_box_append(GTK_BOX(box), picture);
	gtk_window_set_child(window, box);
	g_signal_connect(clipboard, "notify::formats", G_CALLBACK(on_formats), NULL);
	on_formats(clipboard, NULL, NULL);
	note("page", "clipboard");
}

/* "one" has two buttons; what the person touches is noted */
static void
on_notify(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 app
)
{
	GNotification *notification = g_notification_new("A message");

	(void)action;
	(void)parameter;
	g_notification_set_body(notification, "Touch it to open the demo");
	g_notification_set_default_action_and_target(notification, "app.touched", "s", "default");
	g_notification_add_button_with_target(notification, "Answer", "app.touched", "s", "answer");
	g_notification_add_button_with_target(notification, "Later", "app.touched", "s", "later");
	g_application_send_notification(app, "one", notification);
	g_object_unref(notification);
	note("notification", "sent");
}

static void
on_touched(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 user_data
)
{
	(void)action;
	(void)user_data;
	note("touched", g_variant_get_string(parameter, NULL));
}

static void
on_withdraw(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 app
)
{
	(void)action;
	(void)parameter;
	g_application_withdraw_notification(app, "one");
	note("notification", "withdrawn");
}

static void
on_media(
	GObject		*stream,
	GParamSpec	*pspec,
	gpointer	 user_data
)
{
	GtkMediaStream *media = GTK_MEDIA_STREAM(stream);

	(void)pspec;
	(void)user_data;
	note("media-prepared", gtk_media_stream_is_prepared(media) ? "yes" : "no");
	note("media-playing", gtk_media_stream_get_playing(media) ? "yes" : "no");
	note("media-muted", gtk_media_stream_get_muted(media) ? "yes" : "no");
	note("media-ended", gtk_media_stream_get_ended(media) ? "yes" : "no");
	note("media-error", gtk_media_stream_get_error(media) != NULL ?
		gtk_media_stream_get_error(media)->message : "none");
	g_key_file_set_integer(state, "demo", "media-ms", (gint)(gtk_media_stream_get_timestamp(media) / 1000));
	g_key_file_set_integer(state, "demo", "media-length", (gint)(gtk_media_stream_get_duration(media) / 1000));
	save_state();
}

/* How many pictures of the film were shown */
static void
on_picture(
	GdkPaintable	*stream,
	gpointer	 user_data
)
{
	static gint pictures;

	(void)stream;
	(void)user_data;
	g_key_file_set_integer(state, "demo", "media-pictures", ++pictures);
}

/* A film with sound from the program's resources; "broken" is no film */
static void
on_video(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 app
)
{
	GtkWidget *video = gtk_video_new();
	GtkMediaStream *stream;

	(void)parameter;
	if (g_str_equal(g_action_get_name(G_ACTION(action)), "broken")) {
		GInputStream *text = g_memory_input_stream_new_from_data("this is no film", -1, NULL);

		stream = gtk_media_file_new_for_input_stream(text);
		g_object_unref(text);
	} else if (g_getenv("GTK_DEMO_VIDEO") != NULL) {
		/* any address or file, also by its place in the home of the app, again and again */
		GFile *file = g_file_new_for_commandline_arg_and_cwd(g_getenv("GTK_DEMO_VIDEO"), g_get_home_dir());

		stream = gtk_media_file_new_for_file(file);
		gtk_video_set_loop(GTK_VIDEO(video), TRUE);
		gtk_media_stream_play(stream);
		g_object_unref(file);
	} else if (g_str_equal(g_action_get_name(G_ACTION(action)), "matroska")) {
		/* the same film as iOS cannot play it: Matroska with VP9 and Opus */
		stream = gtk_media_file_new_for_resource("/org/libreios/gtkdemo/clip.mkv");
	} else {
		stream = gtk_media_file_new_for_resource("/org/libreios/gtkdemo/clip.mp4");
	}
	g_signal_connect(stream, "notify", G_CALLBACK(on_media), NULL);
	g_signal_connect(stream, "invalidate-contents", G_CALLBACK(on_picture), NULL);
	gtk_video_set_media_stream(GTK_VIDEO(video), stream);
	gtk_window_set_child(gtk_application_get_active_window(app), video);
	on_media(G_OBJECT(stream), NULL, NULL);
	g_object_unref(stream);
	note("page", "video");
}

#ifdef HAVE_RECORD
/* The page of "Record" */
static struct {
	GtkWidget	*box, *status, *button, *video;
	guint		 timer;
} recorder;

static void
stop_recording(void)
{
	gchar *path = g_build_filename(g_get_user_data_dir(), "recording.m4a", NULL);

	g_clear_handle_id(&recorder.timer, g_source_remove);
	libreios_record_stop();
	note("recording", "stopped");
	if (recorder.box != NULL) {
		gtk_widget_remove_css_class(recorder.status, "error");
		gtk_label_set_text(GTK_LABEL(recorder.status), "This is your recording:");
		gtk_button_set_label(GTK_BUTTON(recorder.button), "Record again");
		gtk_video_set_filename(GTK_VIDEO(recorder.video), path);
		gtk_widget_set_visible(recorder.video, TRUE);
	}
	g_free(path);
}

static gboolean
on_recorder_tick(gpointer data)
{
	gint seconds;
	gchar *text;

	(void)data;
	/* also ends by a phone call, or when the app leaves the screen */
	if (!libreios_record_get_active()) {
		recorder.timer = 0;
		stop_recording();
		return G_SOURCE_REMOVE;
	}
	seconds = (gint)libreios_record_get_time();
	text = g_strdup_printf("\342\227\217 Recording %d:%02d", seconds / 60, seconds % 60);
	gtk_label_set_text(GTK_LABEL(recorder.status), text);
	g_free(text);
	return G_SOURCE_CONTINUE;
}

static void
on_recording(
	GObject		*source,
	GAsyncResult	*result,
	gpointer	 data
)
{
	GError *error = NULL;
	gboolean refused;

	(void)source;
	(void)data;
	if (libreios_record_finish(result, &error)) {
		if (recorder.box == NULL) {
			/* another page came while iOS asked */
			libreios_record_stop();
			return;
		}
		note("recording", "runs");
		gtk_widget_add_css_class(recorder.status, "error");
		gtk_button_set_label(GTK_BUTTON(recorder.button), "Stop");
		recorder.timer = g_timeout_add(200, on_recorder_tick, NULL);
		on_recorder_tick(NULL);
	} else {
		refused = g_error_matches(error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED);
		note("recording", refused ? "refused" : error->message);
		if (recorder.box != NULL)
			gtk_label_set_text(GTK_LABEL(recorder.status), refused ?
				"This app may not use the microphone. You can allow it in Settings." : error->message);
	}
	if (recorder.box != NULL)
		gtk_widget_set_sensitive(recorder.button, TRUE);
	g_clear_error(&error);
}

static void
on_recorder_clicked(
	GtkButton	*button,
	gpointer	 data
)
{
	gchar *path;

	(void)data;
	if (libreios_record_get_active()) {
		stop_recording();
		return;
	}
	path = g_build_filename(g_get_user_data_dir(), "recording.m4a", NULL);
	/* the player lets go of the old recording */
	gtk_video_set_file(GTK_VIDEO(recorder.video), NULL);
	gtk_widget_set_visible(recorder.video, FALSE);
	gtk_widget_set_sensitive(GTK_WIDGET(button), FALSE);
	libreios_record_async(path, NULL, on_recording, NULL);
	g_free(path);
}

static void
on_recorder_gone(
	gpointer	 data,
	GObject		*box
)
{
	(void)data;
	(void)box;
	recorder.box = NULL;
	if (libreios_record_get_active())
		stop_recording();
}

/* Records, and plays what it heard */
static void
on_record(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 app
)
{
	(void)action;
	(void)parameter;
	if (recorder.box != NULL)
		return;
	recorder.box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 24);
	gtk_widget_set_margin_top(recorder.box, 48);
	recorder.status = gtk_label_new("Record something with the microphone");
	gtk_label_set_wrap(GTK_LABEL(recorder.status), TRUE);
	gtk_label_set_justify(GTK_LABEL(recorder.status), GTK_JUSTIFY_CENTER);
	gtk_widget_add_css_class(recorder.status, "title-3");
	recorder.button = gtk_button_new_with_label("Start recording");
	gtk_widget_set_halign(recorder.button, GTK_ALIGN_CENTER);
	g_signal_connect(recorder.button, "clicked", G_CALLBACK(on_recorder_clicked), NULL);
	recorder.video = gtk_video_new();
	gtk_widget_set_vexpand(recorder.video, TRUE);
	gtk_widget_set_visible(recorder.video, FALSE);
	gtk_box_append(GTK_BOX(recorder.box), recorder.status);
	gtk_box_append(GTK_BOX(recorder.box), recorder.button);
	gtk_box_append(GTK_BOX(recorder.box), recorder.video);
	g_object_weak_ref(G_OBJECT(recorder.box), on_recorder_gone, NULL);
	gtk_window_set_child(gtk_application_get_active_window(app), recorder.box);
	note("page", "record");
}
#endif

#ifdef HAVE_KEY
/* The page of "Face ID": NULL while it is not shown */
static struct {
	GtkWidget	*box, *entry, *status;
} vault;

static gchar *
vault_path(void)
{
	return g_build_filename(g_get_user_data_dir(), "secret.sealed", NULL);
}

static void
vault_say(
	const gchar	*key,
	const gchar	*text
)
{
	note("secret", key);
	if (vault.box != NULL)
		gtk_label_set_text(GTK_LABEL(vault.status), text);
}

static void
vault_fail(GError *error)
{
	vault_say(error->code == G_IO_ERROR_CANCELLED ? "cancelled" :
		error->code == G_IO_ERROR_NOT_FOUND ? "gone" :
		error->code == G_IO_ERROR_INVALID_DATA ? "damaged" : "failed", error->message);
	g_error_free(error);
}

static void
on_vault_sealed(
	GObject		*window,
	GAsyncResult	*result,
	gpointer	 data
)
{
	GError *error = NULL;
	GBytes *sealed = libreios_device_key_finish(window, result, NULL, &error);
	gchar *path = vault_path();

	(void)data;
	if (sealed != NULL && g_file_set_contents(path, g_bytes_get_data(sealed, NULL),
		(gssize)g_bytes_get_size(sealed), &error)) {
		if (vault.box != NULL)
			gtk_editable_set_text(GTK_EDITABLE(vault.entry), "");
		vault_say("sealed", "It is sealed. Open it, also after a new start.");
	} else {
		vault_fail(error);
	}
	g_clear_pointer(&sealed, g_bytes_unref);
	g_free(path);
}

static void
on_vault_opened(
	GObject		*window,
	GAsyncResult	*result,
	gpointer	 data
)
{
	GError *error = NULL;
	gboolean outdated = FALSE;
	GBytes *secret = libreios_device_key_finish(window, result, &outdated, &error);
	gchar *text;

	(void)data;
	if (secret == NULL) {
		vault_fail(error);
		return;
	}
	text = g_strdup_printf("The secret is: %.*s", (int)g_bytes_get_size(secret),
		(const gchar *)g_bytes_get_data(secret, NULL));
	vault_say("opened", text);
	g_free(text);
	/* there was no passcode when it was sealed, and now there is one */
	if (outdated)
		libreios_device_key_seal_async(window, "demo", "Seal the secret", secret, NULL, on_vault_sealed, NULL);
	g_bytes_unref(secret);
}

static void
on_vault_seal(
	GtkWidget	*button,
	gpointer	 data
)
{
	const gchar *text = gtk_editable_get_text(GTK_EDITABLE(vault.entry));
	GBytes *secret = g_bytes_new(text, strlen(text));

	(void)data;
	libreios_device_key_seal_async(gtk_widget_get_root(button), "demo", "Seal the secret", secret,
		NULL, on_vault_sealed, NULL);
	g_bytes_unref(secret);
}

static void
on_vault_open(
	GtkWidget	*button,
	gpointer	 data
)
{
	gchar *path = vault_path(), *contents;
	gsize length;

	(void)data;
	if (g_file_get_contents(path, &contents, &length, NULL)) {
		GBytes *sealed = g_bytes_new_take(contents, length);

		libreios_device_key_open_async(gtk_widget_get_root(button), "demo", "Open the secret", sealed,
			NULL, on_vault_opened, NULL);
		g_bytes_unref(sealed);
	} else {
		vault_say("none", "There is no secret yet. Type one and seal it.");
	}
	g_free(path);
}

static void
on_vault_gone(
	gpointer	 data,
	GObject		*box
)
{
	(void)data;
	(void)box;
	vault.box = NULL;
}

/* Seals a text with the key of the phone, and opens it after Face ID */
static void
on_key_page(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 app
)
{
	GtkWidget *seal, *open;

	(void)action;
	(void)parameter;
	if (vault.box != NULL)
		return;
	vault.box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 24);
	gtk_widget_set_margin_top(vault.box, 48);
	gtk_widget_set_margin_start(vault.box, 24);
	gtk_widget_set_margin_end(vault.box, 24);
	vault.status = gtk_label_new("Type a secret. Only Face ID or your passcode opens it again.");
	gtk_label_set_wrap(GTK_LABEL(vault.status), TRUE);
	gtk_label_set_justify(GTK_LABEL(vault.status), GTK_JUSTIFY_CENTER);
	vault.entry = gtk_entry_new();
	gtk_entry_set_placeholder_text(GTK_ENTRY(vault.entry), "Secret");
	seal = gtk_button_new_with_label("Seal");
	open = gtk_button_new_with_label("Open the secret");
	g_signal_connect(seal, "clicked", G_CALLBACK(on_vault_seal), NULL);
	g_signal_connect(open, "clicked", G_CALLBACK(on_vault_open), NULL);
	gtk_box_append(GTK_BOX(vault.box), vault.status);
	gtk_box_append(GTK_BOX(vault.box), vault.entry);
	gtk_box_append(GTK_BOX(vault.box), seal);
	gtk_box_append(GTK_BOX(vault.box), open);
	g_object_weak_ref(G_OBJECT(vault.box), on_vault_gone, NULL);
	gtk_window_set_child(gtk_application_get_active_window(app), vault.box);
	note("page", "key");
}
#endif

/* An iPad shows it beside the first one, see app.windows in libreios.yaml */
static void
on_new_window(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 app
)
{
	(void)action;
	(void)parameter;
	g_application_activate(app);
}

static void
on_windows_changed(
	GtkApplication	*app,
	GtkWindow	*window,
	gpointer	 data
)
{
	gchar *number = g_strdup_printf("%u", g_list_length(gtk_application_get_windows(app)));

	(void)window;
	(void)data;
	note("windows", number);
	g_free(number);
}

static void
draw_page(
	GtkPrintOperation	*print,
	GtkPrintContext		*context,
	gint			 page,
	gpointer		 data
)
{
	cairo_t *cr = gtk_print_context_get_cairo_context(context);
	gchar *text = g_strdup_printf("Page %d of the demo", page + 1);
	PangoLayout *layout = gtk_print_context_create_pango_layout(context);

	(void)print;
	(void)data;
	pango_layout_set_text(layout, text, -1);
	cairo_move_to(cr, 40, 40);
	pango_cairo_show_layout(cr, layout);
	cairo_rectangle(cr, 40, 100, gtk_print_context_get_width(context) - 80, 100);
	cairo_stroke(cr);
	g_object_unref(layout);
	g_free(text);
}

/* Two pages, with the dialog of iOS */
static void
on_print(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 app
)
{
	GtkPrintOperation *print = gtk_print_operation_new();
	GtkPrintOperationResult result;

	(void)action;
	(void)parameter;
	gtk_print_operation_set_n_pages(print, 2);
	gtk_print_operation_set_job_name(print, "Demo pages");
	g_signal_connect(print, "draw-page", G_CALLBACK(draw_page), NULL);
	note("print", "asking");
	result = gtk_print_operation_run(print, GTK_PRINT_OPERATION_ACTION_PRINT_DIALOG,
		gtk_application_get_active_window(app), NULL);
	note("print", result == GTK_PRINT_OPERATION_RESULT_APPLY ? "printed" :
		result == GTK_PRINT_OPERATION_RESULT_CANCEL ? "cancelled" : "failed");
	g_object_unref(print);
}

static void
on_print_closed(
	GObject		*stream,
	GAsyncResult	*result,
	gpointer	 data
)
{
	GError *error = NULL;

	(void)data;
	g_output_stream_close_finish(G_OUTPUT_STREAM(stream), result, &error);
	note("print-stream", error == NULL ? "printed" :
		g_error_matches(error, GTK_DIALOG_ERROR, GTK_DIALOG_ERROR_DISMISSED) ? "cancelled" : error->message);
	g_clear_error(&error);
}

static cairo_status_t
write_page(
	void			*stream,
	const unsigned char	*bytes,
	unsigned int		 length
)
{
	return g_output_stream_write_all(stream, bytes, length, NULL, NULL, NULL) ?
		CAIRO_STATUS_SUCCESS : CAIRO_STATUS_WRITE_ERROR;
}

static void
on_print_stream(
	GObject		*dialog,
	GAsyncResult	*result,
	gpointer	 data
)
{
	GOutputStream *stream = gtk_print_dialog_print_finish(GTK_PRINT_DIALOG(dialog), result, NULL);
	cairo_surface_t *surface;
	cairo_t *cr;

	(void)data;
	if (stream == NULL)
		return;
	surface = cairo_pdf_surface_create_for_stream(write_page, stream, 595, 842);
	cr = cairo_create(surface);
	cairo_arc(cr, 300, 300, 100, 0, 2 * G_PI);
	cairo_fill(cr);
	cairo_destroy(cr);
	cairo_surface_destroy(surface);
	g_output_stream_close_async(stream, G_PRIORITY_DEFAULT, NULL, on_print_closed, NULL);
	g_object_unref(stream);
}

/* A PDF that the program makes itself */
static void
on_print_pdf(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 app
)
{
	GtkPrintDialog *dialog = gtk_print_dialog_new();

	(void)action;
	(void)parameter;
	gtk_print_dialog_print(dialog, gtk_application_get_active_window(app), NULL, NULL,
		on_print_stream, NULL);
	g_object_unref(dialog);
}

/* What a program offers to be dragged: "Text" or "File" */
static GdkContentProvider *
on_drag(
	GtkDragSource	*source,
	double		 x,
	double		 y,
	gpointer	 name
)
{
	GdkContentProvider *content;
	gchar *path;
	GFile *file;

	(void)source;
	(void)x;
	(void)y;
	note("drag", "began");
	if (g_str_equal(name, "Text"))
		return gdk_content_provider_new_typed(G_TYPE_STRING, "dragged text");
	path = g_build_filename(g_get_user_data_dir(), "dragged.txt", NULL);
	g_file_set_contents(path, "a dragged file", -1, NULL);
	file = g_file_new_for_path(path);
	content = gdk_content_provider_new_typed(G_TYPE_FILE, file);
	g_object_unref(file);
	g_free(path);
	return content;
}

static void
on_drag_end(
	GtkDragSource	*source,
	GdkDrag		*drag,
	gboolean	 moved,
	gpointer	 data
)
{
	(void)source;
	(void)drag;
	(void)moved;
	(void)data;
	note("drag", "ended");
}

static gboolean
on_drag_cancel(
	GtkDragSource		*source,
	GdkDrag			*drag,
	GdkDragCancelReason	 reason,
	gpointer		 data
)
{
	(void)source;
	(void)drag;
	(void)data;
	note("drag-cancelled", reason == GDK_DRAG_CANCEL_NO_TARGET ? "no target" : "other");
	return FALSE;
}

static gboolean
on_drop(
	GtkDropTarget	*target,
	const GValue	*value,
	double		 x,
	double		 y,
	gpointer	 label
)
{
	gchar *text;

	(void)target;
	(void)x;
	(void)y;
	if (G_VALUE_HOLDS_STRING(value)) {
		text = g_value_dup_string(value);
	} else if (G_VALUE_HOLDS(value, GDK_TYPE_TEXTURE)) {
		GdkTexture *texture = g_value_get_object(value);

		text = g_strdup_printf("picture %d x %d", gdk_texture_get_width(texture),
			gdk_texture_get_height(texture));
	} else {
		GSList *files = gdk_file_list_get_files(g_value_get_boxed(value));
		gchar *contents = NULL, *name = g_file_get_basename(files->data);

		/* a link comes as a file too */
		if (g_file_is_native(files->data))
			g_file_load_contents(files->data, NULL, &contents, NULL, NULL, NULL);
		text = !g_file_is_native(files->data) ? g_file_get_uri(files->data) :
			g_strdup_printf("%s: %.40s", name, contents != NULL ? contents : "not readable");
		g_free(contents);
		g_free(name);
		g_slist_free(files);
	}
	gtk_label_set_text(GTK_LABEL(label), text);
	note("dropped", text);
	g_free(text);
	return TRUE;
}

/* Text and a file to drag, here or into another app, and a place for both */
static void
on_drag_page(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 app
)
{
	static const gchar *const names[] = { "Text", "File" };
	GType types[] = { GDK_TYPE_FILE_LIST, GDK_TYPE_TEXTURE, G_TYPE_STRING };
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 24);
	GtkWidget *place = gtk_label_new("Drop here");
	GtkDropTarget *target = gtk_drop_target_new(G_TYPE_INVALID, GDK_ACTION_COPY);
	guint i;

	(void)action;
	(void)parameter;
	for (i = 0; i < G_N_ELEMENTS(names); i++) {
		GtkWidget *label = gtk_label_new(names[i]);
		GtkDragSource *source = gtk_drag_source_new();

		gtk_widget_add_css_class(label, "card");
		gtk_widget_add_css_class(label, "title-1");
		gtk_widget_set_size_request(label, 200, 80);
		gtk_widget_set_halign(label, GTK_ALIGN_CENTER);
		g_signal_connect(source, "prepare", G_CALLBACK(on_drag), (gpointer)names[i]);
		g_signal_connect(source, "drag-end", G_CALLBACK(on_drag_end), NULL);
		g_signal_connect(source, "drag-cancel", G_CALLBACK(on_drag_cancel), NULL);
		gtk_widget_add_controller(label, GTK_EVENT_CONTROLLER(source));
		gtk_box_append(GTK_BOX(box), label);
	}
	gtk_widget_add_css_class(place, "frame");
	gtk_widget_set_vexpand(place, TRUE);
	gtk_label_set_wrap(GTK_LABEL(place), TRUE);
	gtk_drop_target_set_gtypes(target, types, G_N_ELEMENTS(types));
	g_signal_connect(target, "drop", G_CALLBACK(on_drop), place);
	gtk_widget_add_controller(place, GTK_EVENT_CONTROLLER(target));
	gtk_box_append(GTK_BOX(box), place);
	gtk_window_set_child(gtk_application_get_active_window(app), box);
	note("page", "drag");
}

static void
on_shortcut(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 user_data
)
{
	(void)action;
	(void)parameter;
	(void)user_data;
	count("shortcuts");
}

static void
on_secure(
	GObject		*source,
	GAsyncResult	*result,
	gpointer	 user_data
)
{
	GError *error = NULL;
	GSocketConnection *connection = g_socket_client_connect_to_host_finish(G_SOCKET_CLIENT(source), result, &error);

	(void)user_data;
	note("tls", connection != NULL ? "yes" : error->message);
	g_clear_error(&error);
	g_clear_object(&connection);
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

static int background_frames;

static gboolean
redraw(gpointer window)
{
	if (!gtk_window_is_suspended(window))
		return G_SOURCE_REMOVE;
	gtk_widget_queue_draw(window);
	return G_SOURCE_CONTINUE;
}

static void
on_painted(void)
{
	background_frames++;
}

/* A program changes while nobody looks, but iOS lets it draw nothing then */
static void
count_frames(GtkWidget *window)
{
	GdkFrameClock *clock = gtk_widget_get_frame_clock(window);
	char text[16];

	if (gtk_window_is_suspended(GTK_WINDOW(window)))
	{
		background_frames = 0;
		g_signal_connect(clock, "paint", G_CALLBACK(on_painted), NULL);
		g_timeout_add(50, redraw, window);
		return;
	}
	g_signal_handlers_disconnect_by_func(clock, on_painted, NULL);
	g_snprintf(text, sizeof text, "%d", background_frames);
	note("background-frames", text);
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
	count_frames(GTK_WIDGET(window));
	/* the zone can have changed meanwhile */
	note_clock();
}

/* two fingers, anywhere */
static void
on_pinch(
	GtkGestureZoom	*gesture,
	double		 scale,
	gpointer	 user_data
)
{
	char value[G_ASCII_DTOSTR_BUF_SIZE];

	(void)gesture;
	(void)user_data;
	note("pinch", g_ascii_formatd(value, sizeof value, "%.2f", scale));
}

static void
on_activate(
	GtkApplication	*app,
	gpointer	 user_data
)
{
	GtkWidget *window = gtk_application_window_new(app);
	GtkGesture *pinch;
	GtkWidget *header = gtk_header_bar_new();
	GtkWidget *menu_button = gtk_menu_button_new();
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 12);
	GtkWidget *label = gtk_label_new("Hello \342\200\224 \331\205\330\261\330\255\330\250\330\247 \344\275\240\345\245\275 \360\237\230\200");
	GtkWidget *button = gtk_button_new_with_label(_("Click me"));
	GtkWidget *entry = gtk_entry_new();
	GtkWidget *area = gtk_drawing_area_new();
	GtkWidget *text_scrolled = gtk_scrolled_window_new();
	GtkWidget *text_view = gtk_text_view_new();
	GtkWidget *scrolled = gtk_scrolled_window_new();
	GtkWidget *list = gtk_list_box_new();
	GMenu *menu = g_menu_new();
	gint i;

	(void)user_data;
	note_last_file();
	g_menu_append(menu, "Ask", "app.dialog");
	g_menu_append(menu, _("Quit"), "app.quit");
	g_menu_append(menu, "Form", "app.form");
	g_menu_append(menu, "Open", "app.open");
	g_menu_append(menu, "Save", "app.save");
	g_menu_append(menu, "Photo", "app.photo");
	g_menu_append(menu, "Folder", "app.folder");
	g_menu_append(menu, "Links", "app.link");
	g_menu_append(menu, "Clipboard", "app.clipboard");
	g_menu_append(menu, "Notify", "app.notify");
	g_menu_append(menu, "Withdraw", "app.withdraw");
	g_menu_append(menu, "Video", "app.video");
	g_menu_append(menu, "Matroska film", "app.matroska");
	g_menu_append(menu, "Broken film", "app.broken");
#ifdef HAVE_RECORD
	g_menu_append(menu, "Record", "app.record");
#endif
#ifdef HAVE_KEY
	g_menu_append(menu, "Face ID", "app.key");
#endif
	g_menu_append(menu, "Drag and drop", "app.drag");
	g_menu_append(menu, "New window", "app.new-window");
	g_menu_append(menu, "Close window", "window.close");
	g_menu_append(menu, "Print pages", "app.print");
	g_menu_append(menu, "Print a PDF", "app.print-pdf");
	gtk_menu_button_set_icon_name(GTK_MENU_BUTTON(menu_button), "open-menu-symbolic");
	/* VoiceOver reads it, as there is no text */
	gtk_widget_set_tooltip_text(menu_button, "Menu");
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
	pinch = gtk_gesture_zoom_new();
	gtk_event_controller_set_propagation_phase(GTK_EVENT_CONTROLLER(pinch), GTK_PHASE_CAPTURE);
	g_signal_connect(pinch, "scale-changed", G_CALLBACK(on_pinch), NULL);
	gtk_widget_add_controller(GTK_WIDGET(window), GTK_EVENT_CONTROLLER(pinch));
	gtk_window_present(GTK_WINDOW(window));
	g_signal_connect(gtk_settings_get_default(), "notify", G_CALLBACK(on_setting), NULL);
	on_setting(gtk_settings_get_default(), NULL, NULL);
	note("language", pango_language_to_string(gtk_get_default_language()));
	note("direction", gtk_widget_get_default_direction() == GTK_TEXT_DIR_RTL ? "rtl" : "ltr");
	note_clock();
	note("click-label", _("Click me"));
	note("gtk-text", g_dgettext("gtk40", "_Cancel"));
	note("window", "shown");
	/* opens the form at its last field, to look at the cursor blinking */
	if (g_getenv("GTK_DEMO_FORM") != NULL)
		g_action_group_activate_action(G_ACTION_GROUP(app), "form", NULL);
	/* an action by name, for what is not tested by touch */
	if (g_getenv("GTK_DEMO_ACTION") != NULL)
		g_action_group_activate_action(G_ACTION_GROUP(app), g_getenv("GTK_DEMO_ACTION"), NULL);
	/* a secure connection to HOST:PORT */
	if (g_getenv("GTK_DEMO_TLS") != NULL) {
		GSocketClient *client = g_socket_client_new();

		g_socket_client_set_tls(client, TRUE);
		g_socket_client_connect_to_host_async(client, g_getenv("GTK_DEMO_TLS"), 443, NULL, on_secure, NULL);
		g_object_unref(client);
	}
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
		{ "open", on_file_action, NULL, NULL, NULL, { 0 } },
		{ "save", on_file_action, NULL, NULL, NULL, { 0 } },
		{ "photo", on_file_action, NULL, NULL, NULL, { 0 } },
		{ "folder", on_file_action, NULL, NULL, NULL, { 0 } },
		{ "link", on_link, NULL, NULL, NULL, { 0 } },
		{ "clipboard", on_clipboard, NULL, NULL, NULL, { 0 } },
		{ "notify", on_notify, NULL, NULL, NULL, { 0 } },
		{ "touched", on_touched, "s", NULL, NULL, { 0 } },
		{ "withdraw", on_withdraw, NULL, NULL, NULL, { 0 } },
		{ "video", on_video, NULL, NULL, NULL, { 0 } },
		{ "matroska", on_video, NULL, NULL, NULL, { 0 } },
		{ "broken", on_video, NULL, NULL, NULL, { 0 } },
#ifdef HAVE_RECORD
		{ "record", on_record, NULL, NULL, NULL, { 0 } },
#endif
#ifdef HAVE_KEY
		{ "key", on_key_page, NULL, NULL, NULL, { 0 } },
#endif
		{ "new-window", on_new_window, NULL, NULL, NULL, { 0 } },
		{ "print", on_print, NULL, NULL, NULL, { 0 } },
		{ "print-pdf", on_print_pdf, NULL, NULL, NULL, { 0 } },
		{ "drag", on_drag_page, NULL, NULL, NULL, { 0 } },
		{ "shortcut", on_shortcut, NULL, NULL, NULL, { 0 } },
		{ "form", on_form, NULL, NULL, NULL, { 0 } },
		{ "quit", on_quit, NULL, NULL, NULL, { 0 } }
	};
	static const gchar *const accels[] = { "<Control>k", "<Meta>k", NULL };
	GtkApplication *app;
	int status;

	setlocale(LC_ALL, "");
	bindtextdomain("gtk-demo", "/usr/share/locale");
	bind_textdomain_codeset("gtk-demo", "UTF-8");
	textdomain("gtk-demo");
	state = g_key_file_new();
	app = gtk_application_new("org.libreios.gtkdemo", G_APPLICATION_DEFAULT_FLAGS);
	g_action_map_add_action_entries(G_ACTION_MAP(app), actions, G_N_ELEMENTS(actions), app);
	g_signal_connect(app, "activate", G_CALLBACK(on_activate), NULL);
	g_signal_connect_after(app, "window-added", G_CALLBACK(on_windows_changed), NULL);
	g_signal_connect_after(app, "window-removed", G_CALLBACK(on_windows_changed), NULL);
	gtk_application_set_accels_for_action(app, "app.shortcut", accels);
	status = g_application_run(G_APPLICATION(app), argc, argv);
	g_object_unref(app);
	g_key_file_unref(state);
	return status;
}
