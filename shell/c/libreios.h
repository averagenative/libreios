/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* libreios.h - the permissions of iOS
 *
 * A program asks for a permission when it first needs it:
 *
 *   libreios_request_permission_async(window, "camera", NULL, on_camera, data);
 *
 * iOS asks the person the first time; later calls answer at once. Link
 * "libreios" (pkg-config), and say in libreios.yaml what the program does with
 * it, one sentence that iOS shows: app.camera or app.microphone.
 *
 * The functions, the names and the errors are those of libredroid.h.
 */

#ifndef LIBREIOS_H
#define LIBREIOS_H

#include <gio/gio.h>

G_BEGIN_DECLS

/**
 * libreios_request_permission_async:
 * @window: (nullable) (type GObject): the window of the program; the callback
 *   gets it
 * @name: "camera" or "microphone"
 * @cancellable: (nullable): a #GCancellable; it does not close the question
 * @callback: called with the answer
 * @user_data: data for @callback
 *
 * Asks for a permission of libreios.yaml. Call it on the main thread.
 */
void libreios_request_permission_async(gpointer window, const gchar *name,
	GCancellable *cancellable, GAsyncReadyCallback callback, gpointer user_data);

/**
 * libreios_request_permission_finish:
 * @window: (nullable) (type GObject): the window of the request
 * @result: what the callback got
 * @error: %G_IO_ERROR_PERMISSION_DENIED when the person refused, now or
 *   before; only Settings can change that. %G_IO_ERROR_INVALID_ARGUMENT when
 *   libreios.yaml does not have the permission
 *
 * Returns: %TRUE when the program has the permission
 */
gboolean libreios_request_permission_finish(gpointer window, GAsyncResult *result, GError **error);

G_END_DECLS

#endif /* LIBREIOS_H */
