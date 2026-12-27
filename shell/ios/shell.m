/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* shell.m - the app around a web app
 *
 * mode "local": opens the program (Frameworks/Program.framework), runs its
 * main() on a thread and shows its pages from 127.0.0.1. Any app can listen
 * on a port, so the shell loads a page only when the listening socket is
 * one of this process.
 *
 * mode "server": asks once for the address of the person's own server, and
 * shows it. The address must be https.
 *
 * libreios.plist in the bundle has the settings; "libreios build" writes it.
 */

#import <UIKit/UIKit.h>
#import <WebKit/WebKit.h>

#include <dlfcn.h>
#include <errno.h>
#include <pthread.h>
#include <stdatomic.h>
#include <string.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>

typedef int (*MainFunc)(int argc, char **argv);

static NSString *const kAddress = @"LibreiosServerAddress";

static struct {
	MainFunc main;
	int argc;
	char **argv;
} program;

static atomic_int ended;

/* web.open: printed - the first address of this app that the program prints */
static NSURL *printed_url;

static void *
run_program(void *data)
{
	int status = program.main(program.argc, program.argv);

	(void)data;
	NSLog(@"libreios: main() returned %d", status);
	atomic_store(&ended, 1);
	return NULL;
}

/* The address on this device in @line, or nil. */
static NSURL *
local_url(
	NSString	*line,
	int		 port
)
{
	NSRange start = [line rangeOfString:@"http://"];
	NSString *text;
	NSURL *url;

	if (start.location == NSNotFound)
		return nil;
	text = [[line substringFromIndex:start.location]
		componentsSeparatedByCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet].firstObject;
	url = [NSURL URLWithString:text];
	if (url.port.intValue != port ||
	    !([url.host isEqualToString:@"127.0.0.1"] || [url.host hasSuffix:@".localhost"]))
		return nil;
	return url;
}

/* Read what the program prints. The address can hold an access token: a
 * line with an address of this app never goes to the log. */
static void
read_output(
	int	fd,
	int	port
)
{
	[NSThread detachNewThreadWithBlock:^{
		FILE *stream = fdopen(fd, "r");
		char *line = NULL;
		size_t size = 0;

		while (stream != NULL && getline(&line, &size, stream) > 0) {
			@autoreleasepool {
				NSURL *url = local_url([NSString stringWithUTF8String:line] ?: @"", port);

				if (url == nil)
					fputs(line, stderr);
				else if (url.query != nil)
					dispatch_async(dispatch_get_main_queue(), ^{ printed_url = url; });
			}
		}
		free(line);
	}];
}

/* YES when a socket of this process is bound to 127.0.0.1:port. Darwin has
 * no SO_ACCEPTCONN for getsockopt(), so connect() tells if it listens. */
static BOOL
is_listening(int port)
{
	int fd;
	int max = getdtablesize();
	BOOL ours = NO;
	BOOL answers;
	struct sockaddr_in address;

	for (fd = 0; fd < max && fd < 4096 && !ours; fd++) {
		struct sockaddr_storage name;
		struct sockaddr_storage peer;
		struct sockaddr_in *v4 = (struct sockaddr_in *)&name;
		socklen_t size = sizeof name;
		socklen_t peer_size = sizeof peer;

		/* a connection that the server took has the same name, and a peer */
		ours = getsockname(fd, (struct sockaddr *)&name, &size) == 0 && name.ss_family == AF_INET &&
			ntohs(v4->sin_port) == port && v4->sin_addr.s_addr == htonl(INADDR_LOOPBACK) &&
			getpeername(fd, (struct sockaddr *)&peer, &peer_size) != 0 && errno == ENOTCONN;
	}
	if (!ours || (fd = socket(AF_INET, SOCK_STREAM, 0)) < 0)
		return NO;
	memset(&address, 0, sizeof address);
	address.sin_len = sizeof address;
	address.sin_family = AF_INET;
	address.sin_port = htons(port);
	address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	answers = connect(fd, (struct sockaddr *)&address, sizeof address) == 0;
	close(fd);
	return answers;
}

