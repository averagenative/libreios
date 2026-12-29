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

#import <UIKit/UIKit.h>

#include "gdkiosdisplay-private.h"
#include "gdkiosdnd-private.h"
#include "gdkiosroot-private.h"
#include "gdkiosview-private.h"

/* GTK draws into one view, which fills the window of the app except for what
 * the clock, the Dynamic Island, the home indicator and the keyboard cover. The app has to
 * have a window with a root view controller before gtk_init(). */
static GdkIOSView *root_view;
static UIView *top_strip;
static guint32 top_color;
static guint32 bottom_color;

gboolean
_gdk_ios_root_attach (void)
{
  UIWindow *window = nil;
  UIView *parent;

  if (root_view != nil)
    return TRUE;

  for (UIScene *scene in UIApplication.sharedApplication.connectedScenes)
    {
      if (![scene isKindOfClass:[UIWindowScene class]])
        continue;
      for (UIWindow *candidate in ((UIWindowScene *) scene).windows)
        if (candidate.rootViewController != nil && (window == nil || candidate.isKeyWindow))
          window = candidate;
    }
  if (window == nil)
    return FALSE;

  parent = window.rootViewController.view;
  root_view = [[GdkIOSView alloc] initWithFrame:parent.bounds];
  _gdk_ios_dnd_install ((__bridge gpointer) root_view);
  root_view.translatesAutoresizingMaskIntoConstraints = NO;
  top_strip = [[UIView alloc] initWithFrame:CGRectZero];
  top_strip.translatesAutoresizingMaskIntoConstraints = NO;
  [parent addSubview:top_strip];
  [parent addSubview:root_view];
  [NSLayoutConstraint activateConstraints:@[
    [root_view.topAnchor constraintEqualToAnchor:parent.safeAreaLayoutGuide.topAnchor],
    [root_view.bottomAnchor constraintEqualToAnchor:parent.keyboardLayoutGuide.topAnchor],
    [root_view.leadingAnchor constraintEqualToAnchor:parent.safeAreaLayoutGuide.leadingAnchor],
    [root_view.trailingAnchor constraintEqualToAnchor:parent.safeAreaLayoutGuide.trailingAnchor],
    [top_strip.topAnchor constraintEqualToAnchor:parent.topAnchor],
    [top_strip.bottomAnchor constraintEqualToAnchor:root_view.topAnchor],
    [top_strip.leadingAnchor constraintEqualToAnchor:parent.leadingAnchor],
    [top_strip.trailingAnchor constraintEqualToAnchor:parent.trailingAnchor],
  ]];
  [parent layoutIfNeeded];
  [root_view becomeFirstResponder];

  return TRUE;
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
_gdk_ios_root_set_edge_colors (guint32 top,
                               guint32 bottom)
{
  UIViewController *controller = root_view.window.rootViewController;
  guint luminance = 299 * ((top >> 16) & 255) + 587 * ((top >> 8) & 255) + 114 * (top & 255);

  if (controller == nil || (top == top_color && bottom == bottom_color))
    return;

  top_color = top;
  bottom_color = bottom;
  top_strip.backgroundColor = color_from_argb (top);
  controller.view.backgroundColor = color_from_argb (bottom);
  controller.overrideUserInterfaceStyle =
      luminance < 128000 ? UIUserInterfaceStyleDark : UIUserInterfaceStyleLight;
}

gpointer
_gdk_ios_root_get_root_view (void)
{
  return (__bridge gpointer) root_view;
}

double
_gdk_ios_root_get_scale (void)
{
  return root_view.window != nil ? root_view.window.screen.scale : 1.0;
}

void
_gdk_ios_root_get_bounds (int *width,
                          int *height)
{
  *width = (int) floor (root_view.bounds.size.width);
  *height = (int) floor (root_view.bounds.size.height);
}

int
_gdk_ios_root_get_refresh_milli_hz (void)
{
  NSInteger rate = root_view.window != nil ? root_view.window.screen.maximumFramesPerSecond : 0;

  return (int) (rate > 0 ? rate : 60) * 1000;
}
