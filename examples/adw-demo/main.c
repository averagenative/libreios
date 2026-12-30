/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* main.c - a libadwaita program with a list and a page beside it. On a narrow
 * screen the page is shown in place of the list. It writes what happened to
 * state.ini in its data directory, for the tests. */

#include <adwaita.h>

static GKeyFile *state;

static void
note(
	const gchar	*key,
	const gchar	*value
)
{
	gchar *path = g_build_filename(g_get_user_data_dir(), "state.ini", NULL);

	g_mkdir_with_parents(g_get_user_data_dir(), 0700);
	g_key_file_set_string(state, "demo", key, value);
	g_key_file_save_to_file(state, path, NULL);
	g_free(path);
}

static GtkWidget *
page_new(
	const gchar	*title,
	const gchar	*icon,
	const gchar	*text,
	AdwToastOverlay	**toasts
);

static void
on_toast(
	GtkButton	*button,
	gpointer	 toasts
)
{
	(void)button;
	adw_toast_overlay_add_toast(toasts, adw_toast_new("This is a toast"));
	note("toast", "shown");
}

static void
on_row(
	GtkListBox	*list,
	GtkListBoxRow	*row,
	gpointer	 split
)
{
	static const gchar *const icons[] = { "mail-unread-symbolic", "starred-symbolic", "user-trash-symbolic" };
	const gchar *title = adw_preferences_row_get_title(ADW_PREFERENCES_ROW(row));
	AdwToastOverlay *toasts;
	GtkWidget *content = page_new(title, icons[gtk_list_box_row_get_index(row) % G_N_ELEMENTS(icons)],
		"The page is beside the list, or in place of it.", &toasts);

	(void)list;
	adw_navigation_split_view_set_content(split, adw_navigation_page_new(content, title));
	adw_navigation_split_view_set_show_content(split, TRUE);
	note("page", title);
}

static void
on_collapsed(
	GObject		*split,
	GParamSpec	*pspec,
	gpointer	 user_data
)
{
	(void)pspec;
	(void)user_data;
	note("layout", adw_navigation_split_view_get_collapsed(ADW_NAVIGATION_SPLIT_VIEW(split)) ? "narrow" : "wide");
}

static void
on_show_content(
	GObject		*split,
	GParamSpec	*pspec,
	gpointer	 user_data
)
{
	(void)pspec;
	(void)user_data;
	note("content", adw_navigation_split_view_get_show_content(ADW_NAVIGATION_SPLIT_VIEW(split)) ? "yes" : "no");
}

static void
on_switch(
	GObject		*row,
	GParamSpec	*pspec,
	gpointer	 user_data
)
{
	(void)pspec;
	(void)user_data;
	note("switch", adw_switch_row_get_active(ADW_SWITCH_ROW(row)) ? "on" : "off");
}

static void
on_save(
	AdwButtonRow *row,
	gpointer      data
){
	(void)row;
	(void)data;
	note("saved", "yes");
}

static void
on_preferences(
	GSimpleAction	*action,
	GVariant	*parameter,
	gpointer	 app
)
{
	AdwDialog *dialog = adw_preferences_dialog_new();
	GtkWidget *page = adw_preferences_page_new();
	GtkWidget *group = adw_preferences_group_new();
	GtkWidget *row = adw_switch_row_new();
	GtkWidget *entry = adw_entry_row_new();
	GtkWidget *save = adw_button_row_new();
	GtkWidget *more = adw_preferences_page_new();
	GtkWidget *others = adw_preferences_group_new();
	GtkWidget *size = adw_spin_row_new_with_range(1, 9, 1);

	(void)action;
	(void)parameter;
	adw_preferences_group_set_title(ADW_PREFERENCES_GROUP(group), "Things to set");
	adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), "A switch");
	adw_preferences_row_set_title(ADW_PREFERENCES_ROW(entry), "Your name");
	g_signal_connect(row, "notify::active", G_CALLBACK(on_switch), NULL);
	adw_preferences_group_add(ADW_PREFERENCES_GROUP(group), row);
	adw_preferences_group_add(ADW_PREFERENCES_GROUP(group), entry);
	adw_preferences_row_set_title(ADW_PREFERENCES_ROW(save), "Save");
	g_signal_connect(save, "activated", G_CALLBACK(on_save), NULL);
	adw_preferences_group_add(ADW_PREFERENCES_GROUP(group), save);
	adw_preferences_page_add(ADW_PREFERENCES_PAGE(page), ADW_PREFERENCES_GROUP(group));
	adw_preferences_page_set_title(ADW_PREFERENCES_PAGE(page), "General");
	adw_preferences_page_set_icon_name(ADW_PREFERENCES_PAGE(page), "preferences-system-symbolic");
	adw_preferences_dialog_add(ADW_PREFERENCES_DIALOG(dialog), ADW_PREFERENCES_PAGE(page));
	adw_preferences_row_set_title(ADW_PREFERENCES_ROW(size), "A size");
	adw_preferences_group_add(ADW_PREFERENCES_GROUP(others), size);
	adw_preferences_page_add(ADW_PREFERENCES_PAGE(more), ADW_PREFERENCES_GROUP(others));
	adw_preferences_page_set_title(ADW_PREFERENCES_PAGE(more), "Sizes");
	adw_preferences_page_set_icon_name(ADW_PREFERENCES_PAGE(more), "zoom-in-symbolic");
	adw_preferences_dialog_add(ADW_PREFERENCES_DIALOG(dialog), ADW_PREFERENCES_PAGE(more));
	adw_dialog_present(dialog, GTK_WIDGET(gtk_application_get_active_window(app)));
	note("dialog", "shown");
}