static UIColor *
color_from_hex(NSString *text)
{
	unsigned value = 0;

	if (text.length != 7 || ![[NSScanner scannerWithString:[text substringFromIndex:1]] scanHexInt:&value])
		return UIColor.systemBackgroundColor;
	return [UIColor colorWithRed:((value >> 16) & 255) / 255.0 green:((value >> 8) & 255) / 255.0
		blue:(value & 255) / 255.0 alpha:1];
}

/* The https address that the person means, or nil. */
static NSURL *
server_url(NSString *text)
{
	NSURLComponents *parts;

	text = [text stringByTrimmingCharactersInSet:NSCharacterSet.whitespaceAndNewlineCharacterSet];
	if (text.length == 0)
		return nil;
	if ([text rangeOfString:@"://"].location == NSNotFound)
		text = [@"https://" stringByAppendingString:text];
	parts = [NSURLComponents componentsWithString:text];
	if (![parts.scheme.lowercaseString isEqualToString:@"https"] || parts.host.length == 0 ||
	    parts.user != nil || parts.password != nil)
		return nil;
	return parts.URL;
}

@interface WebController : UIViewController <WKNavigationDelegate, WKUIDelegate>
@property (nonatomic, strong) NSDictionary *settings;
@property (nonatomic, strong) WKWebView *web;
@property (nonatomic, strong) UIActivityIndicatorView *spinner;
@property (nonatomic, strong) UILabel *message;
@property (nonatomic, strong) UIButton *retry;
@property (nonatomic, strong) UIButton *change;
@property (nonatomic, strong) NSURL *home;
@property (nonatomic, strong) NSDate *started;
@property (nonatomic) BOOL asked;
@property (nonatomic) BOOL darkPage;
@end

@implementation WebController

- (BOOL)isServer { return [self.settings[@"mode"] isEqualToString:@"server"]; }
- (BOOL)isPrinted { return [self.settings[@"open"] isEqualToString:@"printed"]; }
- (int)port { return [self.settings[@"port"] intValue]; }

- (void)viewDidLoad
{
	WKWebViewConfiguration *configuration = [WKWebViewConfiguration new];
	UILayoutGuide *safe = self.view.safeAreaLayoutGuide;
	UIColor *background = color_from_hex(self.settings[@"background"]);
	UIStackView *stack;
	__weak WebController *weak = self;

	[super viewDidLoad];
	self.view.backgroundColor = background;
	configuration.allowsInlineMediaPlayback = YES;
	self.web = [[WKWebView alloc] initWithFrame:CGRectZero configuration:configuration];
	self.web.navigationDelegate = self;
	self.web.UIDelegate = self;
	self.web.allowsBackForwardNavigationGestures = YES;
	self.web.hidden = YES;
	self.web.translatesAutoresizingMaskIntoConstraints = NO;
	[self.view addSubview:self.web];
	[self.web addObserver:self forKeyPath:@"themeColor" options:0 context:NULL];
	[self.web addObserver:self forKeyPath:@"underPageBackgroundColor" options:0 context:NULL];

	self.spinner = [[UIActivityIndicatorView alloc] initWithActivityIndicatorStyle:UIActivityIndicatorViewStyleLarge];
	self.message = [UILabel new];
	self.message.numberOfLines = 0;
	self.message.textAlignment = NSTextAlignmentCenter;
	self.message.font = [UIFont preferredFontForTextStyle:UIFontTextStyleBody];
	self.message.adjustsFontForContentSizeCategory = YES;
	self.retry = [UIButton systemButtonWithPrimaryAction:[UIAction actionWithTitle:@"Try again" image:nil
		identifier:nil handler:^(UIAction *a) { [weak start]; }]];
	self.change = [UIButton systemButtonWithPrimaryAction:[UIAction actionWithTitle:@"Change server" image:nil
		identifier:nil handler:^(UIAction *a) { [weak askForServer:nil]; }]];
	stack = [[UIStackView alloc] initWithArrangedSubviews:@[self.spinner, self.message, self.retry, self.change]];
	stack.axis = UILayoutConstraintAxisVertical;
	stack.spacing = 16;
	stack.translatesAutoresizingMaskIntoConstraints = NO;
	[self.view insertSubview:stack belowSubview:self.web];
	/* a page drawn on a dark colour needs light text here too */
	{
		CGFloat r = 1, g = 1, b = 1, a = 1;
		if (self.settings[@"background"] != nil && [background getRed:&r green:&g blue:&b alpha:&a])
			self.overrideUserInterfaceStyle = 0.299 * r + 0.587 * g + 0.114 * b < 0.5 ?
				UIUserInterfaceStyleDark : UIUserInterfaceStyleLight;
	}
	[NSLayoutConstraint activateConstraints:@[
		[self.web.topAnchor constraintEqualToAnchor:safe.topAnchor],
		[self.web.bottomAnchor constraintEqualToAnchor:self.view.keyboardLayoutGuide.topAnchor],
		[self.web.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor],
		[self.web.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor],
		[stack.centerYAnchor constraintEqualToAnchor:safe.centerYAnchor],
		[stack.leadingAnchor constraintEqualToAnchor:safe.leadingAnchor constant:24],
		[stack.trailingAnchor constraintEqualToAnchor:safe.trailingAnchor constant:-24]
	]];
	if ([self isServer]) {
		/* the page has no menu of ours: shake or a two-finger hold offers it */
		UILongPressGestureRecognizer *hold = [[UILongPressGestureRecognizer alloc] initWithTarget:self
			action:@selector(held:)];
		hold.numberOfTouchesRequired = 2;
		[self.view addGestureRecognizer:hold];
	}
	[self showWaiting];
}

