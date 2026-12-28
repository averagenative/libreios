/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* libreios-record.m - see libreios-record.h */

#import "libreios-record.h"

#import <AVFAudio/AVFAudio.h>
#import <UIKit/UIKit.h>

static AVAudioRecorder *recorder;
static NSArray *observers;
static BOOL starting;
static gdouble recorded;

void
libreios_record_stop(void)
{
	AVAudioSession *session = AVAudioSession.sharedInstance;

	if (recorder == nil)
		return;
	recorded = recorder.currentTime;
	[recorder stop];
	recorder = nil;
	for (id observer in observers)
		[NSNotificationCenter.defaultCenter removeObserver:observer];
	observers = nil;
	[session setCategory:AVAudioSessionCategoryAmbient error:nil];
	/* The sound of other apps may come back, unless the program plays or
	 * records again by then. It can take long: not on the main thread. */
	dispatch_after(dispatch_time(DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue(), ^{
		if (![session.category isEqualToString:AVAudioSessionCategoryAmbient])
			return;
		dispatch_async(dispatch_get_global_queue(QOS_CLASS_UTILITY, 0), ^{
			[session setActive:NO withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation error:nil];
		});
	});
}

gboolean
libreios_record_get_active(void)
{
	return recorder != nil;
}

gdouble
libreios_record_get_time(void)
{
	return recorder != nil ? recorder.currentTime : recorded;
}

/* without it, a call or the home screen would leave an unfinished file */
static id
stop_at(NSNotificationName name)
{
	return [NSNotificationCenter.defaultCenter addObserverForName:name object:nil
		queue:NSOperationQueue.mainQueue usingBlock:^(NSNotification *notification) {
		NSNumber *type = notification.userInfo[AVAudioSessionInterruptionTypeKey];

		if (type == nil || type.unsignedIntegerValue == AVAudioSessionInterruptionTypeBegan)
			libreios_record_stop();
	}];
}

static BOOL
start(
	NSString	*path,
	NSError		**error
)
{
	AVAudioSession *session = AVAudioSession.sharedInstance;
	AVAudioRecorder *next;

	if (![session setCategory:AVAudioSessionCategoryPlayAndRecord mode:AVAudioSessionModeDefault
		options:AVAudioSessionCategoryOptionDefaultToSpeaker | AVAudioSessionCategoryOptionAllowBluetoothHFP
		error:error] || ![session setActive:YES error:error])
		return NO;
	next = [[AVAudioRecorder alloc] initWithURL:[NSURL fileURLWithPath:path] settings:@{
		AVFormatIDKey: @(kAudioFormatMPEG4AAC),
		AVSampleRateKey: @44100,
		AVNumberOfChannelsKey: @1,
	} error:error];
	if (next == nil || ![next record])
		return NO;
	recorder = next;
	recorded = 0;
	observers = @[ stop_at(AVAudioSessionInterruptionNotification),
		stop_at(UIApplicationDidEnterBackgroundNotification) ];
	return YES;
}

/* on the main thread, with the answer of the person */
static void
answered(
	GTask		*task,
	BOOL		allowed
)
{
	NSError *problem = nil;

	starting = NO;
	if (g_task_return_error_if_cancelled(task)) {
		/* nothing was started */
	} else if (!allowed) {
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_PERMISSION_DENIED,
			"The microphone is not allowed; Settings can change it");
	} else if (!start(@((const char *)g_task_get_task_data(task)), &problem)) {
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_FAILED, "Could not record: %s",
			problem != nil ? problem.localizedDescription.UTF8String : "the recorder did not start");
	} else {
		g_task_return_boolean(task, TRUE);
	}
	g_object_unref(task);
}

void
libreios_record_async(
	const gchar		*path,
	GCancellable		*cancellable,
	GAsyncReadyCallback	callback,
	gpointer		user_data
)
{
	GTask *task;

	g_return_if_fail(path != NULL);
	task = g_task_new(NULL, cancellable, callback, user_data);
	g_task_set_source_tag(task, libreios_record_async);
	g_task_set_task_data(task, g_strdup(path), g_free);
	if (starting || recorder != nil) {
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_BUSY, "There is a recording already");
		g_object_unref(task);
		return;
	}
	/* iOS ends a program that asks without it */
	if ([NSBundle.mainBundle objectForInfoDictionaryKey:@"NSMicrophoneUsageDescription"] == nil) {
		g_task_return_new_error(task, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
			"app.microphone is not in libreios.yaml");
		g_object_unref(task);
		return;
	}
	starting = YES;
	[AVAudioSession.sharedInstance requestRecordPermission:^(BOOL allowed) {
		/* a block of the main queue must not run the program: it would stop
		 * the queue for as long as a dialog of the program is open */
		CFRunLoopPerformBlock(CFRunLoopGetMain(), kCFRunLoopCommonModes, ^{
			answered(task, allowed);
		});
		CFRunLoopWakeUp(CFRunLoopGetMain());
	}];
}

gboolean
libreios_record_finish(
	GAsyncResult	*result,
	GError		**error
)
{
	g_return_val_if_fail(g_task_is_valid(result, NULL), FALSE);
	return g_task_propagate_boolean(G_TASK(result), error);
}
