/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#import "ui.h"
#import <UIKit/UIKit.h>

#include <stdatomic.h>

static void (*write_log)(const gchar *line);
static UIWindow *window;
static UIViewController *sheet;

@interface Counted : NSObject
@end

static atomic_int n_counted;

@implementation Counted
- (instancetype)init { atomic_fetch_add(&n_counted, 1); return [super init]; }
- (void)dealloc { atomic_fetch_sub(&n_counted, 1); }
@end

@interface Caller : UIView
@property (nonatomic) UiFunc func;
@property (nonatomic) gpointer data;
@property (nonatomic, strong) CADisplayLink *link;
@end

@implementation Caller

- (void)call
{
	UiFunc func = self.func;

	self.func = NULL;
	[self.link invalidate];
	self.link = nil;
	if (func != NULL)
		func(self.data);
}

- (void)layoutSubviews { [super layoutSubviews]; [self call]; }

@end

static Caller *caller;

@interface List : UIViewController <UITableViewDataSource, UITableViewDelegate>
@end

@implementation List

- (void)viewDidLoad
{
	UITableView *table = [[UITableView alloc] initWithFrame:self.view.bounds];

	[super viewDidLoad];
	table.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
	table.dataSource = self;
	table.delegate = self;
	table.accessibilityIdentifier = @"list";
	[self.view addSubview:table];
	caller = [[Caller alloc] initWithFrame:CGRectMake(0, 0, 1, 1)];
	[self.view addSubview:caller];
}

- (NSInteger)tableView:(UITableView *)table numberOfRowsInSection:(NSInteger)section { return 500; }

- (UITableViewCell *)tableView:(UITableView *)table cellForRowAtIndexPath:(NSIndexPath *)path
{
	UITableViewCell *cell = [table dequeueReusableCellWithIdentifier:@"row"] ?:
		[[UITableViewCell alloc] initWithStyle:UITableViewCellStyleDefault reuseIdentifier:@"row"];

	cell.textLabel.text = [NSString stringWithFormat:@"Row %ld", (long)path.row];
	return cell;
}

/* what a scroll does; a timer that UIKit runs only while it tracks a touch */
static guint n_moves;
static guint n_tracking;
static CFTimeInterval last_move;
static CFTimeInterval longest_move;
static NSString *scroll_mode;
static NSTimer *tracking_timer;

- (void)scrollViewDidScroll:(UIScrollView *)view
{
	CFTimeInterval now = CACurrentMediaTime();

	if (n_moves++ > 0)
		longest_move = MAX(longest_move, now - last_move);
	last_move = now;
	scroll_mode = NSRunLoop.currentRunLoop.currentMode;
}

- (void)scrolled:(UIScrollView *)view how:(const char *)how
{
	char *line = g_strdup_printf("scroll: %s at %.0f, %u moves, longest pause %.0f ms, "
		"%u ticks of a 10 ms tracking timer, mode %s", how, view.contentOffset.y, n_moves, longest_move * 1000,
		n_tracking, scroll_mode.UTF8String);

	write_log(line);
	g_free(line);
	n_moves = n_tracking = 0;
	longest_move = 0;
}

- (void)scrollViewWillBeginDragging:(UIScrollView *)view
{
	if (tracking_timer == nil) {
		tracking_timer = [NSTimer timerWithTimeInterval:0.01 repeats:YES block:^(NSTimer *t) { n_tracking++; }];
		[NSRunLoop.mainRunLoop addTimer:tracking_timer forMode:UITrackingRunLoopMode];
	}
	n_moves = n_tracking = 0;
	longest_move = 0;
	write_log("scroll: drag begins");
}
- (void)scrollViewDidEndDragging:(UIScrollView *)view willDecelerate:(BOOL)more
{
	[self scrolled:view how:more ? "drag ends, rolls on" : "drag ends"];
}
- (void)scrollViewDidEndDecelerating:(UIScrollView *)view { [self scrolled:view how:"stopped"]; }

@end

const gchar *
ui_from_name(UiFrom from)
{
	static const gchar *const names[] = { "main queue", "timer", "display link", "run loop block", "layout" };

	return names[from];
}