/* The strips above and below the page take its colour, and the clock on
 * them one that can be read. */
- (void)observeValueForKeyPath:(NSString *)path ofObject:(id)object change:(NSDictionary *)change
	context:(void *)context
{
	UIColor *color = self.web.themeColor ?: self.web.underPageBackgroundColor;
	CGFloat r = 1, g = 1, b = 1, a = 1;

	if (self.web.hidden || color == nil || ![color getRed:&r green:&g blue:&b alpha:&a] || a < 1)
		return;
	self.view.backgroundColor = color;
	self.darkPage = 0.299 * r + 0.587 * g + 0.114 * b < 0.5;
	[self setNeedsStatusBarAppearanceUpdate];
}

- (UIStatusBarStyle)preferredStatusBarStyle
{
	if (self.web.hidden)
		return UIStatusBarStyleDefault;
	return self.darkPage ? UIStatusBarStyleLightContent : UIStatusBarStyleDarkContent;
}

- (void)viewDidAppear:(BOOL)animated
{
	[super viewDidAppear:animated];
	if (self.started == nil)
		[self start];
}

- (void)held:(UILongPressGestureRecognizer *)recognizer
{
	if (recognizer.state == UIGestureRecognizerStateBegan)
		[self askForServer:nil];
}

- (void)showWaiting
{
	self.web.hidden = YES;
	self.message.text = nil;
	self.retry.hidden = self.change.hidden = YES;
	[self.spinner startAnimating];
}

- (void)showProblem:(NSString *)text
{
	self.web.hidden = YES;
	self.message.text = text;
	self.retry.hidden = ![self isServer] && atomic_load(&ended);
	self.change.hidden = ![self isServer];
	[self.spinner stopAnimating];
}

- (void)start
{
	NSString *path = self.settings[@"path"];

	self.started = [NSDate date];
	[self showWaiting];
	if ([self isServer]) {
		NSURL *url = server_url([NSUserDefaults.standardUserDefaults stringForKey:kAddress] ?: @"");
		if (url == nil) {
			[self askForServer:nil];
			return;
		}
		self.home = url;
		[self.web loadRequest:[NSURLRequest requestWithURL:url]];
		return;
	}
	self.home = [NSURL URLWithString:[NSString stringWithFormat:@"http://127.0.0.1:%d%@", [self port], path]];
	[self waitForProgram];
}

