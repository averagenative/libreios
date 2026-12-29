/*
 * Copyright (c) 2026 The LibreiOS project
 *
 * This library is free software; you can redistribute it and/or
 * modify it under the terms of the GNU Lesser General Public
 * License as published by the Free Software Foundation; either
 * version 2.1 of the License, or (at your option) any later version.
 *
 * This library is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the GNU
 * Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public
 * License along with this library. If not, see <http://www.gnu.org/licenses/>.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#include "config.h"

#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>

#include "gdkeventsprivate.h"

#include "gdkiosdisplay-private.h"
#include "gdkiosdnd-private.h"
#include "gdkiosroot-private.h"
#include "gdkiostextinput-private.h"
#include "gdkiosview-private.h"

/* GTK draws into one view for each window of iOS. The view fills the window
 * except for what the clock, the Dynamic Island, the home indicator and the
 * keyboard cover. The app has to have a window with a root view controller
 * before gtk_init().
 *
 * A phone has one window, and so does an iPad unless the app says that it
 * supports several scenes. Then each toplevel that belongs to no other has a
 * window of its own. For GDK these are monitors side by side, far apart, so
 * that a place says which window it is in.
 *
 * The user can close a window, and iOS can take one away to save memory and
 * bring it back. A toplevel lives on without a window until it is known which. */
#define DISTANCE 20000

@interface GdkIOSRoot : NSObject
@property (nonatomic, strong) GdkIOSView *view;
@property (nonatomic, strong) UIView *topStrip;
@property (nonatomic, strong) UISceneSession *session;
@property (nonatomic) guint32 topColor;
@property (nonatomic) guint32 bottomColor;
@property (nonatomic) GdkIOSMonitor *monitor; /* the display has the reference */
@property (nonatomic) GdkSurface *owner; /* not a reference: it lets go */
@end

@implementation GdkIOSRoot
@end

static NSMutableArray<GdkIOSRoot *> *roots;
static GdkIOSRoot *active; /* the one that was touched last */

static gboolean
has_several (void)
{
  return UIApplication.sharedApplication.supportsMultipleScenes;
}

static UIWindow *
get_window (UIScene *scene)
{
  UIWindow *window = nil;

  if ([scene isKindOfClass:[UIWindowScene class]])
    for (UIWindow *candidate in ((UIWindowScene *) scene).windows)
      if (candidate.rootViewController != nil && candidate.windowLevel == UIWindowLevelNormal &&
          (window == nil || candidate.isKeyWindow))
        window = candidate;

  return window;
}

static void
attach (GdkIOSRoot *root,
        UIWindow   *window)
{
  UIView *parent = window.rootViewController.view;
  UIView *view = root.view, *strip = root.topStrip;

  view.frame = parent.bounds;
  [parent addSubview:strip];
  [parent addSubview:view];
  [NSLayoutConstraint activateConstraints:@[
    [view.topAnchor constraintEqualToAnchor:parent.safeAreaLayoutGuide.topAnchor],
    [view.bottomAnchor constraintEqualToAnchor:parent.keyboardLayoutGuide.topAnchor],
    [view.leadingAnchor constraintEqualToAnchor:parent.safeAreaLayoutGuide.leadingAnchor],
    [view.trailingAnchor constraintEqualToAnchor:parent.safeAreaLayoutGuide.trailingAnchor],
    [strip.topAnchor constraintEqualToAnchor:parent.topAnchor],
    [strip.bottomAnchor constraintEqualToAnchor:view.topAnchor],
    [strip.leadingAnchor constraintEqualToAnchor:parent.leadingAnchor],
    [strip.trailingAnchor constraintEqualToAnchor:parent.trailingAnchor],
  ]];
  root.session = window.windowScene.session;
  root.topColor = root.bottomColor = 0;
  [parent layoutIfNeeded];
  [view becomeFirstResponder];
}

