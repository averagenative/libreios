/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* loop.m - one thread for the main loop of GLib and that of UIKit
 *
 * The program's main() blocks in GLib's main loop, so UIApplicationMain()
 * cannot go on by itself. GLib waits in its poll function; ours waits in the
 * CFRunLoop, and UIKit gets its events, timers and main queue there.
 *
 *   UIApplicationMain() > CFRunLoop > timer > main() > g_main_loop_run() >
 *   loop_poll() > CFRunLoop > UIKit
 *
 * File descriptors: a kqueue holds those that GLib waits for. A thread waits
 * for the kqueue and wakes the run loop; poll() then says which are ready.
 * Not a CFFileDescriptor for the kqueue: tried, and it lost wake-ups when
 * the descriptors in the kqueue changed under it.
 *
 * Code that UIKit calls while GLib waits can add a source to GLib. GLib does
 * not wake up for that, because it is the same thread. So before the run
 * loop goes to sleep, an observer asks GLib whether it has something to do.
 *
 * While a finger scrolls, UIKit wants the run loop in another mode. It stops
 * the run loop to say so, at the beginning and at the end, and expects that
 * UIApplicationMain() goes on in the right one. Here loop_poll() has to. The
 * stop is only a hint: it can fall together with one of ours, or come from
 * somebody else. Whether a scroll view moves is what counts.
 *
 * The program has its own GLib inside, and this file must use that one: it
 * takes the functions from the library and links no GLib. A GDK backend needs
 * nothing of this file. It must leave the poll function alone, and queue its
 * events in a GSource.
 *
 * Compiled without ARC, for NSAutoreleasePool.
 */

#import "loop.h"
#import <UIKit/UIKit.h>

#include <dlfcn.h>
#include <errno.h>
#include <poll.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <sys/event.h>
#include <unistd.h>

#include <glib.h>

/* poll() takes the array of GLib as it is */
G_STATIC_ASSERT(sizeof(GPollFD) == sizeof(struct pollfd));
G_STATIC_ASSERT(G_STRUCT_OFFSET(GPollFD, events) == G_STRUCT_OFFSET(struct pollfd, events));
G_STATIC_ASSERT(G_STRUCT_OFFSET(GPollFD, revents) == G_STRUCT_OFFSET(struct pollfd, revents));

/* one call of loop_poll() that waits */
typedef struct _Wait Wait;
struct _Wait {
	Wait *outer;
	const GPollFD *fds;
	guint n_fds;
	CFAbsoluteTime deadline;
	int level;		/* the depth of its run loop */
	BOOL ready;		/* a descriptor is */
	BOOL stopped;		/* by us, not by UIKit */
	BOOL nested;		/* GLib ran inside of it: fds may be freed */
};

static struct {
	__typeof__(g_main_context_set_poll_func) *set_poll_func;
	__typeof__(g_main_context_prepare) *prepare;
	__typeof__(g_main_context_query) *query;
	__typeof__(g_main_context_add_poll) *add_poll;
	__typeof__(g_main_context_remove_poll) *remove_poll;
	__typeof__(g_main_depth) *main_depth;
} glib;

static CFRunLoopRef run_loop;
static int queue = -1;
static CFRunLoopSourceRef queue_source;
static struct kevent *changes;
static int n_changes;
static int changes_size;
static Wait *current;

/* UIKit wants UITrackingRunLoopMode; "unsure" until the next look */
static BOOL tracking;
static BOOL tracking_unsure;
static CFAbsoluteTime tracking_checked;

/* "armed": the main thread wants to hear of the kqueue. Each time that the
 * thread disarms, it signals queue_source: one too many does no harm. */
static struct {
	pthread_mutex_t mutex;
	pthread_cond_t changed;
	BOOL armed;
} watcher = { PTHREAD_MUTEX_INITIALIZER, PTHREAD_COND_INITIALIZER, NO };

/* how many runs of the run loop are inside each other */
static int level;

/* What the program's callbacks autorelease. UIKit empties its own pools
 * inside the CFRunLoop, but this code runs outside of it. */
@interface LiPoolMark : NSObject
@end

static NSAutoreleasePool *pool;

@implementation LiPoolMark

/* also when an outer pool of the program took ours with it */
- (void)dealloc
{
	pool = nil;
	[super dealloc];
}

@end

static void
renew_pool(void)
{
	/* a callback that is still running can hold objects of the pool */
	if (current != NULL || glib.main_depth() > 0)
		return;
	[pool drain];
	pool = [NSAutoreleasePool new];
	[[LiPoolMark new] autorelease];
}

static void
stop(Wait *wait)
{
	wait->stopped = YES;
	/* the run loop looks at the stop only after it slept: wake it too */
	CFRunLoopStop(run_loop);
	CFRunLoopWakeUp(run_loop);
}