- (void)askForServer:(NSString *)problem
{
	NSString *known = [NSUserDefaults.standardUserDefaults stringForKey:kAddress] ?: self.settings[@"address"];
	UIAlertController *alert;
	__weak WebController *weak = self;
	__weak UIAlertController *weak_alert;

	if (self.presentedViewController != nil)
		return;
	alert = [UIAlertController alertControllerWithTitle:[NSString stringWithFormat:@"Connect to %@", self.settings[@"name"]]
		message:problem ?: self.settings[@"prompt"] ?: @"Enter the address of your server. It must use https."
		preferredStyle:UIAlertControllerStyleAlert];
	weak_alert = alert;
	[alert addTextFieldWithConfigurationHandler:^(UITextField *field) {
		field.placeholder = @"https://server.example.com";
		field.text = known;
		field.keyboardType = UIKeyboardTypeURL;
		field.textContentType = UITextContentTypeURL;
		field.autocapitalizationType = UITextAutocapitalizationTypeNone;
		field.autocorrectionType = UITextAutocorrectionTypeNo;
	}];
	if (self.home != nil)
		[alert addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel handler:nil]];
	[alert addAction:[UIAlertAction actionWithTitle:@"Connect" style:UIAlertActionStyleDefault
		handler:^(UIAlertAction *action) {
			NSURL *url = server_url(weak_alert.textFields.firstObject.text);
			if (url == nil) {
				dispatch_async(dispatch_get_main_queue(), ^{
					[weak askForServer:@"That is not an https address."];
				});
				return;
			}
			[NSUserDefaults.standardUserDefaults setObject:url.absoluteString forKey:kAddress];
			[weak start];
		}]];
	[self presentViewController:alert animated:YES completion:nil];
}

- (void)waitForProgram
{
	if (is_listening([self port]) && (![self isPrinted] || printed_url != nil)) {
		if ([self isPrinted])
			self.home = printed_url;
		[self.web loadRequest:[NSURLRequest requestWithURL:self.home]];
		return;
	}
	if (atomic_load(&ended)) {
		[self showProblem:@"The app could not start. Close it and open it again."];
		return;
	}
	if (-self.started.timeIntervalSinceNow > 60) {
		[self showProblem:@"The app takes too long to start."];
		return;
	}
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC / 10), dispatch_get_main_queue(), ^{
		[self waitForProgram];
	});
}

/* iOS can close the sockets of an app that it suspends. */
- (void)returned
{
	if (![self isServer] && self.started != nil && !is_listening([self port]))
		[self start];
}

- (BOOL)isOurs:(NSURL *)url
{
	NSNumber *port = url.port ?: ([url.scheme isEqualToString:@"https"] ? @443 : @80);
	NSNumber *home = self.home.port ?: ([self.home.scheme isEqualToString:@"https"] ? @443 : @80);

	return [url.scheme isEqualToString:self.home.scheme] && [url.host isEqualToString:self.home.host] &&
		[port isEqualToNumber:home];
}

- (void)webView:(WKWebView *)web decidePolicyForNavigationAction:(WKNavigationAction *)action
	decisionHandler:(void (^)(WKNavigationActionPolicy))decide
{
	NSURL *url = action.request.URL;
	NSString *scheme = url.scheme.lowercaseString;
	BOOL top = action.targetFrame == nil || action.targetFrame.isMainFrame;

	if (!top || [scheme isEqualToString:@"about"] || [scheme isEqualToString:@"blob"] || [self isOurs:url]) {
		decide(WKNavigationActionPolicyAllow);
		return;
	}
	/* a server can send the person to a sign-in page elsewhere and back */
	if ([self isServer] && action.navigationType != WKNavigationTypeLinkActivated &&
	    [scheme isEqualToString:@"https"]) {
		decide(WKNavigationActionPolicyAllow);
		return;
	}
	decide(WKNavigationActionPolicyCancel);
	if ([@[@"https", @"http", @"mailto", @"tel"] containsObject:scheme] &&
	    action.navigationType == WKNavigationTypeLinkActivated)
		[UIApplication.sharedApplication openURL:url options:@{} completionHandler:nil];
}

