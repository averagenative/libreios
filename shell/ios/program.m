/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* program.m - what the shells of web and GTK apps share */

#import "program.h"

#include <dlfcn.h>
#include <stdlib.h>
#include <unistd.h>

/* iOS empties Library/Caches when it needs room: only the cache goes there.
 * Application Support is kept, also over an update, and is in backups. */
NSString *
li_program_set_directories(void)
{
	NSFileManager *files = NSFileManager.defaultManager;
	NSURL *support = [files URLForDirectory:NSApplicationSupportDirectory inDomain:NSUserDomainMask
		appropriateForURL:nil create:YES error:NULL];
	NSURL *cache = [files URLForDirectory:NSCachesDirectory inDomain:NSUserDomainMask
		appropriateForURL:nil create:YES error:NULL];
	NSString *data = [support URLByAppendingPathComponent:@"data"].path;
	NSString *assets = [NSBundle.mainBundle.resourcePath stringByAppendingPathComponent:@"assets"];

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
	return data;
}

LiMainFunc
li_program_open(void **handle)
{
	NSString *library = [NSBundle.mainBundle.privateFrameworksPath
		stringByAppendingPathComponent:@"Program.framework/Program"];
	void *opened = dlopen(library.fileSystemRepresentation, RTLD_NOW | RTLD_GLOBAL);
	LiMainFunc function = opened != NULL ? (LiMainFunc)dlsym(opened, "main") : NULL;

	if (function == NULL)
		NSLog(@"libreios: cannot open the program: %s", dlerror());
	if (handle != NULL)
		*handle = opened;
	return function;
}

UIColor *
li_color_from_hex(NSString *text)
{
	unsigned value = 0;

	if (text.length != 7 || ![[NSScanner scannerWithString:[text substringFromIndex:1]] scanHexInt:&value])
		return UIColor.systemBackgroundColor;
	return [UIColor colorWithRed:((value >> 16) & 255) / 255.0 green:((value >> 8) & 255) / 255.0
		blue:(value & 255) / 255.0 alpha:1];
}