void
ui_start(void (*log)(const gchar *line))
{
	NSDictionary *names = @{
		UIApplicationDidBecomeActiveNotification: @"active",
		UIApplicationWillResignActiveNotification: @"inactive",
		UIApplicationDidEnterBackgroundNotification: @"background",
		UIApplicationWillEnterForegroundNotification: @"foreground",
		UIApplicationWillTerminateNotification: @"terminate"
	};

	write_log = log;
	for (NSString *name in names)
		[NSNotificationCenter.defaultCenter addObserverForName:name object:nil queue:nil
			usingBlock:^(NSNotification *n) {
				write_log([@"app: " stringByAppendingString:names[name]].UTF8String);
			}];
	window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
	window.rootViewController = [List new];
	[window makeKeyAndVisible];
}

void
ui_call(
	UiFrom		from,
	guint		delay,
	UiFunc		func,
	gpointer	data
)
{
	dispatch_time_t when = dispatch_time(DISPATCH_TIME_NOW, (int64_t)delay * NSEC_PER_MSEC);

	if (from == UI_FROM_MAIN_QUEUE) {
		dispatch_after(when, dispatch_get_main_queue(), ^{ func(data); });
		return;
	}
	if (from == UI_FROM_TIMER) {
		[NSTimer scheduledTimerWithTimeInterval:delay / 1000.0 repeats:NO block:^(NSTimer *t) { func(data); }];
		return;
	}
	dispatch_after(when, dispatch_get_global_queue(QOS_CLASS_USER_INTERACTIVE, 0), ^{
		CFRunLoopPerformBlock(CFRunLoopGetMain(), kCFRunLoopCommonModes, ^{
			if (from == UI_FROM_BLOCK) {
				func(data);
				return;
			}
			caller.func = func;
			caller.data = data;
			if (from == UI_FROM_LAYOUT) {
				[caller setNeedsLayout];
				return;
			}
			caller.link = [CADisplayLink displayLinkWithTarget:caller selector:@selector(call)];
			[caller.link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
		});
		CFRunLoopWakeUp(CFRunLoopGetMain());
	});
}

void
ui_run_loop(guint milliseconds)
{
	CFRunLoopRunInMode(kCFRunLoopDefaultMode, milliseconds / 1000.0, false);
}

void
ui_sheet(
	gboolean	show,
	UiFunc		done,
	gpointer	data
)
{
	if (!show) {
		[sheet dismissViewControllerAnimated:YES completion:^{ done(data); }];
		return;
	}
	sheet = [List new];
	sheet.modalPresentationStyle = UIModalPresentationPageSheet;
	[window.rootViewController presentViewController:sheet animated:YES completion:^{ done(data); }];
}

void
ui_stop_run_loop(gpointer data)
{
	CFRunLoopStop(CFRunLoopGetMain());
}

void
ui_log_gaps(void)
{
	static CFTimeInterval last;

	[NSRunLoop.mainRunLoop addTimer:[NSTimer timerWithTimeInterval:0.01 repeats:YES block:^(NSTimer *t) {
		CFTimeInterval now = CACurrentMediaTime();

		if (last != 0 && now - last > 0.05) {
			char *line = g_strdup_printf("UIKit timer: gap of %.0f ms", (now - last) * 1000);

			write_log(line);
			g_free(line);
		}
		last = now;
	}] forMode:NSRunLoopCommonModes];
}

void
ui_rotate(gboolean landscape)
{
	UIWindowSceneGeometryPreferencesIOS *wish = [[UIWindowSceneGeometryPreferencesIOS alloc]
		initWithInterfaceOrientations:landscape ? UIInterfaceOrientationMaskLandscapeRight : UIInterfaceOrientationMaskPortrait];

	[window.windowScene requestGeometryUpdateWithPreferences:wish errorHandler:^(NSError *error) {
		write_log([@"rotation refused: " stringByAppendingString:error.localizedDescription].UTF8String);
	}];
}

gchar *
ui_state(void)
{
	return g_strdup_printf("%s %.0fx%.0f",
		UIApplication.sharedApplication.applicationState == UIApplicationStateActive ? "active" :
		UIApplication.sharedApplication.applicationState == UIApplicationStateInactive ? "inactive" : "background",
		window.bounds.size.width, window.bounds.size.height);
}

void
ui_autorelease(guint n)
{
	while (n-- > 0)
		CFAutorelease(CFBridgingRetain([Counted new]));
}

gint
ui_autoreleased(void)
{
	return atomic_load(&n_counted);
}