- (WKWebView *)webView:(WKWebView *)web createWebViewWithConfiguration:(WKWebViewConfiguration *)configuration
	forNavigationAction:(WKNavigationAction *)action windowFeatures:(WKWindowFeatures *)features
{
	NSURL *url = action.request.URL;

	if ([self isOurs:url])
		[web loadRequest:action.request];
	else if ([@[@"https", @"http"] containsObject:url.scheme.lowercaseString])
		[UIApplication.sharedApplication openURL:url options:@{} completionHandler:nil];
	return nil;
}

- (void)webView:(WKWebView *)web didFinishNavigation:(WKNavigation *)navigation
{
	[self observeValueForKeyPath:nil ofObject:web change:nil context:NULL];
}

- (void)webView:(WKWebView *)web didCommitNavigation:(WKNavigation *)navigation
{
	self.web.hidden = NO;
	[self.spinner stopAnimating];
	[self observeValueForKeyPath:nil ofObject:self.web change:nil context:NULL];
}

- (void)webView:(WKWebView *)web didFailProvisionalNavigation:(WKNavigation *)navigation withError:(NSError *)error
{
	/* cancelled, or handed to another app */
	if (error.code == NSURLErrorCancelled || [error.domain isEqualToString:@"WebKitErrorDomain"])
		return;
	NSLog(@"libreios: cannot load the page: %@ %ld", error.domain, (long)error.code);
	[self showProblem:error.localizedDescription];
}

- (void)webViewWebContentProcessDidTerminate:(WKWebView *)web
{
	[self start];
}

- (void)webView:(WKWebView *)web runJavaScriptAlertPanelWithMessage:(NSString *)message
	initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(void))done
{
	UIAlertController *alert = [UIAlertController alertControllerWithTitle:nil message:message
		preferredStyle:UIAlertControllerStyleAlert];

	[alert addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault
		handler:^(UIAlertAction *a) { done(); }]];
	if (self.presentedViewController != nil)
		done();
	else
		[self presentViewController:alert animated:YES completion:nil];
}

- (void)webView:(WKWebView *)web runJavaScriptConfirmPanelWithMessage:(NSString *)message
	initiatedByFrame:(WKFrameInfo *)frame completionHandler:(void (^)(BOOL))done
{
	UIAlertController *alert = [UIAlertController alertControllerWithTitle:nil message:message
		preferredStyle:UIAlertControllerStyleAlert];

	[alert addAction:[UIAlertAction actionWithTitle:@"Cancel" style:UIAlertActionStyleCancel
		handler:^(UIAlertAction *a) { done(NO); }]];
	[alert addAction:[UIAlertAction actionWithTitle:@"OK" style:UIAlertActionStyleDefault
		handler:^(UIAlertAction *a) { done(YES); }]];
	if (self.presentedViewController != nil)
		done(NO);
	else
		[self presentViewController:alert animated:YES completion:nil];
}

@end

@interface AppDelegate : UIResponder <UIApplicationDelegate>
@property (nonatomic, strong) UIWindow *window;
@property (nonatomic, strong) WebController *controller;
@end

@implementation AppDelegate

