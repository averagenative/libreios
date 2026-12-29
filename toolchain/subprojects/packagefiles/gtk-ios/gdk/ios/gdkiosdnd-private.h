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

#include "gdkdrag.h"
#include "gdktexture.h"

G_BEGIN_DECLS

/* A finger rests at X, Y of SURFACE, and iOS wants to know whether something
 * can be dragged from there. If so GTK calls gdk_drag_begin() inside of it, and
 * gives a picture (transfer full) and its place in SURFACE. */
typedef gboolean (* GdkIOSLiftFunc) (GdkSurface       *surface,
                                     double            x,
                                     double            y,
                                     GdkTexture      **picture,
                                     graphene_rect_t  *area);

void     _gdk_ios_dnd_set_lift_func (GdkIOSLiftFunc      func);
/* VIEW is the UIView that gets the touches */
void     _gdk_ios_dnd_install       (gpointer            view);
GdkDrag *_gdk_ios_dnd_drag_begin    (GdkSurface         *surface,
                                     GdkDevice          *device,
                                     GdkContentProvider *content,
                                     GdkDragAction       actions,
                                     double              dx,
                                     double              dy);

G_END_DECLS
