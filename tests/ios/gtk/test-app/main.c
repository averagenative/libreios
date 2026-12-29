/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* TEST=fail returns 1 before GTK starts, TEST=late returns 3 after gtk_init()
 * without a window. Otherwise: an entry for each purpose, a menu that is longer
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
	gtk_window_set_child(GTK_WINDOW(window), box);
	gtk_window_present(GTK_WINDOW(window));
	on_changed(NULL, NULL);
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
	app = gtk_application_new("org.libreios.gtktest", G_APPLICATION_DEFAULT_FLAGS);
	g_signal_connect(app, "activate", G_CALLBACK(on_activate), NULL);
	status = g_application_run(G_APPLICATION(app), argc, argv);
	g_object_unref(app);
	return status;
}
