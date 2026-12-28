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

#include "gdkiosdisplay-private.h"

G_BEGIN_DECLS

typedef void (* GdkIOSTextFunc) (const char *text,
                                 gpointer    data);

/* The values are those of UITextInputTraits. */
typedef struct
{
  int      keyboard;
  int      capitals;
  gboolean secret;
} GdkIOSTextTraits;

void _gdk_ios_text_input_start (const GdkIOSTextTraits *traits,
                                GdkIOSTextFunc          commit,
                                gpointer                data);
void _gdk_ios_text_input_stop  (gpointer                data);
gboolean _gdk_ios_text_input_is_active (void);

G_END_DECLS
