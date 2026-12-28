/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* probe.m - an app that writes down what reaches it, to test the runner
 *
 * It stands in for a GTK app: one view that takes touches and text itself, no
 * accessibility tree, and a run loop inside a timer that never returns. The
 * lower half of the window is the "text field".
 */

#import <UIKit/UIKit.h>

@interface Probe : UIView <UIKeyInput>
@property (nonatomic, strong) NSMutableDictionary *state;
@property (nonatomic, strong) NSMutableSet<UITouch *> *touches;
@property (nonatomic, strong) NSMutableString *text;
@property (nonatomic) CGPoint start;
@property (nonatomic) NSTimeInterval began;
@property (nonatomic) CGFloat spread;
@end

@implementation Probe

- (BOOL)canBecomeFirstResponder { return YES; }
- (BOOL)accessibilityElementsHidden { return YES; }
- (BOOL)hasText { return self.text.length > 0; }
- (UITextAutocapitalizationType)autocapitalizationType { return UITextAutocapitalizationTypeNone; }

- (void)set:(NSDictionary *)values
{
	NSString *folder = [NSHomeDirectory() stringByAppendingPathComponent:@"Library/Application Support/data"];
	NSMutableString *lines = [NSMutableString string];

	[self.state addEntriesFromDictionary:values];
	for (NSString *key in self.state)
		[lines appendFormat:@"%@=%@\n", key, self.state[key]];
	[NSFileManager.defaultManager createDirectoryAtPath:folder withIntermediateDirectories:YES attributes:nil error:NULL];
	[lines writeToFile:[folder stringByAppendingPathComponent:@"ui-state"] atomically:YES
		encoding:NSUTF8StringEncoding error:NULL];
}

- (void)insertText:(NSString *)text
{
	[self.text appendString:text];
	[self set:@{ @"text": self.text }];
}

- (void)deleteBackward
{
	if (self.text.length > 0)
		[self.text deleteCharactersInRange:NSMakeRange(self.text.length - 1, 1)];
	[self set:@{ @"text": self.text }];
}

- (void)layoutSubviews
{
	[super layoutSubviews];
	[self set:@{ @"width": @(self.bounds.size.width), @"height": @(self.bounds.size.height) }];
}

- (void)traitCollectionDidChange:(UITraitCollection *)previous
{
	[super traitCollectionDidChange:previous];
	[self set:@{ @"dark": @(self.traitCollection.userInterfaceStyle == UIUserInterfaceStyleDark) }];
}

- (CGFloat)distance
{
	NSArray<UITouch *> *two = self.touches.allObjects;
	CGPoint a = [two[0] locationInView:nil], b = [two[1] locationInView:nil];

	return hypot(a.x - b.x, a.y - b.y);
}

- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
	CGPoint p = [touches.anyObject locationInView:nil];

	if (self.touches.count == 0) {
		self.start = p;
		self.began = event.timestamp;
		[self set:@{ @"x": @(p.x), @"y": @(p.y), @"fingers": @0 }];
	}
	[self.touches unionSet:touches];
	[self set:@{ @"fingers": @(MAX([self.state[@"fingers"] unsignedIntegerValue], self.touches.count)) }];
	if (self.touches.count == 2)
		self.spread = [self distance];
}

- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
	if (self.touches.count == 2)
		[self set:@{ @"scale": @([self distance] / self.spread) }];
}

- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
	CGPoint p = [touches.anyObject locationInView:nil];
	NSTimeInterval seconds = event.timestamp - self.began;

	[self.touches minusSet:touches];
	if (self.touches.count > 0)
		return;
	[self set:@{ @"touches": @([self.state[@"touches"] intValue] + 1), @"taps": @(touches.anyObject.tapCount),
		@"end_x": @(p.x), @"end_y": @(p.y), @"seconds": @(seconds),
		@"speed": @(hypot(p.x - self.start.x, p.y - self.start.y) / MAX(seconds, 0.001)) }];
	/* a finger of a pinch can count as a tap: the keyboard must not open then */
	if (touches.anyObject.tapCount == 1 && [self.state[@"fingers"] intValue] == 1) {
		if (p.y > self.bounds.size.height / 2)
			[self becomeFirstResponder];
		else
			[self resignFirstResponder];
	}
}

- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
	[self.touches minusSet:touches];
	[self set:@{ @"cancelled": @([self.state[@"cancelled"] intValue] + 1) }];
}

@end

@interface ProbeDelegate : UIResponder <UIApplicationDelegate>
@property (nonatomic, strong) UIWindow *window;
@end

@implementation ProbeDelegate

- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options
{
	Probe *probe = [[Probe alloc] initWithFrame:UIScreen.mainScreen.bounds];
	NSNotificationCenter *center = NSNotificationCenter.defaultCenter;

	probe.state = [NSMutableDictionary dictionary];
	probe.touches = [NSMutableSet set];
	probe.text = [NSMutableString string];
	probe.multipleTouchEnabled = YES;
	probe.backgroundColor = UIColor.systemTealColor;
	self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
	self.window.rootViewController = [UIViewController new];
	self.window.rootViewController.view = probe;
	[self.window makeKeyAndVisible];
	[probe set:@{ @"touches": @0, @"active": @1,
		@"dark": @(probe.traitCollection.userInterfaceStyle == UIUserInterfaceStyleDark) }];
	[center addObserverForName:UIKeyboardDidShowNotification object:nil queue:nil usingBlock:^(NSNotification *note) {
		[probe set:@{ @"keyboard_top": @([note.userInfo[UIKeyboardFrameEndUserInfoKey] CGRectValue].origin.y) }];
	}];
	[center addObserverForName:UIApplicationDidEnterBackgroundNotification object:nil queue:nil
		usingBlock:^(NSNotification *note) { [probe set:@{ @"active": @0 }]; }];
	[center addObserverForName:UIApplicationWillEnterForegroundNotification object:nil queue:nil
		usingBlock:^(NSNotification *note) { [probe set:@{ @"active": @1 }]; }];
	[NSTimer scheduledTimerWithTimeInterval:0 repeats:NO block:^(NSTimer *timer) {
		for (;;)
			CFRunLoopRunInMode(kCFRunLoopDefaultMode, 1, true);
	}];
	return YES;
}

@end

int
main(
	int	argc,
	char	**argv
)
{
	@autoreleasepool {
		return UIApplicationMain(argc, argv, nil, NSStringFromClass([ProbeDelegate class]));
	}
}
