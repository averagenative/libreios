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

#pragma once

#include "gdkiosmonitor-private.h"
#include "gdkiossurface-private.h"

G_BEGIN_DECLS

gboolean _gdk_ios_root_attach (void);
GdkIOSMonitor *_gdk_ios_root_add_first_monitor (GdkDisplay *display);

/* the UIView of the window that is in use, for what iOS shows by itself */
gpointer _gdk_ios_root_get_root_view (void);
double _gdk_ios_root_get_scale (void);
void _gdk_ios_root_activate (gpointer view);
void _gdk_ios_root_update_monitors (void);

/* the window of a surface */
void _gdk_ios_root_claim (GdkSurface *surface);
void _gdk_ios_root_release (GdkSurface *surface);
gboolean _gdk_ios_root_is_window (GdkSurface *surface);
gpointer _gdk_ios_root_get_view (GdkSurface *surface);
int _gdk_ios_root_get_offset (GdkSurface *surface);
GdkMonitor *_gdk_ios_root_get_monitor (GdkSurface *surface);
void _gdk_ios_root_set_title (GdkSurface *surface, const char *title);
void _gdk_ios_root_set_edge_colors (GdkSurface *surface, guint32 top, guint32 bottom);

G_END_DECLS
