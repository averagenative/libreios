/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* gtk.m - the app around a GTK program
 *
 * UIKit and GTK share the main thread. A timer of the run loop calls the
 * program's main(), which returns when the program ends; loop.m keeps UIKit
 * running inside of it. A timer, not dispatch_async(): a block on the main
 * queue that does not return stops the whole queue.
 *
 * libreios.plist in the bundle has the settings; "libreios build" writes it.
 */

#import "loop.h"
#import "notify.h"
#import "program.h"

#include <dlfcn.h>
#include <gio/gio.h>
#include <signal.h>
#include <stdlib.h>

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@property (nonatomic, strong) UIWindow *window;
@end

/* A window of an iPad, for an app with app.windows: several. The backend of GTK
 * looks for the UIWindow that is made here. */
@interface SceneDelegate : UIResponder <UIWindowSceneDelegate>
@property (nonatomic, strong) UIWindow *window;
@end

@implementation AppDelegate

/* Below the windows of the program: seen until the first one, and when the
 * start fails. */
- (void)showProblem:(NSString *)text
{
	UILabel *label = [[UILabel alloc] initWithFrame:CGRectInset(self.window.bounds, 24, 24)];

	label.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
	label.numberOfLines = 0;
	label.textAlignment = NSTextAlignmentCenter;
	label.font = [UIFont preferredFontForTextStyle:UIFontTextStyleBody];
	label.text = text;
	[self.window.rootViewController.view addSubview:label];
}

- (BOOL)programHasWindow
{
	for (UIScene *scene in UIApplication.sharedApplication.connectedScenes)
		if ([scene isKindOfClass:UIWindowScene.class])
			for (UIWindow *window in ((UIWindowScene *)scene).windows)
				if (window != self.window && !window.hidden && window.windowLevel == UIWindowLevelNormal)
					return YES;
	return NO;
}

/* libreios_tls_init(), for a program that is linked with it */
- (void)startTLS:(void *)library
{
	void (*load)(GIOModule *) = (void (*)(GIOModule *))dlsym(library, "g_io_openssl_load");
	__typeof__(g_tls_file_database_new) *open_database = dlsym(library, "g_tls_file_database_new");
	__typeof__(g_tls_backend_get_default) *get_backend = dlsym(library, "g_tls_backend_get_default");
	__typeof__(g_tls_backend_set_default_database) *set_database =
		dlsym(library, "g_tls_backend_set_default_database");
	GTlsDatabase *database;

	if (load == NULL || open_database == NULL || get_backend == NULL || set_database == NULL)
		return;
	load(NULL);
	/* without the certificates no connection is made; none is unverified */
	database = open_database(getenv("SSL_CERT_FILE"), NULL);
	if (database == NULL)
		NSLog(@"libreios: cannot read the certificates");
	else
		set_database(get_backend(), database);
}

- (void)runProgram:(NSString *)name
{
	void *library;
	LiMainFunc function;
	char *argv[2] = { NULL, NULL };
	BOOL seen;
	int status;

	li_program_set_directories();
	function = li_program_open(&library);
	if (function == NULL) {
		[self showProblem:@"The app could not start."];
		return;
	}
	if (!li_loop_install(library)) {
		NSLog(@"libreios: the program does not export GLib's main loop");
		[self showProblem:@"The app could not start."];
		return;
	}
	li_notify_set_library(library);
	[self startTLS:library];
	argv[0] = strdup(name.UTF8String);
	status = function(1, argv);
	seen = [self programHasWindow];
	NSLog(@"libreios: main() returned %d", status);
	if (seen)
		exit(status);
	[self showProblem:[NSString stringWithFormat:@"The program ended with status %d.", status]];
}

/* The program starts with its first window; the others are for the backend of GTK */
- (UIWindow *)windowForScene:(UIWindowScene *)scene
{
	NSDictionary *settings = [NSDictionary dictionaryWithContentsOfURL:
		[NSBundle.mainBundle URLForResource:@"libreios" withExtension:@"plist"]];
	UIWindow *window = [[UIWindow alloc] initWithWindowScene:scene];

	window.rootViewController = [UIViewController new];
	window.rootViewController.view.backgroundColor = li_color_from_hex(settings[@"background"]);
	[window makeKeyAndVisible];
	if (self.window == nil) {
		self.window = window;
		[self startProgram:settings[@"program"]];
	}
	return window;
}

- (void)startProgram:(NSString *)name
{
	NSTimer *timer = [NSTimer timerWithTimeInterval:0 repeats:NO block:^(NSTimer *fired) {
		[self runProgram:name];
	}];

	[NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
}

- (UISceneConfiguration *)application:(UIApplication *)application
	configurationForConnectingSceneSession:(UISceneSession *)session options:(UISceneConnectionOptions *)options
{
	UISceneConfiguration *configuration =
		[UISceneConfiguration configurationWithName:nil sessionRole:session.role];

	configuration.delegateClass = SceneDelegate.class;
	return configuration;
}

- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options
{
	NSDictionary *settings = [NSDictionary dictionaryWithContentsOfURL:
		[NSBundle.mainBundle URLForResource:@"libreios" withExtension:@"plist"]];

	li_notify_install();
	if ([NSBundle.mainBundle objectForInfoDictionaryKey:@"UIApplicationSceneManifest"] != nil)
		return YES;
	self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
	self.window.rootViewController = [UIViewController new];
	self.window.rootViewController.view.backgroundColor = li_color_from_hex(settings[@"background"]);
	[self.window makeKeyAndVisible];
	[self startProgram:settings[@"program"]];
	return YES;
}

- (void)application:(UIApplication *)application didRegisterForRemoteNotificationsWithDeviceToken:(NSData *)token
{
	li_notify_token(token, nil);
}

- (void)application:(UIApplication *)application didFailToRegisterForRemoteNotificationsWithError:(NSError *)error
{
	li_notify_token(nil, error);
}

- (void)application:(UIApplication *)application didReceiveRemoteNotification:(NSDictionary *)info
	fetchCompletionHandler:(void (^)(UIBackgroundFetchResult))done
{
	li_notify_message(info, done);
}

@end

@implementation SceneDelegate

- (void)scene:(UIScene *)scene willConnectToSession:(UISceneSession *)session options:(UISceneConnectionOptions *)options
{
	if ([scene isKindOfClass:UIWindowScene.class])
		self.window = [(AppDelegate *)UIApplication.sharedApplication.delegate windowForScene:(UIWindowScene *)scene];
}

@end

int
main(
	int	argc,
	char	**argv
)
{
	signal(SIGPIPE, SIG_IGN);
	@autoreleasepool {
		return UIApplicationMain(argc, argv, nil, NSStringFromClass([AppDelegate class]));
	}
}
