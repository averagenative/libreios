/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* helper.m - the process that iOS starts for a message, before it shows it.
 * The text comes from libreios_push_helper() of the program, <libreios-push.h>. */

#import <UserNotifications/UserNotifications.h>

#include <dlfcn.h>
#include <stdlib.h>

typedef char *(*HelperFunc)(const char *message, const char *group_dir);

@interface LiPushHelper : UNNotificationServiceExtension
@end

@implementation LiPushHelper {
	void (^_show)(UNNotificationContent *);
	UNNotificationContent *_content;
}

/* Once: the program's answer and the end of the time can come together. */
- (void)show:(UNNotificationContent *)content
{
	void (^show)(UNNotificationContent *);

	@synchronized (self) {
		show = _show;
		_show = nil;
	}
	if (show != nil)
		show(content);
}

static NSString *
string_of(NSDictionary *answer, NSString *key)
{
	id value = answer[key];

	return [value isKindOfClass:NSString.class] && [value length] > 0 ? value : nil;
}

- (UNNotificationContent *)contentFor:(UNNotificationContent *)content
{
	NSBundle *bundle = NSBundle.mainBundle;
	/* App.app/PlugIns/Notify.appex */
	NSString *app = bundle.bundlePath.stringByDeletingLastPathComponent.stringByDeletingLastPathComponent;
	NSURL *group = [NSFileManager.defaultManager containerURLForSecurityApplicationGroupIdentifier:
		[bundle objectForInfoDictionaryKey:@"LibreiosGroup"]];
	NSData *data = [NSJSONSerialization isValidJSONObject:content.userInfo] ?
		[NSJSONSerialization dataWithJSONObject:content.userInfo options:0 error:NULL] : nil;
	NSString *message = data != nil ? [[NSString alloc] initWithData:data encoding:NSUTF8StringEncoding] : nil;
	UNMutableNotificationContent *changed = [content mutableCopy];
	NSDictionary *answer;
	HelperFunc helper;
	void *program;
	char *text;

	if (group == nil || message == nil)
		return content;
	setenv("HOME", NSHomeDirectory().fileSystemRepresentation, 1);
	setenv("SSL_CERT_FILE", [app stringByAppendingPathComponent:@"cacert.pem"].fileSystemRepresentation, 1);
	program = dlopen([app stringByAppendingPathComponent:@"Frameworks/Program.framework/Program"].fileSystemRepresentation,
		RTLD_LAZY | RTLD_LOCAL);
	helper = program != NULL ? (HelperFunc)dlsym(program, "libreios_push_helper") : NULL;
	if (helper == NULL) {
		NSLog(@"libreios: cannot open the program: %s", dlerror());
		return content;
	}
	text = helper(message.UTF8String, group.fileSystemRepresentation);
	if (text == NULL)
		return content;
	answer = [NSJSONSerialization JSONObjectWithData:[NSData dataWithBytesNoCopy:text length:strlen(text)]
		options:0 error:NULL];
	if (![answer isKindOfClass:NSDictionary.class])
		return content;
	changed.title = string_of(answer, @"title") ?: changed.title;
	changed.subtitle = string_of(answer, @"subtitle") ?: changed.subtitle;
	changed.body = string_of(answer, @"body") ?: changed.body;
	changed.threadIdentifier = string_of(answer, @"thread") ?: changed.threadIdentifier;
	return changed;
}

- (void)didReceiveNotificationRequest:(UNNotificationRequest *)request
	withContentHandler:(void (^)(UNNotificationContent *))show
{
	NSThread *thread;

	@synchronized (self) {
		_show = show;
		_content = request.content;
	}
	thread = [[NSThread alloc] initWithBlock:^{
		[self show:[self contentFor:request.content]];
	}];
	/* the 512 kB of other threads are few for C */
	thread.stackSize = 2 * 1024 * 1024;
	[thread start];
}

- (void)serviceExtensionTimeWillExpire
{
	[self show:_content];
}

@end