static GtkWidget *
page_new(
	const gchar	*title,
	const gchar	*icon,
	const gchar	*text,
	AdwToastOverlay	**toasts
)
{
	GtkWidget *view = adw_toolbar_view_new();
	GtkWidget *status = adw_status_page_new();
	GtkWidget *button = gtk_button_new_with_label("Show a toast");
	GtkWidget *overlay = adw_toast_overlay_new();

	*toasts = ADW_TOAST_OVERLAY(overlay);
	adw_status_page_set_title(ADW_STATUS_PAGE(status), title);
	adw_status_page_set_icon_name(ADW_STATUS_PAGE(status), icon);
	adw_status_page_set_description(ADW_STATUS_PAGE(status), text);
	gtk_widget_set_halign(button, GTK_ALIGN_CENTER);
	gtk_widget_add_css_class(button, "pill");
	gtk_widget_add_css_class(button, "suggested-action");
	g_signal_connect(button, "clicked", G_CALLBACK(on_toast), overlay);
	adw_status_page_set_child(ADW_STATUS_PAGE(status), button);
	adw_toast_overlay_set_child(ADW_TOAST_OVERLAY(overlay), status);
	adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(view), adw_header_bar_new());
	adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(view), overlay);
	return view;
}

static void
on_activate(
	GtkApplication	*app,
	gpointer	 user_data
)
{
	static const gchar *const titles[] = { "Inbox", "Favourites", "Bin" };
	GtkWidget *window = adw_application_window_new(app);
	GtkWidget *split = adw_navigation_split_view_new();
	GtkWidget *view = adw_toolbar_view_new();
	GtkWidget *header = adw_header_bar_new();
	GtkWidget *menu = gtk_button_new_from_icon_name("preferences-system-symbolic");
	GtkWidget *list = gtk_list_box_new();
	AdwToastOverlay *toasts;
	AdwBreakpoint *breakpoint;
	GValue collapsed = G_VALUE_INIT;
	guint i;

	(void)user_data;
	gtk_actionable_set_action_name(GTK_ACTIONABLE(menu), "app.preferences");
	adw_header_bar_pack_end(ADW_HEADER_BAR(header), menu);
	gtk_widget_add_css_class(list, "navigation-sidebar");
	gtk_list_box_set_selection_mode(GTK_LIST_BOX(list), GTK_SELECTION_NONE);
	for (i = 0; i < G_N_ELEMENTS(titles); i++) {
		GtkWidget *row = adw_action_row_new();

		adw_preferences_row_set_title(ADW_PREFERENCES_ROW(row), titles[i]);
		adw_action_row_set_subtitle(ADW_ACTION_ROW(row), "Touch to open");
		gtk_list_box_row_set_activatable(GTK_LIST_BOX_ROW(row), TRUE);
		adw_action_row_add_suffix(ADW_ACTION_ROW(row), gtk_image_new_from_icon_name("go-next-symbolic"));
		gtk_list_box_append(GTK_LIST_BOX(list), row);
	}
	g_signal_connect(list, "row-activated", G_CALLBACK(on_row), split);
	adw_toolbar_view_add_top_bar(ADW_TOOLBAR_VIEW(view), header);
	adw_toolbar_view_set_content(ADW_TOOLBAR_VIEW(view), list);
	adw_navigation_split_view_set_sidebar(ADW_NAVIGATION_SPLIT_VIEW(split), adw_navigation_page_new(view, "Mail"));
	adw_navigation_split_view_set_content(ADW_NAVIGATION_SPLIT_VIEW(split),
		adw_navigation_page_new(page_new("Nothing open", "mail-read-symbolic", "Choose something.", &toasts), "Nothing"));
	g_signal_connect(split, "notify::collapsed", G_CALLBACK(on_collapsed), NULL);
	g_signal_connect(split, "notify::show-content", G_CALLBACK(on_show_content), NULL);

	breakpoint = adw_breakpoint_new(adw_breakpoint_condition_parse("max-width: 500sp"));
	g_value_init(&collapsed, G_TYPE_BOOLEAN);
	g_value_set_boolean(&collapsed, TRUE);
	adw_breakpoint_add_setter(breakpoint, G_OBJECT(split), "collapsed", &collapsed);
	adw_application_window_add_breakpoint(ADW_APPLICATION_WINDOW(window), breakpoint);

	gtk_widget_set_size_request(window, 300, 200);
	gtk_window_set_title(GTK_WINDOW(window), "Adwaita demo");
	adw_application_window_set_content(ADW_APPLICATION_WINDOW(window), split);
	gtk_window_present(GTK_WINDOW(window));
	note("window", "shown");
}

int
main(
	int	 argc,
	char	*argv[]
)
{
	static const GActionEntry actions[] = {
		{ "preferences", on_preferences, NULL, NULL, NULL, { 0 } }
	};
	AdwApplication *app;
	int status;

	state = g_key_file_new();
	app = adw_application_new("org.libreios.adwdemo", G_APPLICATION_DEFAULT_FLAGS);
	g_action_map_add_action_entries(G_ACTION_MAP(app), actions, G_N_ELEMENTS(actions), app);
	g_signal_connect(app, "activate", G_CALLBACK(on_activate), NULL);
	status = g_application_run(G_APPLICATION(app), argc, argv);
	g_object_unref(app);
	g_key_file_unref(state);
	return status;
}
