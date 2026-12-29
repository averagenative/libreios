/*
 * Copyright (c) 2026 The GTK Team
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
 * From https://gitlab.gnome.org/GNOME/gtk/-/merge_requests/10910 (commit
 * fde28f5b) by taozuhong. Changed by the LibreiOS project in 2026.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#include "config.h"

#import <UIKit/UIKit.h>

#include "gdkiosroot-private.h"
#include "gdkiosview-private.h"
#include "gdkiosmonitor-private.h"

G_DEFINE_TYPE (GdkIOSMonitor, gdk_ios_monitor, GDK_TYPE_MONITOR)

static void
gdk_ios_monitor_class_init (GdkIOSMonitorClass *klass)
{
}

static void
gdk_ios_monitor_init (GdkIOSMonitor *self)
{
}

/* VIEW is the UIView of the window that the monitor stands for */
void
_gdk_ios_monitor_update (GdkIOSMonitor *self,
                         gpointer       view)
{
  GdkIOSView *root = (__bridge GdkIOSView *) view;
  UIScreen *screen = root.window != nil ? root.window.screen : UIScreen.mainScreen;
  GdkRectangle geometry = { root.offset, 0, (int) floor (root.bounds.size.width), (int) floor (root.bounds.size.height) };

  gdk_monitor_set_geometry (GDK_MONITOR (self), &geometry);
  gdk_monitor_set_scale (GDK_MONITOR (self), screen.scale);
  gdk_monitor_set_refresh_rate (GDK_MONITOR (self), (int) MAX (screen.maximumFramesPerSecond, 60) * 1000);
  gdk_monitor_set_connector (GDK_MONITOR (self), "ios-0");
  gdk_monitor_set_model (GDK_MONITOR (self), "iOS display");
  gdk_monitor_set_manufacturer (GDK_MONITOR (self), "Apple");
  gdk_monitor_set_subpixel_layout (GDK_MONITOR (self), GDK_SUBPIXEL_LAYOUT_NONE);
}

GdkIOSMonitor *
_gdk_ios_monitor_new (GdkDisplay *display,
                      gpointer    view)
{
  GdkIOSMonitor *self = g_object_new (GDK_TYPE_IOS_MONITOR,
                                      "display", display,
                                      NULL);

  _gdk_ios_monitor_update (self, view);

  return self;
}
