/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* A window with the last message that a server sent, and a helper that writes
 * the text of one that has only a "secret" */

#include <gtk/gtk.h>
#include <libreios-push.h>
#include <string.h>

static GKeyFile *state;

/* In the helper's process, without main(). The word is from the app's window:
 * a real program keeps a key there. */
gchar *
libreios_push_helper(
	const gchar	*message,
	const gchar	*group_dir
)
{
	gchar *path = g_build_filename(group_dir, "word", NULL);
	gchar *word = NULL;
	gchar *answer = NULL;

	if (strstr(message, "\"secret\"") != NULL && g_file_get_contents(path, &word, NULL, NULL))
		answer = g_strdup_printf("{\"title\": \"Opened\", \"body\": \"The word is %s\"}", word);
	g_free(word);
	g_free(path);
	return answer;
}

static void
share_word(void)
{
	gchar *dir = libreios_push_get_group_dir();
	gchar *path;

	if (dir == NULL)
		return;
	path = g_build_filename(dir, "word", NULL);
	g_file_set_contents(path, "heron", -1, NULL);
	g_free(path);
	g_free(dir);
}

/* for tests/ios; never the token itself */
static void
note(
	const gchar	*key,
	const gchar	*value
)
{
	gchar *path = g_build_filename(g_get_user_data_dir(), "state.ini", NULL);

	g_key_file_set_string(state, "push", key, value);
	g_mkdir_with_parents(g_get_user_data_dir(), 0700);
	g_key_file_save_to_file(state, path, NULL);
	g_free(path);
}

static void
on_message(
	const gchar	*message,
	gboolean	 touched,
	gpointer	 label
)
{
	static guint count;
	gchar *number = g_strdup_printf("%u", ++count);

	gtk_label_set_text(GTK_LABEL(label), message);
	note("message", message);
	note("touched", touched ? "yes" : "no");
	note("count", number);
	g_free(number);
}

static void
on_token(
	GObject		*source,
	GAsyncResult	*result,
	gpointer	 label
)
{
	GError *error = NULL;
	gchar *token = libreios_push_get_token_finish(result, &error);

	(void)source;
	if (token != NULL) {
		/* a program sends it to its server here */
		gtk_label_set_text(GTK_LABEL(label), "This phone has a token.");
		note("token", "yes");
		/* only when asked for, to try it with the script "send" */
		if (g_getenv("PUSH_DEMO_PRINT_TOKEN") != NULL)
			g_print("token %s\n", token);
	} else {
		gtk_label_set_text(GTK_LABEL(label), error->message);
		note("token", g_error_matches(error, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED) ? "refused" : error->message);
		g_error_free(error);
	}
	g_free(token);
}

static void
on_activate(
	GtkApplication	*app,
	gpointer	 user_data
)
{
	GtkWindow *window = gtk_application_get_active_window(app);
	GtkWidget *box, *token, *message;

	(void)user_data;
	if (window != NULL) {
		gtk_window_present(window);
		return;
	}
	box = gtk_box_new(GTK_ORIENTATION_VERTICAL, 24);
	token = gtk_label_new("Asking for a token");
	message = gtk_label_new("No message yet");
	gtk_label_set_wrap(GTK_LABEL(token), TRUE);
	gtk_label_set_wrap(GTK_LABEL(message), TRUE);
	gtk_label_set_wrap_mode(GTK_LABEL(message), PANGO_WRAP_WORD_CHAR);
	gtk_widget_set_vexpand(message, TRUE);
	gtk_box_append(GTK_BOX(box), token);
	gtk_box_append(GTK_BOX(box), message);
	window = GTK_WINDOW(gtk_application_window_new(app));
	gtk_window_set_title(window, "Push demo");
	gtk_window_set_child(window, box);
	gtk_window_present(window);
	share_word();
	note("window", "shown");
	libreios_push_set_handler(on_message, message);
	libreios_push_get_token_async(NULL, on_token, token);
}

int
main(
	int	argc,
	char	**argv
)
{
	GtkApplication *app = gtk_application_new("org.libreios.pushdemo", G_APPLICATION_DEFAULT_FLAGS);
	int status;

	state = g_key_file_new();
	g_signal_connect(app, "activate", G_CALLBACK(on_activate), NULL);
	status = g_application_run(G_APPLICATION(app), argc, argv);
	g_object_unref(app);
	g_key_file_unref(state);
	return status;
}
