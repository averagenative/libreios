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
/* of libreios-push, when the program has it */
static void (*deliver_token)(const char *token, const char *problem);
static void (*deliver_message)(const char *message, gboolean touched);
/* from the time before the program has its library */
static NSMutableArray<void (^)(void)> *early;
static BOOL has_library;

/* seconds that a message in the background gives the program; iOS allows 30 */
#define BACKGROUND_TIME 20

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

static BOOL
is_push(UNNotification *notification)
{
	return [notification.request.trigger isKindOfClass:UNPushNotificationTrigger.class];
}

static void
deliver(
	NSDictionary	*info,
	BOOL		 touched
)
{
	NSData *json;
	NSString *text;

	if (!has_library) {
		if (early == nil)
			early = [NSMutableArray new];
		[early addObject:[^{ deliver(info, touched); } copy]];
		return;
	}
	if (deliver_message == NULL || ![NSJSONSerialization isValidJSONObject:info])
		return;
	json = [NSJSONSerialization dataWithJSONObject:info options:0 error:NULL];
	text = [[NSString alloc] initWithData:json encoding:NSUTF8StringEncoding];
	deliver_message(text.UTF8String, touched);
}

void
li_notify_token(
	NSData	*token,
	NSError	*error
)
{
	const unsigned char *bytes = token.bytes;
	NSMutableString *text = [NSMutableString new];
	NSUInteger i;

	if (deliver_token == NULL)
		return;
	for (i = 0; i < token.length; i++)
		[text appendFormat:@"%02x", bytes[i]];
	deliver_token(token != nil ? text.UTF8String : NULL, error.localizedDescription.UTF8String ?: "unknown");
}

void
li_notify_message(
	NSDictionary	*info,
	void		(^done)(UIBackgroundFetchResult)
)
{
	deliver(info, NO);
	[NSRunLoop.mainRunLoop addTimer:[NSTimer timerWithTimeInterval:BACKGROUND_TIME repeats:NO block:^(NSTimer *timer) {
		done(UIBackgroundFetchResultNewData);
	}] forMode:NSRunLoopCommonModes];
}

@interface LiNotifyDelegate : NSObject <UNUserNotificationCenterDelegate>
@end

@implementation LiNotifyDelegate

/* As on a desktop, the program decides what to show, also while it is in front:
 * iOS shows the program's own notifications, and gives it a server's message,
 * for which the program may make one. */
- (void)userNotificationCenter:(UNUserNotificationCenter *)center
	willPresentNotification:(UNNotification *)notification
	withCompletionHandler:(void (^)(UNNotificationPresentationOptions))done
{
	NSDictionary *info = notification.request.content.userInfo;

	/* the others come to li_notify_message() too */
	if (is_push(notification) && ![info[@"aps"][@"content-available"] isEqual:@1])
		deliver(info, NO);
	done(is_push(notification) ? UNNotificationPresentationOptionNone :
		UNNotificationPresentationOptionBanner | UNNotificationPresentationOptionList |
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
		if (is_push(response.notification))
			deliver(response.notification.request.content.userInfo, YES);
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
	deliver_token = (void (*)(const char *, const char *))dlsym(library, "libreios_push_deliver_token");
	deliver_message = (void (*)(const char *, gboolean))dlsym(library, "libreios_push_deliver_message");
	has_library = YES;
	for (void (^each)(void) in early)
		each();
	early = nil;
}