static GdkIOSRoot *
add_root (void)
{
  GdkIOSDisplay *display = gdk_ios_display_get_instance ();
  GdkIOSRoot *root = [GdkIOSRoot new];

  root.view = [[GdkIOSView alloc] initWithFrame:active != nil ? active.view.bounds : CGRectZero];
  root.view.translatesAutoresizingMaskIntoConstraints = NO;
  root.topStrip = [[UIView alloc] initWithFrame:CGRectZero];
  root.topStrip.translatesAutoresizingMaskIntoConstraints = NO;
  for (GdkIOSRoot *other in roots)
    root.view.offset = MAX (root.view.offset, other.view.offset + DISTANCE);
  _gdk_ios_dnd_install ((__bridge gpointer) root.view);
  [roots addObject:root];
  if (display != NULL)
    {
      root.monitor = _gdk_ios_monitor_new (GDK_DISPLAY (display), (__bridge gpointer) root.view);
      g_list_store_append (display->monitors, root.monitor);
      g_object_unref (root.monitor);
    }

  return root;
}

static void
close_session (UISceneSession *session)
{
  if (session != nil && [UIApplication.sharedApplication.openSessions containsObject:session])
    [UIApplication.sharedApplication requestSceneSessionDestruction:session options:nil errorHandler:nil];
}

/* Its window closes too, if iOS has not closed it yet */
static void
remove_root (GdkIOSRoot *root)
{
  GdkIOSDisplay *display = gdk_ios_display_get_instance ();
  GdkIOSMonitor *monitor = root.monitor;
  UISceneSession *session = root.session;
  guint i;

  [roots removeObject:root];
  if (active == root)
    active = roots.firstObject;
  if (g_list_store_find (display->monitors, monitor, &i))
    {
      g_object_ref (monitor);
      g_list_store_remove (display->monitors, i);
      gdk_monitor_invalidate (GDK_MONITOR (monitor));
      g_object_unref (monitor);
    }
  [root.view removeFromSuperview];
  close_session (session);
}

static void
request_window (void)
{
  UISceneActivationRequestOptions *options = [UISceneActivationRequestOptions new];

  options.requestingScene = active.view.window.windowScene;
  [UIApplication.sharedApplication requestSceneSessionActivation:nil
                                                    userActivity:nil
                                                         options:options
                                                    errorHandler:^(NSError *error) {
    g_warning ("iOS opens no window: %s", error.localizedDescription.UTF8String);
  }];
}

static void
after (double seconds,
       void (^block) (void))
{
  NSTimer *timer = [NSTimer timerWithTimeInterval:seconds repeats:NO block:^(NSTimer *fired) { block (); }];

  [NSRunLoop.mainRunLoop addTimer:timer forMode:NSRunLoopCommonModes];
}

static gboolean
is_foreground (UIScene *scene)
{
  return scene.activationState == UISceneActivationStateForegroundActive ||
         scene.activationState == UISceneActivationStateForegroundInactive;
}

/* At the start iOS brings back the windows of the last time, in any order. The
 * program has only one, which has to be one that is seen. */
#define START_SECONDS 5
static double start_time;

/* A window that this file asked for, one that comes back, or one that the user
 * opened: then the program is asked to show something in it. */
static void
scene_connected (UIScene *scene)
{
  UIWindow *window = get_window (scene);
  GdkIOSRoot *found = nil;

  if (window == nil)
    return;
  for (GdkIOSRoot *root in roots)
    if (root.view.window == window)
      return;
  for (GdkIOSRoot *root in roots)
    if (root.view.window == nil && root.session != nil && [root.session isEqual:scene.session])
      found = root;
  for (GdkIOSRoot *root in roots)
    if (found == nil && root.view.window == nil)
      found = root;
  if (found != nil)
    {
      attach (found, window);
      if (found.owner != NULL)
        _gdk_ios_root_activate ((__bridge gpointer) found.view);
      return;
    }

  if (!is_foreground (scene))
    {
      /* it comes here again when it is seen */
      if (CACurrentMediaTime () - start_time < START_SECONDS)
        close_session (scene.session);
      return;
    }
  for (GdkIOSRoot *root in roots)
    if (CACurrentMediaTime () - start_time < START_SECONDS && !is_foreground (root.view.window.windowScene))
      {
        UISceneSession *old = root.session;

        [root.view removeFromSuperview];
        [root.topStrip removeFromSuperview];
        attach (root, window);
        _gdk_ios_display_set_suspended (gdk_ios_display_get_instance (), root.monitor, FALSE);
        close_session (old);
        return;
      }

  found = add_root ();
  attach (found, window);
  if (g_application_get_default () != NULL)
    g_application_activate (g_application_get_default ());
  after (2, ^{
    if (found.owner == NULL && roots.count > 1 && [roots containsObject:found])
      remove_root (found);
  });
}