- (void)startProgram:(NSDictionary *)settings
{
	NSFileManager *files = NSFileManager.defaultManager;
	NSURL *support = [files URLForDirectory:NSApplicationSupportDirectory inDomain:NSUserDomainMask
		appropriateForURL:nil create:YES error:NULL];
	NSURL *cache = [files URLForDirectory:NSCachesDirectory inDomain:NSUserDomainMask
		appropriateForURL:nil create:YES error:NULL];
	NSString *data = [support URLByAppendingPathComponent:@"data"].path;
	NSString *assets = [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"assets"];
	NSString *library = [NSBundle.mainBundle.privateFrameworksPath
		stringByAppendingPathComponent:@"Program.framework/Program"];
	NSArray<NSString *> *args = settings[@"args"];
	pthread_attr_t attr;
	pthread_t thread;
	void *handle;
	int i;

	/* closed until the first unlock after a restart, and with no other app */
	[files createDirectoryAtPath:data withIntermediateDirectories:YES
		attributes:@{NSFileProtectionKey: NSFileProtectionCompleteUntilFirstUserAuthentication} error:NULL];
	setenv("HOME", data.fileSystemRepresentation, 1);
	setenv("XDG_DATA_HOME", [data stringByAppendingPathComponent:@"share"].fileSystemRepresentation, 1);
	setenv("XDG_CONFIG_HOME", [data stringByAppendingPathComponent:@"config"].fileSystemRepresentation, 1);
	setenv("XDG_STATE_HOME", [data stringByAppendingPathComponent:@"state"].fileSystemRepresentation, 1);
	setenv("XDG_CACHE_HOME", cache.path.fileSystemRepresentation, 1);
	setenv("XDG_RUNTIME_DIR", NSTemporaryDirectory().fileSystemRepresentation, 1);
	setenv("XDG_DATA_DIRS", [assets stringByAppendingPathComponent:@"share"].fileSystemRepresentation, 1);
	setenv("SSL_CERT_FILE", [NSBundle.mainBundle pathForResource:@"cacert" ofType:@"pem"].fileSystemRepresentation ?: "", 1);
	chdir(data.fileSystemRepresentation);

	handle = dlopen(library.fileSystemRepresentation, RTLD_NOW | RTLD_GLOBAL);
	program.main = handle != NULL ? (MainFunc)dlsym(handle, "main") : NULL;
	if (program.main == NULL) {
		NSLog(@"libreios: cannot open the program: %s", dlerror());
		atomic_store(&ended, 1);
		return;
	}
	program.argc = (int)args.count + 1;
	program.argv = calloc(args.count + 2, sizeof(char *));
	program.argv[0] = strdup("libreios-app");
	for (i = 0; i < (int)args.count; i++) {
		NSString *arg = [args[i] stringByReplacingOccurrencesOfString:@"{port}"
			withString:[settings[@"port"] stringValue]];
		arg = [arg stringByReplacingOccurrencesOfString:@"{data}" withString:data];
		arg = [arg stringByReplacingOccurrencesOfString:@"{files}" withString:assets];
		program.argv[i + 1] = strdup(arg.UTF8String);
	}
	if ([settings[@"open"] isEqualToString:@"printed"]) {
		int fds[2];

		if (pipe(fds) == 0) {
			dup2(fds[1], STDOUT_FILENO);
			close(fds[1]);
			setvbuf(stdout, NULL, _IOLBF, 0);
			read_output(fds[0], [settings[@"port"] intValue]);
		}
	}
	/* the program can use deep stacks, and a thread has 512 KB by default */
	pthread_attr_init(&attr);
	pthread_attr_setstacksize(&attr, 8 * 1024 * 1024);
	pthread_attr_setdetachstate(&attr, PTHREAD_CREATE_DETACHED);
	if (pthread_create(&thread, &attr, run_program, NULL) != 0)
		atomic_store(&ended, 1);
	pthread_attr_destroy(&attr);
}

- (BOOL)application:(UIApplication *)application didFinishLaunchingWithOptions:(NSDictionary *)options
{
	NSDictionary *settings = [NSDictionary dictionaryWithContentsOfURL:
		[NSBundle.mainBundle URLForResource:@"libreios" withExtension:@"plist"]];

	if ([settings[@"mode"] isEqualToString:@"local"])
		[self startProgram:settings];
	self.controller = [WebController new];
	self.controller.settings = settings;
	self.window = [[UIWindow alloc] initWithFrame:UIScreen.mainScreen.bounds];
	self.window.rootViewController = self.controller;
	[self.window makeKeyAndVisible];
	return YES;
}

- (void)applicationWillEnterForeground:(UIApplication *)application
{
	[self.controller returned];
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
