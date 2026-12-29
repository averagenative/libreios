/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* libreios-record.h - sound from the microphone
 *
 * GTK plays sound but does not record it. Link "libreios-record"
 * (pkg-config), and say in app.microphone of libreios.yaml what the program
 * records, one sentence: iOS shows it when it asks the person.
 *
 * There is one recording at a time. Call the functions on the main thread.
 */

#ifndef LIBREIOS_RECORD_H
#define LIBREIOS_RECORD_H

#include <gio/gio.h>

G_BEGIN_DECLS

/**
 * libreios_record_async:
 * @path: the file to write, AAC in MPEG-4 (".m4a"); an older one is replaced
 * @cancellable: (nullable): stops the start, not the recording
 * @callback: called when the recording runs or could not start
 * @user_data: for @callback
 *
 * Asks the person at the first call, then records until
 * libreios_record_stop(), a phone call, or until the app leaves the screen.
 */
void libreios_record_async(const gchar *path, GCancellable *cancellable,
	GAsyncReadyCallback callback, gpointer user_data);

/**
 * libreios_record_finish:
 * @result: what the callback got
 * @error: %G_IO_ERROR_PERMISSION_DENIED when the person refused, now or
 *   before; only Settings can change that. %G_IO_ERROR_BUSY during another
 *   recording. %G_IO_ERROR_NOT_SUPPORTED without app.microphone.
 *
 * Returns: %TRUE when the recording runs
 */
gboolean libreios_record_finish(GAsyncResult *result, GError **error);

/**
 * libreios_record_get_active:
 *
 * Returns: %FALSE before the start and after the end, whatever ended it
 */
gboolean libreios_record_get_active(void);

/**
 * libreios_record_get_time:
 *
 * Returns: the seconds that were recorded, also after the end
 */
gdouble libreios_record_get_time(void);

/**
 * libreios_record_stop:
 *
 * Ends the recording; the file is complete afterwards. It does nothing when
 * there is none.
 */
void libreios_record_stop(void);

G_END_DECLS

#endif /* LIBREIOS_RECORD_H */
