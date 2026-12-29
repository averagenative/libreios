/* The other app for drag and drop between two apps: four things to drag from
 * it, and a place that shows the text it gets. Plain UIKit, no LibreiOS.
 * SPDX-License-Identifier: AGPL-3.0-or-later */

#import <UIKit/UIKit.h>

@interface OtherApp : UIResponder <UIApplicationDelegate, UIDragInteractionDelegate, UIDropInteractionDelegate>
@property (nonatomic, strong) UIWindow *window;
@property (nonatomic, strong) UILabel *place;
@end

@implementation OtherApp

- (UILabel *)label:(NSString *)text at:(CGFloat)y in:(UIView *)view
{
	UILabel *label = [[UILabel alloc] initWithFrame:CGRectMake(20, y, 280, 80)];

	label.text = text;
	label.backgroundColor = UIColor.cyanColor;
	label.userInteractionEnabled = YES;
	[view addSubview:label];
	return label;
}

- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options
{
	UIViewController *controller = [UIViewController new];
	NSArray<NSString *> *names = @[@"file", @"text", @"link", @"picture"];

	controller.view.backgroundColor = UIColor.whiteColor;
	for (NSUInteger i = 0; i < names.count; i++) {
		UILabel *label = [self label:names[i] at:100 + 120 * i in:controller.view];

		label.tag = i;
		[label addInteraction:[[UIDragInteraction alloc] initWithDelegate:self]];
	}
	self.place = [self label:@"drop here" at:860 in:controller.view];
	[self.place addInteraction:[[UIDropInteraction alloc] initWithDelegate:self]];
	self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
	self.window.rootViewController = controller;
	[self.window makeKeyAndVisible];
	return YES;
}

- (NSItemProvider *)item:(NSInteger)i
{
	if (i == 0) {
		NSString *path = [NSTemporaryDirectory() stringByAppendingPathComponent:@"other app.txt"];
		NSItemProvider *item;

		[@"from another app" writeToFile:path atomically:YES encoding:NSUTF8StringEncoding error:nil];
		item = [[NSItemProvider alloc] initWithContentsOfURL:[NSURL fileURLWithPath:path]];
		item.suggestedName = path.lastPathComponent;
		return item;
	}
	if (i == 1)
		return [[NSItemProvider alloc] initWithObject:@"text of another app"];
	if (i == 2)
		return [[NSItemProvider alloc] initWithObject:[NSURL URLWithString:@"https://example.org/"]];

	UIGraphicsImageRendererFormat *format = [UIGraphicsImageRendererFormat new];
	CGRect area = CGRectMake(0, 0, 60, 40);

	format.scale = 1;
	return [[NSItemProvider alloc] initWithObject:
		[[[UIGraphicsImageRenderer alloc] initWithSize:area.size format:format]
			imageWithActions:^(UIGraphicsImageRendererContext *context) {
		[UIColor.redColor setFill];
		[context fillRect:area];
	}]];
}

- (NSArray<UIDragItem *> *)dragInteraction:(UIDragInteraction *)interaction
	itemsForBeginningSession:(id<UIDragSession>)session
{
	return @[[[UIDragItem alloc] initWithItemProvider:[self item:interaction.view.tag]]];
}

- (UIDropProposal *)dropInteraction:(UIDropInteraction *)interaction sessionDidUpdate:(id<UIDropSession>)session
{
	return [[UIDropProposal alloc] initWithDropOperation:UIDropOperationCopy];
}

- (void)dropInteraction:(UIDropInteraction *)interaction performDrop:(id<UIDropSession>)session
{
	[session loadObjectsOfClass:NSString.class completion:^(NSArray *texts) {
		self.place.text = texts.firstObject ?: @"no text";
	}];
}

@end

int
main(int argc, char **argv)
{
	@autoreleasepool {
		return UIApplicationMain(argc, argv, nil, @"OtherApp");
	}
}