/* The view of a window that is gone; the last one waits for the next window. */
static void
check_closed (void)
{
  NSSet<UISceneSession *> *open = UIApplication.sharedApplication.openSessions;

  for (GdkIOSRoot *root in [roots copy])
    {
      if (root.view.window != nil || root.session == nil || [open containsObject:root.session] || roots.count < 2)
        continue;
      if (root.owner == NULL)
        {
          remove_root (root);
          continue;
        }
      root.session = nil;
      _gdk_ios_display_deliver_event (gdk_ios_display_get_instance (), gdk_delete_event_new (root.owner));
      /* the program can refuse, or ask whether to save */
      after (1, ^{
        if ([roots containsObject:root] && root.owner != NULL && root.view.window == nil)
          request_window ();
      });
    }
}

static void
watch_scenes (void)
{
  NSNotificationCenter *center = NSNotificationCenter.defaultCenter;

  /* the app makes its window after this, and only then is it found */
  [center addObserverForName:UISceneWillConnectNotification object:nil queue:nil usingBlock:^(NSNotification *note) {
    UIScene *scene = note.object;

    after (0.3, ^{ scene_connected (scene); });
  }];
  [center addObserverForName:UISceneDidDisconnectNotification object:nil queue:nil usingBlock:^(NSNotification *note) {
    for (GdkIOSRoot *root in roots)
      if ([root.session isEqual:((UIScene *) note.object).session])
        {
          [root.view removeFromSuperview];
          [root.topStrip removeFromSuperview];
        }
    after (0.5, ^{ check_closed (); });
  }];
  [center addObserverForName:UIApplicationDidBecomeActiveNotification object:nil queue:nil usingBlock:^(NSNotification *note) {
    after (0.5, ^{ check_closed (); });
  }];
  for (NSNotificationName name in @[ UISceneDidEnterBackgroundNotification, UISceneWillEnterForegroundNotification ])
    [center addObserverForName:name object:nil queue:nil usingBlock:^(NSNotification *note) {
      for (GdkIOSRoot *root in roots)
        if ([root.session isEqual:((UIScene *) note.object).session] && root.monitor != NULL)
          _gdk_ios_display_set_suspended (gdk_ios_display_get_instance (), root.monitor,
                                          note.name == UISceneDidEnterBackgroundNotification);
      if (note.name == UISceneWillEnterForegroundNotification)
        after (0.3, ^{ scene_connected (note.object); });
    }];
}

gboolean
_gdk_ios_root_attach (void)
{
  UIWindow *window = nil;

  if (roots.count > 0)
    return TRUE;

  for (UIScene *scene in UIApplication.sharedApplication.connectedScenes)
    if (window == nil || scene.activationState == UISceneActivationStateForegroundActive)
      window = get_window (scene) ?: window;
  if (window == nil)
    return FALSE;

  roots = [NSMutableArray new];
  active = add_root ();
  attach (active, window);
  start_time = CACurrentMediaTime ();
  watch_scenes ();
  /* those that were there before */
  for (UIScene *scene in UIApplication.sharedApplication.connectedScenes)
    after (0.3, ^{ scene_connected (scene); });

  return TRUE;
}

GdkIOSMonitor *
_gdk_ios_root_add_first_monitor (GdkDisplay *display)
{
  GdkIOSRoot *root = roots.firstObject;

  root.monitor = _gdk_ios_monitor_new (display, (__bridge gpointer) root.view);

  return root.monitor;
}

/* The window that SURFACE is in: that of the toplevel it belongs to */
static GdkIOSRoot *
find_root (GdkSurface *surface)
{
  while (surface != NULL && (surface->parent != NULL || surface->transient_for != NULL))
    surface = surface->parent != NULL ? surface->parent : surface->transient_for;
  for (GdkIOSRoot *root in roots)
    if (root.owner == surface)
      return root;

  return roots.firstObject;
}

