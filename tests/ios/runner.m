/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* runner.m - drives an installed app with the steps of text files
 *
 * tests/ios/run builds and starts this. Each file is one XCTest case. The
 * steps are in README.md. Programs in the simulator can read and write the
 * files of the Mac, so this reads the steps, and the state file of the app,
 * from there. It appends one line for each file to $UI_OUT/results.
 */

#import <XCTest/XCTest.h>
#import <objc/runtime.h>
#include <notify.h>

static const NSTimeInterval kPatience = 5;

@interface Steps : XCTestCase
@property (nonatomic, strong) NSString *path;
@property (nonatomic, strong) NSString *step;
@property (nonatomic, strong) NSString *problem;
@property (nonatomic, strong) XCUIApplication *app;
@property (nonatomic, strong) NSString *identifier;
@property (nonatomic, strong) NSString *container;
@property (nonatomic, strong) NSString *stateFile;
@property (nonatomic) BOOL running;
@end

static NSString *
setting(NSString *name)
{
	return NSProcessInfo.processInfo.environment[name] ?: @"";
}

/* Not a plain sleep: XCTest hears on this run loop that the app has ended */
static void
pause_for(NSTimeInterval seconds)
{
	[NSRunLoop.currentRunLoop runUntilDate:[NSDate dateWithTimeIntervalSinceNow:seconds]];
}

@implementation Steps

+ (NSArray<NSInvocation *> *)testInvocations
{
	NSMutableArray *all = [NSMutableArray array];

	for (NSString *path in [setting(@"UI_STEPS") componentsSeparatedByString:@"\n"]) {
		SEL name = NSSelectorFromString([NSString stringWithFormat:@"test_%lu_%@", (unsigned long)all.count,
			path.lastPathComponent.stringByDeletingPathExtension]);
		NSInvocation *invocation;

		class_addMethod(self, name, imp_implementationWithBlock(^(Steps *test) { [test runFile:path]; }), "v@:");
		invocation = [NSInvocation invocationWithMethodSignature:[self instanceMethodSignatureForSelector:name]];
		invocation.selector = name;
		[all addObject:invocation];
	}
	return all;
}

- (NSString *)output:(NSString *)name
{
	return [setting(@"UI_OUT") stringByAppendingPathComponent:[NSString stringWithFormat:@"%@-%@",
		self.path.lastPathComponent.stringByDeletingPathExtension, name]];
}

- (void)report:(NSString *)line
{
	FILE *file = fopen([setting(@"UI_OUT") stringByAppendingPathComponent:@"results"].fileSystemRepresentation, "a");

	fprintf(file, "%s\n", line.UTF8String);
	fclose(file);
}

/* XCTest calls this for its own failures too, such as a tap without an app */
- (void)recordIssue:(XCTIssue *)issue
{
	if (self.problem == nil) {
		self.problem = [issue.compactDescription componentsSeparatedByString:@"\n"].firstObject;
		[self report:[NSString stringWithFormat:@"FAIL %@: %@", self.step, self.problem]];
		[self screenshot:@"failed"];
		[NSFileManager.defaultManager copyItemAtPath:[self.container stringByAppendingPathComponent:self.stateFile]
			toPath:[self output:@"failed-state"] error:NULL];
		/* what VoiceOver finds; the app may have ended */
		if (self.app.state == XCUIApplicationStateRunningForeground)
			[self.app.debugDescription writeToFile:[self output:@"failed-tree"] atomically:YES
				encoding:NSUTF8StringEncoding error:NULL];
	}
	[super recordIssue:issue];
}

/* Waits until ELEMENT stays in its place */
- (void)settle:(XCUIElement *)element
{
	CGRect before = CGRectNull;

	for (int i = 0; i < 20 && element.exists; i++) {
		CGRect now = element.frame;

		if (CGRectEqualToRect(before, now))
			return;
		before = now;
		pause_for(0.1);
	}
}

