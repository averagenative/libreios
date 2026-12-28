/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* notify.m - what the person does with the program's notifications. GLib shows
 * them (giosnotificationbackend.m) and runs their actions. */

#import "notify.h"

#import <Foundation/Foundation.h>
#import <UserNotifications/UserNotifications.h>

#include <dlfcn.h>
#include <glib.h>

/* the program may be starting: it has this long to register its application */
#define PATIENCE 60

static gboolean (*activate)(const char *action);

static void
run_action(
	NSString	*action,
	NSDate		*until
)
{
	if (activate != NULL && activate(action.UTF8String))
		return;
	if (until.timeIntervalSinceNow < 0) {
		NSLog(@"libreios: the program did not take the notification");
		return;
	}
	[NSRunLoop.mainRunLoop addTimer:[NSTimer timerWithTimeInterval:0.1 repeats:NO block:^(NSTimer *timer) {
		run_action(action, until);
	}] forMode:NSRunLoopCommonModes];
}

@interface LiNotifyDelegate : NSObject <UNUserNotificationCenterDelegate>
@end

@implementation LiNotifyDelegate

/* As on a desktop, the program decides what to show, also while it is in front */
- (void)userNotificationCenter:(UNUserNotificationCenter *)center
	willPresentNotification:(UNNotification *)notification
	withCompletionHandler:(void (^)(UNNotificationPresentationOptions))done
{
	done(UNNotificationPresentationOptionBanner | UNNotificationPresentationOptionList |
		UNNotificationPresentationOptionSound);
}

- (void)userNotificationCenter:(UNUserNotificationCenter *)center
	didReceiveNotificationResponse:(UNNotificationResponse *)response
	withCompletionHandler:(void (^)(void))done
{
	NSDictionary *actions = response.notification.request.content.userInfo[@"gnotification"];
	NSString *key = response.actionIdentifier;

	/* not when it was only dismissed */
	if (![key isEqualToString:UNNotificationDismissActionIdentifier]) {
		if ([key isEqualToString:UNNotificationDefaultActionIdentifier])
			key = @"default";
		run_action([actions isKindOfClass:NSDictionary.class] ? actions[key] : nil,
			[NSDate dateWithTimeIntervalSinceNow:PATIENCE]);
	}
	done();
}

@end

void
li_notify_install(void)
{
	static LiNotifyDelegate *delegate;

	delegate = [LiNotifyDelegate new];
	UNUserNotificationCenter.currentNotificationCenter.delegate = delegate;
}

void
li_notify_set_library(void *library)
{
	activate = (gboolean (*)(const char *))dlsym(library, "g_ios_notification_activate");
}