/* A toplevel is about to be shown */
void
_gdk_ios_root_claim (GdkSurface *surface)
{
  static gboolean told = FALSE;

  /* for the app around the program, which shows a failed start */
  if (!told)
    [NSNotificationCenter.defaultCenter postNotificationName:@"GdkIOSFirstWindow" object:nil];
  told = TRUE;

  if (surface->transient_for != NULL || find_root (surface).owner == surface)
    return;

  for (GdkIOSRoot *root in roots)
    if (root.owner == NULL)
      {
        root.owner = surface;
        return;
      }
  if (!has_several ())
    return;

  add_root ().owner = surface;
  request_window ();
}

/* A toplevel is hidden or destroyed. The last window stays: iOS has no app
 * without one. */
void
_gdk_ios_root_release (GdkSurface *surface)
{
  for (GdkIOSRoot *root in [roots copy])
    if (root.owner == surface)
      {
        root.owner = NULL;
        if (has_several () && roots.count > 1)
          remove_root (root);
      }
}

gboolean
_gdk_ios_root_is_window (GdkSurface *surface)
{
  return find_root (surface).owner == surface;
}

gpointer
_gdk_ios_root_get_view (GdkSurface *surface)
{
  return (__bridge gpointer) find_root (surface).view;
}

int
_gdk_ios_root_get_offset (GdkSurface *surface)
{
  return find_root (surface).view.offset;
}

GdkMonitor *
_gdk_ios_root_get_monitor (GdkSurface *surface)
{
  return GDK_MONITOR (find_root (surface).monitor);
}

void
_gdk_ios_root_set_title (GdkSurface *surface,
                         const char *title)
{
  if (has_several () && _gdk_ios_root_is_window (surface))
    find_root (surface).view.window.windowScene.title = title != NULL ? @(title) : nil;
}

/* The user works in the window of VIEW now */
void
_gdk_ios_root_activate (gpointer view)
{
  GdkIOSDisplay *display = gdk_ios_display_get_instance ();

  if (active.view == (__bridge GdkIOSView *) view)
    return;
  for (GdkIOSRoot *root in roots)
    if (root.view == (__bridge GdkIOSView *) view)
      active = root;
  if (display != NULL)
    _gdk_ios_display_raise (display, active.monitor);
}

void
_gdk_ios_root_update_monitors (void)
{
  for (GdkIOSRoot *root in roots)
    if (root.monitor != NULL)
      _gdk_ios_monitor_update (root.monitor, (__bridge gpointer) root.view);
}

static UIColor *
color_from_argb (guint32 argb)
{
  return [UIColor colorWithRed:((argb >> 16) & 255) / 255.0
                         green:((argb >> 8) & 255) / 255.0
                          blue:(argb & 255) / 255.0
                         alpha:1];
}

/* What is around the view takes the colors at the edges of the window, and
 * the clock is black or white, as TOP needs. */
void
_gdk_ios_root_set_edge_colors (GdkSurface *surface,
                               guint32     top,
                               guint32     bottom)
{
  GdkIOSRoot *root = find_root (surface);
  UIViewController *controller = root.view.window.rootViewController;
  UIUserInterfaceStyle style;
  guint luminance = 299 * ((top >> 16) & 255) + 587 * ((top >> 8) & 255) + 114 * (top & 255);

  if (controller == nil || (top == root.topColor && bottom == root.bottomColor))
    return;

  root.topColor = top;
  root.bottomColor = bottom;
  root.topStrip.backgroundColor = color_from_argb (top);
  controller.view.backgroundColor = color_from_argb (bottom);
  style = luminance < 128000 ? UIUserInterfaceStyleDark : UIUserInterfaceStyleLight;
  if (controller.overrideUserInterfaceStyle != style)
    {
      controller.overrideUserInterfaceStyle = style;
      _gdk_ios_text_input_restyle ();
    }
}

gpointer
_gdk_ios_root_get_root_view (void)
{
  return (__bridge gpointer) active.view;
}

double
_gdk_ios_root_get_scale (void)
{
  UIWindow *window = active.view.window ?: roots.firstObject.view.window;

  return window != nil ? window.screen.scale : 1.0;
}
