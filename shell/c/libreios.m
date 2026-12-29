/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* libreios.m - see libreios.h */

#import "libreios.h"

#import <AVFoundation/AVFoundation.h>

static gboolean
drop(gpointer task)
{
	g_object_unref(task);
	return G_SOURCE_REMOVE;
}

/* The last reference to the window can be that of the task, and GTK frees it
 * only in its own thread. */
static void
release(GTask *task)
{
	GSource *source = g_idle_source_new();

	g_source_set_callback(source, drop, task, NULL);
	g_source_attach(source, g_task_get_context(task));
	g_source_unref(source);
}

void
libreios_request_permission_async(
	gpointer		window,
	const gchar		*name,
	GCancellable		*cancellable,
	GAsyncReadyCallback	callback,
	gpointer		user_data
)
{
	NSDictionary<NSString *, NSArray *> *known = @{
		@"camera": @[ @"NSCameraUsageDescription", AVMediaTypeVideo ],
		@"microphone": @[ @"NSMicrophoneUsageDescription", AVMediaTypeAudio ],
	};
	NSArray<NSString *> *about;
	GTask *task;

	g_return_if_fail(window == NULL || G_IS_OBJECT(window));
	g_return_if_fail(name != NULL);
	task = g_task_new(window, cancellable, callback, user_data);
	g_task_set_source_tag(task, libreios_request_permission_async);
	g_task_set_task_data(task, g_strdup(name), g_free);
	about = known[@(name)];
	/* iOS ends a program that asks without its sentence */
	if (about == nil || [NSBundle.mainBundle objectForInfoDictionaryKey:about[0]] == nil) {
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT,
			"libreios.yaml does not have the permission \"%s\"", name);
		g_object_unref(task);
		return;
	}
	if (g_task_return_error_if_cancelled(task)) {
		g_object_unref(task);
		return;
	}
	/* the answer comes on some thread; the task brings it to the caller's */
	[AVCaptureDevice requestAccessForMediaType:about[1] completionHandler:^(BOOL allowed) {
		if (allowed)
			g_task_return_boolean(task, TRUE);
		else
			g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED,
				"The person did not allow \"%s\"; Settings can change it",
				(const gchar *)g_task_get_task_data(task));
		release(task);
	}];
}

gboolean
libreios_request_permission_finish(
	gpointer	window,
	GAsyncResult	*result,
	GError		**error
)
{
	g_return_val_if_fail(g_task_is_valid(result, window), FALSE);
	return g_task_propagate_boolean(G_TASK(result), error);
}