/* The pixels of a part of the screen, as 32 bits each */
- (NSData *)pixels:(CGRect)area
{
	UIImage *image = XCUIScreen.mainScreen.screenshot.image;
	CGFloat scale = image.scale;
	size_t width = area.size.width * scale, height = area.size.height * scale;
	NSMutableData *pixels = [NSMutableData dataWithLength:width * height * 4];
	CGColorSpaceRef space = CGColorSpaceCreateDeviceRGB();
	CGContextRef context = CGBitmapContextCreate(pixels.mutableBytes, width, height, 8, width * 4, space,
		(CGBitmapInfo)kCGImageAlphaPremultipliedLast);

	CGContextDrawImage(context, CGRectMake(-area.origin.x * scale,
		(area.origin.y + area.size.height - image.size.height) * scale,
		image.size.width * scale, image.size.height * scale), image.CGImage);
	CGContextRelease(context);
	CGColorSpaceRelease(space);
	return pixels;
}

/* Looks as often as it can: a wrong frame may be gone after a moment */
- (void)still:(CGRect)area seconds:(double)seconds
{
	NSDate *end = [NSDate dateWithTimeIntervalSinceNow:seconds];
	NSData *first = [self pixels:area];
	int changed = 0, count = 0;

	while (end.timeIntervalSinceNow > 0) {
		count++;
		if (![[self pixels:area] isEqualToData:first] && changed++ == 0)
			[self screenshot:@"not-still"];
	}
	XCTAssert(count > 0 && changed == 0, @"%d of %d pictures are different", changed, count);
}

- (void)screenshot:(NSString *)name
{
	[XCUIScreen.mainScreen.screenshot.PNGRepresentation
		writeToFile:[self output:[name stringByAppendingString:@".png"]] atomically:YES];
}

- (void)runFile:(NSString *)path
{
	NSString *text = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:NULL];
	NSDate *start = [NSDate date];
	int number = 0;

	self.continueAfterFailure = NO;
	self.path = path;
	self.step = path;
	self.stateFile = @"Library/Application Support/data/ui-state";
	XCTAssertNotNil(text, @"cannot read the file");
	for (NSString *raw in [text componentsSeparatedByString:@"\n"]) {
		NSString *line = [raw stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceCharacterSet];
		NSRange space = [line rangeOfString:@" "];

		number++;
		if (line.length == 0 || [line hasPrefix:@"#"])
			continue;
		self.step = [NSString stringWithFormat:@"%@:%d: %@", path.lastPathComponent, number, line];
		if (space.location == NSNotFound)
			[self run:line rest:@""];
		else
			[self run:[line substringToIndex:space.location] rest:[line substringFromIndex:space.location + 1]];
		if (self.running && self.app.state == XCUIApplicationStateNotRunning)
			XCTFail(@"the app has ended");
	}
	[self report:[NSString stringWithFormat:@"ok   %@ (%.1f s)", path.lastPathComponent, -start.timeIntervalSinceNow]];
}

- (void)tearDown
{
	if (XCUIDevice.sharedDevice.orientation != UIDeviceOrientationPortrait)
		XCUIDevice.sharedDevice.orientation = UIDeviceOrientationPortrait;
	[self.app terminate];
	[super tearDown];
}

/* The point at words @i and @i + 1, from the upper left corner of the window */
- (XCUICoordinate *)point:(NSArray<NSString *> *)words at:(NSUInteger)i
{
	return [[self.app coordinateWithNormalizedOffset:CGVectorMake(0, 0)]
		coordinateWithOffset:CGVectorMake(words[i].doubleValue, words[i + 1].doubleValue)];
}

- (XCUIElement *)keyboard { return self.app.keyboards.firstMatch; }

/* A keyboard below the edge of the screen still "exists" */
- (BOOL)keyboardShown
{
	return self.keyboard.exists && CGRectGetMinY(self.keyboard.frame) < CGRectGetMaxY(self.app.frame);
}

