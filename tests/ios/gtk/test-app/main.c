/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* TEST=fail returns 1 before GTK starts, TEST=late returns 3 after gtk_init()
 * without a window. TEST=closed opens a file dialog in a folder that the
 * program may not read. TEST=group has two check buttons that become a group,
 * and so get new elements for VoiceOver. TEST=fonts draws several scripts into fonts.png, with Pango
 * and Cairo alone, before the window. Otherwise: an entry for each purpose, a menu that is longer
 * than the screen, and Quit. */

#include <gtk/gtk.h>

static void
on_changed(
	GtkEditable	*editable,
	gpointer	 user_data
)
{
	GKeyFile *state = g_key_file_new();
	gchar *path = g_build_filename(g_get_user_data_dir(), "state.ini", NULL);

	(void)user_data;
	g_key_file_set_string(state, "test", "window", "shown");
	if (editable != NULL)
		g_key_file_set_string(state, "test", "text", gtk_editable_get_text(editable));
	g_mkdir_with_parents(g_get_user_data_dir(), 0700);
	g_key_file_save_to_file(state, path, NULL);
	g_free(path);
	g_key_file_unref(state);
}

static void
on_entry(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 user_data
)
{
	GtkWidget *entry = gtk_entry_new();

	(void)action;
	(void)user_data;
	gtk_editable_set_text(GTK_EDITABLE(entry), g_variant_get_string(parameter, NULL));
	on_changed(GTK_EDITABLE(entry), NULL);
	g_object_unref(g_object_ref_sink(entry));
}

/* Free it with g_object_unref() */
static GMenuModel *
make_menu(GtkApplication *app)
{
	static const GActionEntry actions[] = { { "entry", on_entry, "s", NULL, NULL, { 0 } } };
	GMenu *menu = g_menu_new();
	guint i;

	g_action_map_add_action_entries(G_ACTION_MAP(app), actions, G_N_ELEMENTS(actions), app);
	for (i = 1; i <= 40; i++) {
		gchar *label = g_strdup_printf("Entry %u", i);
		GMenuItem *item = g_menu_item_new(label, NULL);

		g_menu_item_set_action_and_target(item, "app.entry", "s", label);
		g_menu_append_item(menu, item);
		g_object_unref(item);
		g_free(label);
	}
	return G_MENU_MODEL(menu);
}

/* The state has the number of windows: a message of GTK is one */
static gboolean
on_count(gpointer app)
{
	GKeyFile *state = g_key_file_new();
	gchar *path = g_build_filename(g_get_user_data_dir(), "windows.ini", NULL);
	guint i, shown = 0;

	(void)app;
	for (i = 0; i < g_list_model_get_n_items(gtk_window_get_toplevels()); i++) {
		GtkWidget *window = g_list_model_get_item(gtk_window_get_toplevels(), i);

		shown += gtk_widget_get_mapped(window);
		g_object_unref(window);
	}
	g_key_file_set_integer(state, "test", "windows", shown);
	g_key_file_save_to_file(state, path, NULL);
	g_free(path);
	g_key_file_unref(state);
	return G_SOURCE_CONTINUE;
}

static void
open_closed_folder(GtkWindow *window)
{
	GtkFileDialog *dialog = gtk_file_dialog_new();
	gchar *path = g_build_filename(g_get_user_data_dir(), "closed", NULL);
	GFile *folder = g_file_new_for_path(path);

	g_mkdir_with_parents(path, 0);
	gtk_file_dialog_set_initial_folder(dialog, folder);
	gtk_file_dialog_open(dialog, window, NULL, NULL, NULL);
	g_timeout_add(500, on_count, NULL);
	g_object_unref(folder);
	g_free(path);
	g_object_unref(dialog);
}

static void
on_group(
	GtkButton	*button,
	gpointer	 check
)
{
	GtkWidget *other = gtk_widget_get_next_sibling(check);

	(void)button;
	gtk_check_button_set_group(GTK_CHECK_BUTTON(other), check);
}

static GtkWidget *
make_group_page(void)
{
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 24);
	GtkWidget *one = gtk_check_button_new_with_label("One");
	GtkWidget *button = gtk_button_new_with_label("Group");

	gtk_box_append(GTK_BOX(box), one);
	gtk_box_append(GTK_BOX(box), gtk_check_button_new_with_label("Two"));
	gtk_box_append(GTK_BOX(box), button);
	g_signal_connect(button, "clicked", G_CALLBACK(on_group), one);
	return box;
}

