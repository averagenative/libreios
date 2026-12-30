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

/* The text around the cursor, as the text widget gives it. */
typedef struct
{
  char *text;
  int   cursor;  /* in characters of the text */
  int   anchor;  /* the other end of the selection */
  int   base;    /* where the text begins in the whole text of the widget */
} GdkIOSText;

/* What the input method does for UIKit. Offsets are in characters: those of
 * remove() from the cursor, the others from the start of the text. */
typedef struct
{
  gboolean (* get_text)  (gpointer      data,
                          GdkIOSText   *text);
  void     (* commit)    (gpointer      data,
                          const char   *text);
  void     (* remove)    (gpointer      data,
                          int           offset,
                          int           length);
  void     (* select)    (gpointer      data,
                          int           cursor,
                          int           anchor);
  /* the text being composed, "" for none */
  void     (* compose)   (gpointer      data,
                          const char   *text,
                          int           cursor);
  /* where the cursor would be, in the surface that is returned */
  GdkSurface * (* get_caret) (gpointer      data,
                              int           offset,
                              GdkRectangle *caret);
} GdkIOSTextClient;

/* The values are those of UITextInputTraits. */
typedef struct
{
  int      keyboard;
  int      capitals;
  gboolean secret;
  gboolean correct; /* corrections and suggestions */
} GdkIOSTextTraits;

void _gdk_ios_text_input_start   (const GdkIOSTextTraits *traits,
                                  const GdkIOSTextClient *client,
                                  gpointer                data);
void _gdk_ios_text_input_stop    (gpointer                data);
/* the text, the cursor or its place may have changed */
void _gdk_ios_text_input_changed (gpointer                data);
/* accept what is being composed */
void _gdk_ios_text_input_finish  (gpointer                data);
gboolean _gdk_ios_text_input_is_active (void);
void     _gdk_ios_text_input_hide_keyboard (void);
void     _gdk_ios_text_input_set_paste_func (void (*func) (void));
void     _gdk_ios_text_input_restyle (void);
/* the data of the last start(), NULL after stop() */
gpointer _gdk_ios_text_input_get_client (void);
/* the AccessKit adapter of SURFACE, and where the widget is; returns the view */
gpointer _gdk_ios_text_input_set_adapter (gpointer            adapter,
                                          GdkSurface         *surface,
                                          const GdkRectangle *area);
void     _gdk_ios_text_input_clear_adapter (gpointer         adapter);

/* One entry of the menu of a text: the name of an action and its label. */
typedef struct
{
  const char *action;
  const char *label;
} GdkIOSMenuItem;

typedef void (* GdkIOSMenuCallback) (gpointer    owner,
                                     const char *action);

/* the menu of iOS at AREA of the surface; OWNER is only compared */
void     _gdk_ios_text_menu_show    (GdkSurface           *surface,
                                     const GdkRectangle   *area,
                                     const GdkIOSMenuItem *items,
                                     int                   n_items,
                                     GdkIOSMenuCallback    callback,
                                     gpointer              owner);
void     _gdk_ios_text_menu_move    (GdkSurface           *surface,
                                     const GdkRectangle   *area,
                                     gpointer              owner);
void     _gdk_ios_text_menu_hide    (gpointer              owner);
/* also just after a touch closed it */
gboolean _gdk_ios_text_menu_is_open (gpointer              owner);

G_END_DECLS
