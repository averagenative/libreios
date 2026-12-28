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
#include "gdkiosroot-private.h"
#include "gdkiosview-private.h"

/* GTK draws into one view that fills the window of the app. The app has to
 * have a window with a root view controller before gtk_init(). */
static GdkIOSView *root_view;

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
  root_view.autoresizingMask =
      UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
  [parent addSubview:root_view];
  [root_view becomeFirstResponder];

  return TRUE;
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