static void
on_activate(
	GtkApplication	*app,
	gpointer	 user_data
)
{
	GtkWidget *window = gtk_application_window_new(app);
	GtkWidget *box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 2);
	GtkWidget *button = gtk_button_new_with_label("Quit");
	GtkWidget *menu_button = gtk_menu_button_new();
	GMenuModel *menu = make_menu(app);
	GEnumClass *purposes = g_type_class_ref(GTK_TYPE_INPUT_PURPOSE);
	guint i;

	(void)user_data;
	g_signal_connect_swapped(button, "clicked", G_CALLBACK(g_application_quit), app);
	gtk_box_append(GTK_BOX(box), button);
	gtk_menu_button_set_label(GTK_MENU_BUTTON(menu_button), "Long menu");
	gtk_menu_button_set_menu_model(GTK_MENU_BUTTON(menu_button), menu);
	g_object_unref(menu);
	gtk_box_append(GTK_BOX(box), menu_button);
	for (i = 0; i < purposes->n_values; i++) {
		GtkWidget *entry = gtk_entry_new();
		const gchar *name = purposes->values[i].value_nick;

		gtk_entry_set_input_purpose(GTK_ENTRY(entry), purposes->values[i].value);
		gtk_entry_set_placeholder_text(GTK_ENTRY(entry), name);
		gtk_accessible_update_property(GTK_ACCESSIBLE(entry), GTK_ACCESSIBLE_PROPERTY_LABEL, name, -1);
		g_signal_connect(entry, "changed", G_CALLBACK(on_changed), NULL);
		gtk_box_append(GTK_BOX(box), entry);
	}
	g_type_class_unref(purposes);
	if (g_strcmp0(g_getenv("TEST"), "group") == 0) {
		g_object_unref(g_object_ref_sink(box));
		box = make_group_page();
	}
	gtk_window_set_child(GTK_WINDOW(window), box);
	gtk_window_present(GTK_WINDOW(window));
	on_changed(NULL, NULL);
	if (g_strcmp0(g_getenv("TEST"), "closed") == 0)
		open_closed_folder(GTK_WINDOW(window));
}

/* Draws a line for each script; the state has the number of characters that no
 * font has, and the fonts that were taken. */
static void
draw_fonts(void)
{
	static const struct { const gchar *name, *text; } lines[] = {
		{ "latin", "Hello, \303\204pfel" },
		{ "arabic", "\331\205\330\261\330\255\330\250\330\247" },
		{ "chinese", "\344\275\240\345\245\275\344\270\226\347\225\214" },
		{ "emoji", "\360\237\230\200" },
	};
	cairo_surface_t *surface = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 400, 320);
	cairo_t *cr = cairo_create(surface);
	const gchar *dir = g_get_user_data_dir();
	gchar *png = g_build_filename(dir, "fonts.png", NULL);
	gchar *path = g_build_filename(dir, "fonts.ini", NULL);
	GKeyFile *state = g_key_file_new();
	guint i;

	cairo_set_source_rgb(cr, 1, 1, 1);
	cairo_paint(cr);
	cairo_set_source_rgb(cr, 0, 0, 0);
	for (i = 0; i < G_N_ELEMENTS(lines); i++) {
		PangoLayout *layout = pango_cairo_create_layout(cr);
		PangoFontDescription *font = pango_font_description_from_string("Sans 36");
		PangoLayoutIter *iter;
		PangoLayoutRun *run;
		gchar *missing;

		pango_layout_set_font_description(layout, font);
		pango_layout_set_text(layout, lines[i].text, -1);
		iter = pango_layout_get_iter(layout);
		run = pango_layout_iter_get_run_readonly(iter);
		if (run != NULL) {
			PangoFontDescription *used = pango_font_describe(run->item->analysis.font);

			g_key_file_set_string(state, "fonts", lines[i].name, pango_font_description_get_family(used));
			pango_font_description_free(used);
		}
		pango_layout_iter_free(iter);
		missing = g_strconcat("missing-", lines[i].name, NULL);
		g_key_file_set_integer(state, "fonts", missing, pango_layout_get_unknown_glyphs_count(layout));
		g_free(missing);
		cairo_move_to(cr, 20, 10 + 75 * i);
		pango_cairo_show_layout(cr, layout);
		pango_font_description_free(font);
		g_object_unref(layout);
	}
	g_mkdir_with_parents(dir, 0700);
	cairo_surface_write_to_png(surface, png);
	g_key_file_save_to_file(state, path, NULL);
	g_key_file_unref(state);
	g_free(path);
	g_free(png);
	cairo_destroy(cr);
	cairo_surface_destroy(surface);
}

int
main(
	int	argc,
	char	**argv
)
{
	const gchar *test = g_getenv("TEST");
	GtkApplication *app;
	int status;

	if (g_strcmp0(test, "fail") == 0)
		return 1;
	if (g_strcmp0(test, "late") == 0) {
		gtk_init();
		return 3;
	}
	if (g_strcmp0(test, "fonts") == 0)
		draw_fonts();
	app = gtk_application_new("org.libreios.gtktest", G_APPLICATION_DEFAULT_FLAGS);
	g_signal_connect(app, "activate", G_CALLBACK(on_activate), NULL);
	status = g_application_run(G_APPLICATION(app), argc, argv);
	g_object_unref(app);
	return status;
}