/* Until two pictures in a row are the same: iOS drops touches while it turns
 * the window or brings it back, and XCTest does not wait for that. An app that always moves
 * gets the full time. */
- (void)settle
{
	NSDate *end = [NSDate dateWithTimeIntervalSinceNow:kPatience];
	NSData *before = nil, *now = nil;

	do {
		pause_for(0.2);
		before = now;
		now = XCUIScreen.mainScreen.screenshot.PNGRepresentation;
	} while (![now isEqualToData:before] && end.timeIntervalSinceNow > 0);
}

- (void)needKeyboard
{
	[self expect:@"keyboard.shown = 1"];
	[self settle];
}

/* What "state.clicks", "window.width", "keyboard.top" stand for; other
 * words stand for themselves. */
- (NSString *)value:(NSString *)word
{
	if ([word hasPrefix:@"state."]) {
		NSString *path = [self.container stringByAppendingPathComponent:self.stateFile];
		NSString *text = [NSString stringWithContentsOfFile:path encoding:NSUTF8StringEncoding error:NULL];
		NSString *key = [[word substringFromIndex:6] stringByAppendingString:@"="];

		if (text == nil)
			return @"(no state file)";
		for (NSString *line in [text componentsSeparatedByString:@"\n"])
			if ([line hasPrefix:key])
				return [line substringFromIndex:key.length];
		return @"(not in the state file)";
	}
	if ([word isEqualToString:@"window.width"])
		return @(self.app.frame.size.width).stringValue;
	if ([word isEqualToString:@"window.height"])
		return @(self.app.frame.size.height).stringValue;
	if ([word isEqualToString:@"keyboard.shown"])
		return self.keyboardShown ? @"1" : @"0";
	if ([word isEqualToString:@"keyboard.top"])
		return self.keyboardShown ? @(CGRectGetMinY(self.keyboard.frame)).stringValue : @"(no keyboard)";
	return word;
}

static BOOL
is_number(
	NSString	*text,
	double		*number
)
{
	NSScanner *scanner = [NSScanner scannerWithString:text];

	return [scanner scanDouble:number] && scanner.atEnd;
}

static BOOL
compare(
	NSString	*left,
	NSString	*operator,
	NSString	*right
)
{
	double a, b;

	if (is_number(left, &a) && is_number(right, &b)) {
		if ([operator isEqualToString:@"<"])
			return a < b;
		if ([operator isEqualToString:@">"])
			return a > b;
		/* points are rounded to pixels */
		return (fabs(a - b) <= 0.5) == [operator isEqualToString:@"="];
	}
	if ([operator isEqualToString:@"="])
		return [left isEqualToString:right];
	/* a missing value is not "different", and has no order */
	return [operator isEqualToString:@"!="] && ![left hasPrefix:@"("] && ![left isEqualToString:right];
}

/* LEFT OPERATOR RIGHT, tried again until it is true or patience ends */
- (void)expect:(NSString *)rest
{
	NSArray<NSString *> *words = [rest componentsSeparatedByString:@" "];
	NSDate *end = [NSDate dateWithTimeIntervalSinceNow:kPatience];
	NSSet *operators = [NSSet setWithObjects:@"=", @"!=", @"<", @">", nil];
	NSString *left, *right;

	XCTAssert(words.count >= 3 && [operators containsObject:words[1]],
		@"expect needs: VALUE = VALUE, with =, !=, < or >");
	for (;;) {
		left = [self value:words[0]];
		right = [self value:[[words subarrayWithRange:NSMakeRange(2, words.count - 2)]
			componentsJoinedByString:@" "]];
		if (compare(left, words[1], right))
			return;
		if (end.timeIntervalSinceNow < 0)
			break;
		pause_for(0.1);
	}
	XCTFail(@"it is \"%@\", not %@ \"%@\"", left, words[1], right);
}

