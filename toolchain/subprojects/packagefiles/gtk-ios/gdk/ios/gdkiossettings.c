/*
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

#import <UIKit/UIKit.h>

#include "gdkdisplayprivate.h"
#include "gdkiosroot-private.h"
#include "gdkiossettings-private.h"

/* As in gtkenums.h, which GDK does not know */
enum { COLOR_SCHEME_DARK = 2, COLOR_SCHEME_LIGHT = 3 };
enum { CONTRAST_NO_PREFERENCE = 1, CONTRAST_MORE = 2 };
enum { MOTION_NO_PREFERENCE = 0, MOTION_REDUCE = 1 };

/* The largest sizes for people with weak eyes are three times the usual. GTK
 * does not wrap a row of buttons, and a window that is wider than the screen
 * is worse than smaller text. */
#define MAX_TEXT_SCALE 2.0

/* It has a window of its own behind the app, for _gdk_ios_root_set_edge_colors()
 * changes the style of the app's window. */
@interface GdkIOSSettingsView : UIView
@end

typedef struct
{
  int scheme;
  int contrast;
  int motion;
  int dpi;
} Settings;

static GdkDisplay *the_display;
static UIWindow *window;
static GdkIOSSettingsView *view;
static Settings current;

static Settings
read_settings (void)
{
  UITraitCollection *traits = view.traitCollection;
  UIFont *font = [UIFont preferredFontForTextStyle:UIFontTextStyleBody
                     compatibleWithTraitCollection:traits];
  /* 17 points at the size that iOS comes with */
  double scale = CLAMP (font.pointSize / 17, 0.5, MAX_TEXT_SCALE);

  return (Settings) {
    .scheme = traits.userInterfaceStyle == UIUserInterfaceStyleDark ? COLOR_SCHEME_DARK : COLOR_SCHEME_LIGHT,
    .contrast = traits.accessibilityContrast == UIAccessibilityContrastHigh ? CONTRAST_MORE : CONTRAST_NO_PREFERENCE,
    .motion = UIAccessibilityIsReduceMotionEnabled () ? MOTION_REDUCE : MOTION_NO_PREFERENCE,
    .dpi = (int) (96 * 1024 * scale),
  };
}

static void
update_settings (void)
{
  Settings old = current;

  /* iOS switches to the other style and back for its pictures of the app */
  if (UIApplication.sharedApplication.applicationState == UIApplicationStateBackground)
    return;

  current = read_settings ();
  if (old.scheme != current.scheme)
    gdk_display_setting_changed (the_display, "gtk-interface-color-scheme");
  if (old.contrast != current.contrast)
    gdk_display_setting_changed (the_display, "gtk-interface-contrast");
  if (old.motion != current.motion)
    gdk_display_setting_changed (the_display, "gtk-interface-reduced-motion");
  if (old.dpi != current.dpi)
    gdk_display_setting_changed (the_display, "gtk-xft-dpi");
}

@implementation GdkIOSSettingsView
- (void)traitCollectionDidChange:(UITraitCollection *)previous
{
  [super traitCollectionDidChange:previous];
  update_settings ();
}
@end

void
_gdk_ios_settings_watch (GdkDisplay *display)
{
  UIView *root = (__bridge UIView *) _gdk_ios_root_get_root_view ();
  NSNotificationCenter *center = NSNotificationCenter.defaultCenter;

  the_display = display;
  view = [[GdkIOSSettingsView alloc] initWithFrame:CGRectZero];
  window = [[UIWindow alloc] initWithWindowScene:root.window.windowScene];
  window.rootViewController = [UIViewController new];
  window.windowLevel = UIWindowLevelNormal - 1;
  window.userInteractionEnabled = NO;
  [window.rootViewController.view addSubview:view];
  window.hidden = NO;
  current = read_settings ();

  for (NSNotificationName name in @[ UIAccessibilityReduceMotionStatusDidChangeNotification,
                                     UIApplicationWillEnterForegroundNotification,
                                     UIApplicationDidBecomeActiveNotification ])
    [center addObserverForName:name
                        object:nil
                         queue:NSOperationQueue.mainQueue
                    usingBlock:^(NSNotification *note) { update_settings (); }];
}

gboolean
_gdk_ios_settings_get (const char *name,
                       GValue     *value)
{
  if (view == nil)
    return FALSE;

  if (g_strcmp0 (name, "gtk-interface-color-scheme") == 0)
    g_value_set_enum (value, current.scheme);
  else if (g_strcmp0 (name, "gtk-interface-contrast") == 0)
    g_value_set_enum (value, current.contrast);
  else if (g_strcmp0 (name, "gtk-interface-reduced-motion") == 0)
    g_value_set_enum (value, current.motion);
  else if (g_strcmp0 (name, "gtk-xft-dpi") == 0)
    g_value_set_int (value, current.dpi);
  else
    return FALSE;

  return TRUE;
}
