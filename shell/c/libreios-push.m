/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* libreios-push.m - see libreios-push.h. iOS tells the delegate of the app,
 * which finds the two functions at the end here by their names (notify.m). */

#include "libreios-push.h"

#import <UIKit/UIKit.h>
#import <UserNotifications/UserNotifications.h>

/* messages that wait for a handler; more would only be a program without one */
#define MAX_WAITING 20

typedef struct {
	gchar *message;
	gboolean touched;
} Waiting;

static GList *asking;	/* of GTask */
static GQueue waiting = G_QUEUE_INIT;
static LibreiosPushFunc handler;
static gpointer handler_data;

void libreios_push_deliver_token(const gchar *token, const gchar *problem);
void libreios_push_deliver_message(const gchar *message, gboolean touched);

static void
answered(
	GTask		*task,
	BOOL		allowed,
	NSError		*error
)
{
	if (g_task_return_error_if_cancelled(task)) {
		g_object_unref(task);
	} else if (error != nil && !([error.domain isEqualToString:UNErrorDomain] &&
	    error.code == UNErrorCodeNotificationsNotAllowed)) {
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "iOS did not ask for notifications: %s",
			error.localizedDescription.UTF8String);
		g_object_unref(task);
	} else if (!allowed) {
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED,
			"Notifications are not allowed; Settings can change it");
		g_object_unref(task);
	} else {
		asking = g_list_append(asking, task);
		[UIApplication.sharedApplication registerForRemoteNotifications];
	}
}

void
libreios_push_get_token_async(
	GCancellable		*cancellable,
	GAsyncReadyCallback	callback,
	gpointer		user_data
)
{
	GTask *task = g_task_new(NULL, cancellable, callback, user_data);
	NSArray *modes = [NSBundle.mainBundle objectForInfoDictionaryKey:@"UIBackgroundModes"];

	g_task_set_source_tag(task, libreios_push_get_token_async);
	if (![modes containsObject:@"remote-notification"]) {
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "app.push is not in libreios.yaml");
		g_object_unref(task);
		return;
	}
	[UNUserNotificationCenter.currentNotificationCenter
		requestAuthorizationWithOptions:UNAuthorizationOptionAlert | UNAuthorizationOptionSound | UNAuthorizationOptionBadge
		completionHandler:^(BOOL allowed, NSError *error) {
		dispatch_async(dispatch_get_main_queue(), ^{ answered(task, allowed, error); });
	}];
}

gchar *
libreios_push_get_token_finish(
	GAsyncResult	*result,
	GError		**error
)
{
	g_return_val_if_fail(g_task_is_valid(result, NULL), NULL);
	return g_task_propagate_pointer(G_TASK(result), error);
}

void
libreios_push_set_handler(
	LibreiosPushFunc	function,
	gpointer		user_data
)
{
	Waiting *next;

	handler = function;
	handler_data = user_data;
	while (handler != NULL && (next = g_queue_pop_head(&waiting)) != NULL) {
		handler(next->message, next->touched, handler_data);
		g_free(next->message);
		g_free(next);
	}
}

gchar *
libreios_push_get_group_dir(void)
{
	NSString *group = [NSBundle.mainBundle objectForInfoDictionaryKey:@"LibreiosGroup"];
	NSURL *dir = group != nil ?
		[NSFileManager.defaultManager containerURLForSecurityApplicationGroupIdentifier:group] : nil;

	return g_strdup(dir.fileSystemRepresentation);
}

void
libreios_push_deliver_token(
	const gchar	*token,
	const gchar	*problem
)
{
	GList *tasks = asking;
	GList *l;

	asking = NULL;
	for (l = tasks; l != NULL; l = l->next) {
		if (token != NULL)
			g_task_return_pointer(l->data, g_strdup(token), g_free);
		else
			g_task_return_new_error(l->data, G_IO_ERROR, G_IO_ERROR_FAILED, "Apple gave no token: %s", problem);
		g_object_unref(l->data);
	}
	g_list_free(tasks);
}

void
libreios_push_deliver_message(
	const gchar	*message,
	gboolean	 touched
)
{
	Waiting *next;

	if (handler != NULL) {
		handler(message, touched, handler_data);
		return;
	}
	if (g_queue_get_length(&waiting) >= MAX_WAITING)
		return;
	next = g_new0(Waiting, 1);
	next->message = g_strdup(message);
	next->touched = touched;
	g_queue_push_tail(&waiting, next);
}
