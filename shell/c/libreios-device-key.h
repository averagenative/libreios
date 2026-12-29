/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* libreios-device-key.h - Face ID, and a key of the phone
 *
 * A program has a small secret, such as the key of its database, and the
 * person must not type a password for it:
 *
 *   libreios_device_key_seal_async(window, "store", "Unlock Notes", secret, NULL, on_sealed, data);
 *   libreios_device_key_open_async(window, "store", "Unlock Notes", sealed, NULL, on_opened, data);
 *
 * The program keeps the sealed bytes in a file. A key in the Secure Enclave
 * opens them, and it never leaves that. When the phone has a passcode, iOS
 * asks for Face ID or Touch ID each time, or for the passcode instead. On a
 * phone without one it asks for nothing; the program seals the secret again
 * when "outdated" says that there is a passcode now.
 *
 * The functions, the answers and the errors are those of
 * libredroid-device-key.h, so a program for both needs little more than
 * another name. One thing differs: sealing asks for nobody here.
 *
 * Use one alias for one secret. Two secrets under one alias can be swapped in
 * the files of the app, and nothing notices.
 *
 * WARNING: when the person turns the passcode off, iOS destroys the key
 * (G_IO_ERROR_NOT_FOUND). It is not in a backup, and not on a new phone. Have
 * another way to get the secret, or data that the program can lose.
 * G_IO_ERROR_INVALID_DATA is something else: there is a key, but it does not
 * open these bytes. They are damaged, or their own key is gone and a newer one
 * has its place.
 *
 * Link "libreios-device-key" (pkg-config), and say in app.face_id of
 * libreios.yaml what the program uses it for, one sentence: iOS shows it.
 */

#ifndef LIBREIOS_DEVICE_KEY_H
#define LIBREIOS_DEVICE_KEY_H

#include <gio/gio.h>

G_BEGIN_DECLS

/**
 * libreios_device_key_seal_async:
 * @window: (nullable) (type GObject): the window of the program; the callback
 *   gets it
 * @alias: the name of the key, such as "store"; it is made at first use
 * @title: what iOS says when it asks, such as "Unlock Notes"
 * @secret: what to seal; a few kilobytes at most. It is not wiped
 * @cancellable: (nullable): a #GCancellable
 * @callback: called with the answer
 * @user_data: data for @callback
 *
 * Seals @secret. Replace the old file in one step, as g_file_set_contents()
 * does, before you open the new bytes: opening them can end the older copy.
 */
void libreios_device_key_seal_async(gpointer window, const gchar *alias, const gchar *title,
	GBytes *secret, GCancellable *cancellable, GAsyncReadyCallback callback, gpointer user_data);

/**
 * libreios_device_key_open_async:
 * @window: (nullable) (type GObject): the window of the program
 * @alias: the name that the secret was sealed with
 * @title: what iOS says when it asks
 * @sealed: the sealed secret
 * @cancellable: (nullable): a #GCancellable; it does not close the question
 * @callback: called with the answer
 * @user_data: data for @callback
 *
 * Opens @sealed. While the app is not in front, iOS cannot ask: the question
 * then waits until it is.
 */
void libreios_device_key_open_async(gpointer window, const gchar *alias, const gchar *title,
	GBytes *sealed, GCancellable *cancellable, GAsyncReadyCallback callback, gpointer user_data);

/**
 * libreios_device_key_finish:
 * @window: (nullable) (type GObject): the window of the request
 * @result: what the callback got
 * @outdated: (out) (optional): whether an opened secret should be sealed
 *   again: its key asks for nobody, and the phone has a passcode now
 * @error: %G_IO_ERROR_CANCELLED when the person or iOS closed the question,
 *   %G_IO_ERROR_NOT_FOUND when the key is gone, so that nothing opens the
 *   secret again, %G_IO_ERROR_INVALID_DATA when the sealed secret is damaged
 *   or a newer key has the place of its own, %G_IO_ERROR_NOT_SUPPORTED
 *   without app.face_id
 *
 * Returns: (transfer full) (nullable): the sealed or the opened secret; its
 *   memory is wiped when it is freed
 */
GBytes *libreios_device_key_finish(gpointer window, GAsyncResult *result,
	gboolean *outdated, GError **error);

G_END_DECLS

#endif /* LIBREIOS_DEVICE_KEY_H */