static void *
watch_queue(void *data)
{
	struct kevent event;

	(void)data;
	pthread_setname_np("libreios-descriptors");
	pthread_mutex_lock(&watcher.mutex);
	for (;;) {
		while (!watcher.armed)
			pthread_cond_wait(&watcher.changed, &watcher.mutex);
		pthread_mutex_unlock(&watcher.mutex);
		/* this takes nothing out: a descriptor stays ready until it is read */
		while (kevent(queue, NULL, 0, &event, 1, NULL) < 1)
			;
		pthread_mutex_lock(&watcher.mutex);
		watcher.armed = NO;
		CFRunLoopSourceSignal(queue_source);
		CFRunLoopWakeUp(run_loop);
	}
	return NULL;
}

/* on the main thread, for queue_source */
static void
descriptor_ready(void *info)
{
	(void)info;
	if (current == NULL)
		return;
	current->ready = YES;
	if (level == current->level)
		stop(current);
}

static void
add_change(
	int	fd,
	int	filter,
	int	flags
)
{
	if (n_changes == changes_size) {
		changes_size = MAX(32, changes_size * 2);
		changes = realloc(changes, sizeof *changes * changes_size);
		if (changes == NULL)
			abort();
	}
	EV_SET(&changes[n_changes], fd, filter, flags, 0, 0, NULL);
	n_changes++;
}

/* Put the descriptors in the kqueue in place of those of the last call. Each
 * is added again each time: closing one takes it out, and its number can
 * have come back for another file. */
static void
watch(
	const GPollFD	*fds,
	guint		 n_fds
)
{
	int old = n_changes;
	int i;
	guint j;

	for (i = 0; i < old; i++)
		changes[i].flags = EV_DELETE | EV_RECEIPT;
	/* the receipts say which are gone already; nobody needs to know */
	if (old > 0)
		(void)kevent(queue, changes, old, changes, old, NULL);
	n_changes = 0;
	for (j = 0; j < n_fds; j++) {
		if (fds[j].fd < 0)
			continue;
		if (fds[j].events & G_IO_IN)
			add_change(fds[j].fd, EVFILT_READ, EV_ADD | EV_RECEIPT);
		if (fds[j].events & G_IO_OUT)
			add_change(fds[j].fd, EVFILT_WRITE, EV_ADD | EV_RECEIPT);
		if (fds[j].events & G_IO_PRI)
			add_change(fds[j].fd, EVFILT_EXCEPT, EV_ADD | EV_RECEIPT);
	}
	if (n_changes > 0)
		(void)kevent(queue, changes, n_changes, changes, n_changes, NULL);
	pthread_mutex_lock(&watcher.mutex);
	if (!watcher.armed) {
		watcher.armed = YES;
		pthread_cond_signal(&watcher.changed);
	}
	pthread_mutex_unlock(&watcher.mutex);
}

/* query() or a nested call changed what GLib knows of its descriptors, but
 * the waiting call has the old ones: make GLib drop its answer and ask again. */
static void
spoil_answer(void)
{
	GPollFD none = { -1, 0, 0 };

	glib.add_poll(NULL, &none, G_PRIORITY_DEFAULT);
	glib.remove_poll(NULL, &none);
}

static void
count_level(
	CFRunLoopObserverRef	 observer,
	CFRunLoopActivity	 activity,
	void			*info
)
{
	(void)observer;
	(void)info;
	level += activity == kCFRunLoopEntry ? 1 : -1;
}

/* The run loop is about to sleep: let it, unless GLib has work by now. */
static void
before_waiting(
	CFRunLoopObserverRef	 observer,
	CFRunLoopActivity	 activity,
	void			*info
)
{
	Wait *wait = current;
	GPollFD few[32];
	GPollFD *fds = few;
	gint priority;
	gint timeout;
	gint n;
	BOOL same;

	(void)observer;
	(void)activity;
	(void)info;
	/* UIKit can run the loop inside of a callback, and that run is not ours
	 * to stop: GLib goes on when it ends */
	if (wait == NULL || wait->stopped || level != wait->level)
		return;
	if (wait->ready || glib.prepare(NULL, &priority)) {
		stop(wait);
		return;
	}
	n = glib.query(NULL, priority, &timeout, fds, G_N_ELEMENTS(few));
	if (n > (gint)G_N_ELEMENTS(few)) {
		fds = calloc(n, sizeof *fds);
		if (fds == NULL)
			abort();
		n = glib.query(NULL, priority, &timeout, fds, n);
	}
	same = n == (gint)wait->n_fds && (n == 0 || memcmp(fds, wait->fds, n * sizeof *fds) == 0);
	if (fds != few)
		free(fds);
	if (!same) {
		spoil_answer();
		stop(wait);
	} else if (timeout >= 0 && CFAbsoluteTimeGetCurrent() + timeout / 1000.0 < wait->deadline - 0.0015) {
		stop(wait);
	}
}