/* Taps the key of each letter, as a finger does. English keyboard. */
- (void)tapKeys:(NSString *)text
{
	NSUInteger i;

	for (i = 0; i < text.length; i++) {
		NSString *letter = [text substringWithRange:NSMakeRange(i, 1)];
		NSString *name = [letter isEqualToString:@" "] ? @"space" : letter;
		XCUIElement *key = self.keyboard.keys[name];

		if (!key.exists && ![letter.lowercaseString isEqualToString:letter.uppercaseString] &&
		    self.keyboard.keys[[letter isEqualToString:letter.lowercaseString] ?
			letter.uppercaseString : letter.lowercaseString].exists)
			[self.keyboard.buttons[@"shift"] tap];
		else if (!key.exists)
			[self.keyboard.keys[@"more"].firstMatch tap];
		/* the wait takes a second even when the key is there */
		XCTAssert(key.exists || [key waitForExistenceWithTimeout:2], @"the keyboard has no key \"%@\"", letter);
		[key tap];
	}
}

- (void)run:(NSString *)verb rest:(NSString *)rest
{
	NSDictionary<NSString *, NSNumber *> *numbers = @{ @"tap": @2, @"double-tap": @2, @"long-press": @3,
		@"drag": @4, @"flick": @4, @"wobble": @4, @"pinch": @1, @"wait": @1, @"still": @5,
		@"click": @2, @"right-click": @2, @"scroll": @4 };
	NSDictionary<NSString *, NSNumber *> *turns = @{ @"portrait": @(UIDeviceOrientationPortrait),
		@"landscape-left": @(UIDeviceOrientationLandscapeLeft),
		@"landscape-right": @(UIDeviceOrientationLandscapeRight) };
	NSArray<NSString *> *words = [rest componentsSeparatedByString:@" "];
	XCUIDevice *device = XCUIDevice.sharedDevice;
	double unused;

	if (numbers[verb] != nil) {
		XCTAssertEqual(words.count, numbers[verb].unsignedIntegerValue, @"wrong number of values");
		for (NSString *word in words)
			XCTAssert(is_number(word, &unused), @"\"%@\" is not a number", word);
	}
	XCTAssert(self.app != nil || [verb isEqualToString:@"app"], @"the first step must be: app ID");

	if ([verb isEqualToString:@"from-ios"] || [verb isEqualToString:@"before-ios"]) {
		/* the dialogs of iOS differ: NUMBER STEP */
		NSInteger ios = NSProcessInfo.processInfo.operatingSystemVersion.majorVersion;
		BOOL from = [verb isEqualToString:@"from-ios"];

		XCTAssert(words.count >= 2 && words[0].integerValue > 0, @"it needs a version and a step");
		if ((ios >= words[0].integerValue) == from)
			[self run:words[1] rest:[[words subarrayWithRange:NSMakeRange(2, words.count - 2)]
				componentsJoinedByString:@" "]];
	} else if ([verb isEqualToString:@"app"]) {
		self.running = NO;
		self.app = [[XCUIApplication alloc] initWithBundleIdentifier:rest];
		self.identifier = rest;
		self.container = setting([@"UI_DATA_" stringByAppendingString:rest]);
		XCTAssert(self.container.length > 0 || [rest hasPrefix:@"com.apple."], @"the app is not installed");
	} else if ([verb isEqualToString:@"state-file"]) {
		self.stateFile = rest;
	} else if ([verb isEqualToString:@"launch"]) {
		/* what an earlier run wrote must not pass a test */
		[NSFileManager.defaultManager removeItemAtPath:
			[self.container stringByAppendingPathComponent:self.stateFile] error:NULL];
		/* launch de: with the phone in German */
		self.app.launchArguments = rest.length > 0 ?
			@[@"-AppleLanguages", [NSString stringWithFormat:@"(%@)", rest]] : @[];
		[self.app launch];
		self.running = YES;
	} else if ([verb isEqualToString:@"end"]) {
		self.running = NO;
		[self.app terminate];
		XCTAssert([self.app waitForState:XCUIApplicationStateNotRunning timeout:kPatience], @"the app still runs");
	} else if ([verb isEqualToString:@"touch-to-end"]) {
		/* the program ends by itself, maybe before the touch is over */
		XCUIElement *element = [self.app descendantsMatchingType:XCUIElementTypeAny][rest].firstMatch;

		XCTAssert([element waitForExistenceWithTimeout:kPatience], @"it is not in the accessibility tree");
		self.running = NO;
		[[element coordinateWithNormalizedOffset:CGVectorMake(0.5, 0.5)] tap];
		XCTAssert([self.app waitForState:XCUIApplicationStateNotRunning timeout:kPatience], @"the app still runs");
	} else if ([verb isEqualToString:@"background"]) {
		[device pressButton:XCUIDeviceButtonHome];
		XCTAssert([self.app waitForState:XCUIApplicationStateRunningBackgroundSuspended timeout:kPatience] ||
			self.app.state == XCUIApplicationStateRunningBackground, @"the app is not in the background");
	} else if ([verb isEqualToString:@"return"]) {
		[self.app activate];
		XCTAssert([self.app waitForState:XCUIApplicationStateRunningForeground timeout:kPatience],
			@"the app did not come back");
		[self settle];
	} else if ([verb isEqualToString:@"tap"]) {
		[[self point:words at:0] tap];
	} else if ([verb isEqualToString:@"double-tap"]) {
		[[self point:words at:0] doubleTap];
	} else if ([verb isEqualToString:@"long-press"]) {
		[[self point:words at:0] pressForDuration:words[2].doubleValue];
	} else if ([verb isEqualToString:@"drag"]) {
		/* slow, and still at the end: nothing goes on by itself */
		[[self point:words at:0] pressForDuration:0.05 thenDragToCoordinate:[self point:words at:2]
			withVelocity:200 thenHoldForDuration:0.3];
	} else if ([verb isEqualToString:@"wobble"]) {
		/* a finger that rests, but not quite still */
		[[self point:words at:0] pressForDuration:0.05 thenDragToCoordinate:[self point:words at:2]
			withVelocity:100 thenHoldForDuration:1];
	} else if ([verb isEqualToString:@"lift"]) {
		/* rests until iOS lifts what is there, and carries it */
		[[self point:words at:0] pressForDuration:1.2 thenDragToCoordinate:[self point:words at:2]
			withVelocity:200 thenHoldForDuration:0.8];
	} else if ([verb isEqualToString:@"beside"]) {
		/* beside ICON: Split View of an iPad, with this app at the left */
		XCUIApplication *system = [[XCUIApplication alloc] initWithBundleIdentifier:@"com.apple.springboard"];
		XCUIElement *dots = system.buttons[[@"top-affordance:" stringByAppendingString:self.identifier]];
		XCUIElement *full = system.buttons[@"top-affordance-full-screen-button"];

		for (int i = 0; i < 2; i++) {
			XCTAssert([dots waitForExistenceWithTimeout:kPatience], @"no iPad, or the app is not in front");
			pause_for(1);
			[dots tap];
			XCTAssert([full waitForExistenceWithTimeout:kPatience], @"the menu of the window did not open");
			pause_for(1);
			if (full.selected)
				break;
			/* a split of an earlier test */
			[full tap];
			pause_for(2);
		}
		[system.buttons[@"top-affordance-split-view-button"] tap];
		pause_for(2);
		[system.icons[rest].firstMatch tap];
		pause_for(2);
	} else if ([verb isEqualToString:@"lift-to"]) {
		/* lift-to APP X Y X2 Y2: into another app beside this one */
		NSArray<NSString *> *points = [words subarrayWithRange:NSMakeRange(1, words.count - 1)];
		XCUIApplication *own = self.app;
		XCUICoordinate *from = [self point:points at:0], *to;

		self.app = [[XCUIApplication alloc] initWithBundleIdentifier:words[0]];
		to = [self point:points at:2];
		self.app = own;
		[from pressForDuration:1.2 thenDragToCoordinate:to withVelocity:200 thenHoldForDuration:0.8];
	} else if ([verb isEqualToString:@"flick"]) {
		[[self point:words at:0] pressForDuration:0 thenDragToCoordinate:[self point:words at:2]
			withVelocity:2000 thenHoldForDuration:0];
	} else if ([verb isEqualToString:@"pinch"]) {
		double scale = words[0].doubleValue;

		[self.app pinchWithScale:scale velocity:scale < 1 ? -1 : 1];
	} else if ([verb isEqualToString:@"keys"]) {
		[self needKeyboard];
		[self tapKeys:rest];
	} else if ([verb isEqualToString:@"env"]) {
		/* for the next launch: env NAME=VALUE */
		NSRange sign = [rest rangeOfString:@"="];
		NSMutableDictionary *environment = [self.app.launchEnvironment mutableCopy];

		XCTAssert(sign.location != NSNotFound, @"env needs NAME=VALUE");
		environment[[rest substringToIndex:sign.location]] = [rest substringFromIndex:NSMaxRange(sign)];
		self.app.launchEnvironment = environment;
	} else if ([verb isEqualToString:@"key"]) {
		/* a key of a hardware keyboard, after its modifiers: key command shift a.
		 * XCTest sends nothing for the delete key. */
		NSDictionary<NSString *, NSNumber *> *modifiers = @{ @"shift": @(XCUIKeyModifierShift),
			@"control": @(XCUIKeyModifierControl), @"option": @(XCUIKeyModifierOption),
			@"command": @(XCUIKeyModifierCommand) };
		NSDictionary<NSString *, NSString *> *names = @{ @"left": XCUIKeyboardKeyLeftArrow,
			@"right": XCUIKeyboardKeyRightArrow, @"up": XCUIKeyboardKeyUpArrow,
			@"down": XCUIKeyboardKeyDownArrow, @"tab": XCUIKeyboardKeyTab,
			@"return": XCUIKeyboardKeyReturn, @"escape": XCUIKeyboardKeyEscape,
			@"home": XCUIKeyboardKeyHome, @"end": XCUIKeyboardKeyEnd };
		XCUIKeyModifierFlags flags = 0;

		for (NSString *word in words)
			flags |= modifiers[word].unsignedIntegerValue;
		[self.app typeKey:names[words.lastObject] ?: words.lastObject modifierFlags:flags];
	} else if ([verb isEqualToString:@"click"]) {
		[[self point:words at:0] click];
	} else if ([verb isEqualToString:@"right-click"]) {
		[[self point:words at:0] rightClick];
	} else if ([verb isEqualToString:@"scroll"]) {
		[[self point:words at:0] scrollByDeltaX:words[2].doubleValue deltaY:words[3].doubleValue];
	} else if ([verb isEqualToString:@"delete"]) {
		[self needKeyboard];
		[self.keyboard.keys[@"delete"] tap];
	} else if ([verb isEqualToString:@"rotate"]) {
		XCTAssertNotNil(turns[rest], @"rotate needs portrait, landscape-left or landscape-right");
		device.orientation = turns[rest].integerValue;
		[self settle];
	} else if ([verb isEqualToString:@"appearance"]) {
		XCTAssert([rest isEqualToString:@"dark"] || [rest isEqualToString:@"light"], @"dark or light");
		device.appearance = [rest isEqualToString:@"dark"] ? XCUIDeviceAppearanceDark : XCUIDeviceAppearanceLight;
	} else if ([verb isEqualToString:@"still"]) {
		[self still:CGRectMake([words[0] doubleValue], [words[1] doubleValue],
			[words[2] doubleValue], [words[3] doubleValue]) seconds:[words[4] doubleValue]];
	} else if ([verb isEqualToString:@"screenshot"]) {
		[self screenshot:rest];
	} else if ([verb isEqualToString:@"tree"]) {
		[self.app.debugDescription writeToFile:[self output:[rest stringByAppendingString:@".txt"]]
			atomically:YES encoding:NSUTF8StringEncoding error:NULL];
	} else if ([verb isEqualToString:@"value"]) {
		/* what VoiceOver reads after the name: value NAME = TEXT */
		NSArray<NSString *> *sides = [rest componentsSeparatedByString:@" = "];
		XCUIElement *element;

		XCTAssert(sides.count == 2, @"value needs NAME = TEXT");
		element = [self.app descendantsMatchingType:XCUIElementTypeAny][sides[0]].firstMatch;
		XCTAssert([element waitForExistenceWithTimeout:kPatience], @"it is not in the accessibility tree");
		XCTAssertEqualObjects(([NSString stringWithFormat:@"%@", element.value]), sides[1]);
	} else if ([verb isEqualToString:@"see"]) {
		XCTAssert([[self.app descendantsMatchingType:XCUIElementTypeAny][rest].firstMatch
			waitForExistenceWithTimeout:kPatience], @"it is not in the accessibility tree");
	} else if ([verb isEqualToString:@"touch"] || [verb isEqualToString:@"answer"]) {
		/* a question of iOS itself is not in the app; a tap there makes XCTest allow it */
		XCUIApplication *owner = [verb isEqualToString:@"touch"] ? self.app :
			[[XCUIApplication alloc] initWithBundleIdentifier:@"com.apple.springboard"];
		XCUIElement *element = [owner descendantsMatchingType:XCUIElementTypeAny][rest].firstMatch;

		XCTAssert([element waitForExistenceWithTimeout:2 * kPatience], @"it is not in the accessibility tree");
		/* a banner of iOS still slides in: touch it where it stops */
		if ([verb isEqualToString:@"answer"])
			[self settle:element];
		/* not [element tap], which refuses an element that iOS says is covered */
		[[element coordinateWithNormalizedOffset:CGVectorMake(0.5, 0.5)] tap];
	} else if ([verb isEqualToString:@"order"]) {
		/* VoiceOver goes through the elements in the order of the tree */
		NSString *tree = self.app.debugDescription;
		NSUInteger last = 0;

		for (NSString *label in [rest componentsSeparatedByString:@", "]) {
			NSUInteger at = [tree rangeOfString:[NSString stringWithFormat:@"label: '%@'", label]
				options:0 range:NSMakeRange(last, tree.length - last)].location;

			XCTAssertNotEqual(at, (NSUInteger)NSNotFound, @"\"%@\" is not there, or too early", label);
			if (at == NSNotFound)
				return;
			last = at;
		}
	} else if ([verb isEqualToString:@"face"]) {
		/* what "Features > Face ID" of the Simulator does */
		NSDictionary<NSString *, NSString *> *names = @{ @"seen": @"com.apple.BiometricKit_Sim.pearl.match",
			@"other": @"com.apple.BiometricKit_Sim.pearl.nomatch",
			@"known": @"com.apple.BiometricKit.enrollmentChanged",
			@"unknown": @"com.apple.BiometricKit.enrollmentChanged" };
		int token;

		XCTAssertNotNil(names[rest], @"face needs known, unknown, seen or other");
		notify_register_check(names[rest].UTF8String, &token);
		notify_set_state(token, [rest isEqualToString:@"unknown"] ? 0 : 1);
		notify_post(names[rest].UTF8String);
		notify_cancel(token);
	} else if ([verb isEqualToString:@"menu"]) {
		XCUIElement *item = self.app.menuItems[rest].firstMatch;

		XCTAssert([item waitForExistenceWithTimeout:kPatience], @"it is not in the menu");
		[item tap];
	} else if ([verb isEqualToString:@"wait"]) {
		pause_for(rest.doubleValue);
	} else if ([verb isEqualToString:@"expect"]) {
		[self expect:rest];
	} else {
		XCTFail(@"unknown step");
	}
}

@end
