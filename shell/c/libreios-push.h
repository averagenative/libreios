/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* libreios-push.h - messages that a server sends to a GTK app through Apple
 *
 * Link "libreios-push" (pkg-config), and set "push: development" or "push:
 * production" under app in libreios.yaml; the provisioning profile must allow
 * push. The program gives its token to its own server. That server talks to
 * Apple, with a key that must never be in an app.
 *
 * Call the functions on the main thread.
 */

#ifndef LIBREIOS_PUSH_H
#define LIBREIOS_PUSH_H

#include <gio/gio.h>
#include <gmodule.h>

G_BEGIN_DECLS

/**
 * libreios_push_get_token_async:
 * @cancellable: (nullable)
 * @callback: called with the token, or why there is none
 * @user_data: for @callback
 *
 * Asks the person to allow notifications at the first call. The token can
 * change: ask for it at each start.
 */
void libreios_push_get_token_async(GCancellable *cancellable,
	GAsyncReadyCallback callback, gpointer user_data);

/**
 * libreios_push_get_token_finish:
 * @result: what the callback got
 * @error: %G_IO_ERROR_PERMISSION_DENIED when the person refused, now or
 *   before. %G_IO_ERROR_NOT_SUPPORTED without app.push.
 *
 * Returns: the token in hexadecimal; free it with g_free(). It is a secret
 *   between the app and its server: do not log it.
 */
gchar *libreios_push_get_token_finish(GAsyncResult *result, GError **error);

/**
 * LibreiosPushFunc:
 * @message: the whole message, a JSON object with "aps" and what the server added
 * @touched: %TRUE when the person touched its notification
 * @user_data: from libreios_push_set_handler()
 *
 * A message with "content-available": 1 comes here also while the app is in the
 * background. The program then has about 20 seconds before iOS stops it again.
 * Any other message comes when the app is in front, or when it is touched. iOS
 * shows none while the app is in front: make a GNotification if it should.
 */
typedef void (*LibreiosPushFunc)(const gchar *message, gboolean touched, gpointer user_data);

/**
 * libreios_push_set_handler:
 * @handler: (nullable): gets each message
 * @user_data: for @handler
 *
 * Messages that came before, one that started the app for example, are
 * delivered at once.
 */
void libreios_push_set_handler(LibreiosPushFunc handler, gpointer user_data);

/**
 * libreios_push_helper:
 * @message: the whole message, a JSON object, as for LibreiosPushFunc
 * @group_dir: the directory that the app and its helper share
 *
 * A function that the program defines, for "app.push_helper" in
 * libreios.yaml: it writes the text of a message on the phone, so that
 * neither the server nor Apple reads it. The server sets "mutable-content": 1
 * and an alert, which iOS shows when this takes too long or fails.
 *
 * iOS calls it before it shows the message, also while the phone is locked
 * and the app is not running. It runs in a process of its own, on a thread of
 * its own and without main(): it has no windows and none of the app's files
 * and secrets, only @group_dir (see libreios_push_get_group_dir()). It may
 * block for about 25 seconds, and has very little memory (24 MB in all).
 *
 * Returns: (nullable): a JSON object with "title", "subtitle", "body" and
 *   "thread", each a string and each optional, made with g_malloc(); %NULL
 *   leaves the message as it came
 */
G_MODULE_EXPORT gchar *libreios_push_helper(const gchar *message, const gchar *group_dir);

/**
 * libreios_push_get_group_dir:
 *
 * The directory of "app.group" in libreios.yaml, for the app. Its files can be
 * read while the phone is locked, once it was unlocked after a restart: put
 * there only what the helper needs.
 *
 * Returns: (nullable): the directory, or %NULL without a group; free it with
 *   g_free()
 */
gchar *libreios_push_get_group_dir(void);

G_END_DECLS

#endif /* LIBREIOS_PUSH_H */