static BOOL
is_scrolling(UIView *view)
{
	if ([view isKindOfClass:UIScrollView.class]) {
		UIScrollView *scroll = (UIScrollView *)view;

		if (scroll.tracking || scroll.dragging || scroll.decelerating)
			return YES;
	}
	for (UIView *child in view.subviews)
		if (is_scrolling(child))
			return YES;
	return NO;
}

static BOOL
is_anything_scrolling(void)
{
	for (UIScene *scene in UIApplication.sharedApplication.connectedScenes)
		if ([scene isKindOfClass:UIWindowScene.class])
			for (UIWindow *window in ((UIWindowScene *)scene).windows)
				if (is_scrolling(window))
					return YES;
	return NO;
}

/* Look at most every kLook seconds, and never wake up only for it, unless
 * something scrolls or the last stop is not explained. */
static const CFTimeInterval kLook = 0.1;

static void
check_tracking(void)
{
	CFAbsoluteTime now = CFAbsoluteTimeGetCurrent();

	if (now < tracking_checked + kLook)
		return;
	tracking_checked = now;
	tracking_unsure = NO;
	tracking = is_anything_scrolling();
}

static gint
loop_poll(
	GPollFD	*fds,
	guint	 n_fds,
	gint	 timeout
)
{
	Wait wait;
	CFTimeInterval seconds;
	SInt32 how;
	int n_ready;

	/* another thread can run the default context too */
	if (CFRunLoopGetCurrent() != run_loop)
		return poll((struct pollfd *)fds, n_fds, timeout);

	n_ready = poll((struct pollfd *)fds, n_fds, 0);
	if (n_ready != 0)
		timeout = 0;
	renew_pool();
	memset(&wait, 0, sizeof wait);
	wait.outer = current;
	wait.fds = fds;
	wait.n_fds = n_fds;
	wait.level = level + 1;
	wait.deadline = timeout < 0 ? DBL_MAX : CFAbsoluteTimeGetCurrent() + timeout / 1000.0;
	if (timeout != 0)
		watch(fds, n_fds);
	current = &wait;
	check_tracking();
	seconds = timeout < 0 ? 1e10 : timeout / 1000.0;
	if (tracking || tracking_unsure)
		seconds = MIN(seconds, kLook);
	/* UIKit gets a turn also when GLib is busy */
	how = CFRunLoopRunInMode(tracking ? (CFStringRef)UITrackingRunLoopMode : kCFRunLoopDefaultMode, seconds, false);
	current = wait.outer;
	if (how == kCFRunLoopRunStopped && !wait.stopped) {
		tracking = !tracking;
		tracking_unsure = YES;
		tracking_checked = CFAbsoluteTimeGetCurrent();
	}
	if (current != NULL) {
		/* the outer call waits for the wrong descriptors now */
		current->nested = YES;
		stop(current);
	}
	if (wait.nested) {
		spoil_answer();
		return 0;
	}
	return n_ready != 0 ? n_ready : poll((struct pollfd *)fds, n_fds, 0);
}

bool
li_loop_install(void *program)
{
	CFRunLoopObserverRef observer;
	CFRunLoopSourceContext context;
	pthread_t thread;

#define TAKE(name) (glib.name = (__typeof__(glib.name))dlsym(program, "g_main_context_" #name))
	if (TAKE(set_poll_func) == NULL || TAKE(prepare) == NULL || TAKE(query) == NULL ||
	    TAKE(add_poll) == NULL || TAKE(remove_poll) == NULL)
		return false;
#undef TAKE
	glib.main_depth = (__typeof__(glib.main_depth))dlsym(program, "g_main_depth");
	queue = kqueue();
	if (glib.main_depth == NULL || queue < 0)
		return false;

	run_loop = CFRunLoopGetCurrent();
	memset(&context, 0, sizeof context);
	context.perform = descriptor_ready;
	queue_source = CFRunLoopSourceCreate(NULL, 0, &context);
	CFRunLoopAddSource(run_loop, queue_source, kCFRunLoopCommonModes);
	if (pthread_create(&thread, NULL, watch_queue, NULL) != 0)
		return false;
	pthread_detach(thread);
	/* the last observer: Core Animation lays out and draws in one too */
	observer = CFRunLoopObserverCreate(NULL, kCFRunLoopBeforeWaiting, true, LONG_MAX, before_waiting, NULL);
	CFRunLoopAddObserver(run_loop, observer, kCFRunLoopCommonModes);
	CFRelease(observer);
	observer = CFRunLoopObserverCreate(NULL, kCFRunLoopEntry | kCFRunLoopExit, true, 0, count_level, NULL);
	CFRunLoopAddObserver(run_loop, observer, kCFRunLoopCommonModes);
	CFRelease(observer);
	glib.set_poll_func(NULL, loop_poll);
	return true;
}
