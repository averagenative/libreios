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

#include "gtk/gtkimcontextiosprivate.h"
#include "gtk/gtkimcontextsimple.h"
#include "gtk/gtkimmoduleprivate.h"
#include "gtk/gtkeditable.h"
#include "gtk/gtknative.h"
#include "gtk/gtktext.h"
#include "gtk/gtktextview.h"
#include "gtk/gtkwidget.h"

#include "gdk/gdkkeysyms.h"
#include "gdk/ios/gdkiosevents-private.h"

#include "gdk/ios/gdkiostextinput-private.h"

typedef struct
{
  GtkIMContextSimple parent_instance;
  GtkWidget *widget; /* the one that owns the context */
  GdkRectangle cursor;
  char *composed;    /* NULL for none */
  int composed_cursor;
  gboolean focused;
} GtkIMContextIOS;

typedef struct
{
  GtkIMContextSimpleClass parent_class;
} GtkIMContextIOSClass;

G_DEFINE_TYPE_WITH_CODE (GtkIMContextIOS, gtk_im_context_ios, GTK_TYPE_IM_CONTEXT_SIMPLE,
                         gtk_im_module_ensure_extension_point ();
                         g_io_extension_point_implement (GTK_IM_MODULE_EXTENSION_POINT_NAME,
                                                         g_define_type_id, "ios", 0))

/* The text widgets of GTK tell the place of each character. Of any other
 * widget only the text around the cursor and its place are known. */

static gboolean
get_text (gpointer    data,
          GdkIOSText *text)
{
  GtkIMContextIOS *self = data;
  char *string = NULL;
  int cursor, anchor;

  if (!gtk_im_context_get_surrounding_with_selection (data, &string, &cursor, &anchor) || string == NULL)
    return FALSE;

  text->text = string;
  text->cursor = g_utf8_strlen (string, cursor);
  text->anchor = g_utf8_strlen (string, anchor);
  text->base = 0;
  if (GTK_IS_TEXT_VIEW (self->widget))
    {
      GtkTextBuffer *buffer = gtk_text_view_get_buffer (GTK_TEXT_VIEW (self->widget));
      GtkTextIter iter;

      gtk_text_buffer_get_iter_at_mark (buffer, &iter, gtk_text_buffer_get_insert (buffer));
      text->base = gtk_text_iter_get_offset (&iter) - text->cursor;
    }

  return TRUE;
}

static void
commit (gpointer    data,
        const char *text)
{
  g_signal_emit_by_name (data, "commit", text);
}

static void
remove_text (gpointer data,
             int      offset,
             int      length)
{
  gtk_im_context_delete_surrounding (data, offset, length);
}

static void
select_text (gpointer data,
             int      cursor,
             int      anchor)
{
  GtkIMContextIOS *self = data;
  GdkIOSText text;

  if (!get_text (data, &text))
    return;
  g_free (text.text);

  if (GTK_IS_TEXT (self->widget))
    gtk_editable_select_region (GTK_EDITABLE (self->widget), anchor, cursor);
  else if (GTK_IS_TEXT_VIEW (self->widget))
    {
      GtkTextBuffer *buffer = gtk_text_view_get_buffer (GTK_TEXT_VIEW (self->widget));
      GtkTextIter a, b;

      gtk_text_buffer_get_iter_at_offset (buffer, &a, text.base + cursor);
      gtk_text_buffer_get_iter_at_offset (buffer, &b, text.base + anchor);
      gtk_text_buffer_select_range (buffer, &a, &b);
    }
  else
    {
      int steps = cursor - text.cursor;
      guint keyval = steps < 0 ? GDK_KEY_Left : GDK_KEY_Right;
      guint keycode = steps < 0 ? UIKeyboardHIDUsageKeyboardLeftArrow : UIKeyboardHIDUsageKeyboardRightArrow;

      for (steps = MIN (ABS (steps), 1000); steps > 0; steps--)
        {
          _gdk_ios_events_deliver_key (GDK_KEY_PRESS, keycode, keyval, 0);
          _gdk_ios_events_deliver_key (GDK_KEY_RELEASE, keycode, keyval, 0);
        }
    }
}

static void
compose (gpointer    data,
         const char *text,
         int         cursor)
{
  GtkIMContextIOS *self = data;
  gboolean before = self->composed != NULL;

  if (!before && *text == '\0')
    return;

  g_free (self->composed);
  self->composed = *text != '\0' ? g_strdup (text) : NULL;
  self->composed_cursor = cursor;
  if (!before)
    g_signal_emit_by_name (self, "preedit-start");
  g_signal_emit_by_name (self, "preedit-changed");
  if (self->composed == NULL)
    g_signal_emit_by_name (self, "preedit-end");
}

static GdkSurface *
get_caret (gpointer      data,
           int           offset,
           GdkRectangle *caret)
{
  GtkIMContextIOS *self = data;
  GtkNative *native = self->widget != NULL ? gtk_widget_get_native (self->widget) : NULL;
  graphene_rect_t rect;
  graphene_point_t point;
  double x, y;

  if (native == NULL)
    return NULL;

  *caret = self->cursor;
  if (GTK_IS_TEXT (self->widget))
    {
      gtk_text_compute_cursor_extents (GTK_TEXT (self->widget), offset, &rect, NULL);
      *caret = (GdkRectangle) { rect.origin.x, rect.origin.y, 0, rect.size.height };
    }
  else if (GTK_IS_TEXT_VIEW (self->widget))
    {
      GtkTextView *view = GTK_TEXT_VIEW (self->widget);
      GtkTextIter iter;
      GdkIOSText text;

      if (get_text (data, &text))
        {
          g_free (text.text);
          gtk_text_buffer_get_iter_at_offset (gtk_text_view_get_buffer (view), &iter, text.base + offset);
          gtk_text_view_get_cursor_locations (view, &iter, caret, NULL);
          gtk_text_view_buffer_to_window_coords (view, GTK_TEXT_WINDOW_WIDGET,
                                                 caret->x, caret->y, &caret->x, &caret->y);
        }
    }

  if (!gtk_widget_compute_point (self->widget, GTK_WIDGET (native),
                                 &GRAPHENE_POINT_INIT (caret->x, caret->y), &point))
    return NULL;
  gtk_native_get_surface_transform (native, &x, &y);
  caret->x = point.x + x;
  caret->y = point.y + y;

  return gtk_native_get_surface (native);
}

static const GdkIOSTextClient text_client = {
  get_text, commit, remove_text, select_text, compose, get_caret
};

static GdkIOSTextTraits
get_traits (GtkIMContextIOS *self)
{
  GtkInputPurpose purpose;
  GtkInputHints hints;
  GdkIOSTextTraits traits = { UIKeyboardTypeDefault, UITextAutocapitalizationTypeNone, FALSE, FALSE };

  g_object_get (self, "input-purpose", &purpose, "input-hints", &hints, NULL);

  if (hints & GTK_INPUT_HINT_UPPERCASE_CHARS)
    traits.capitals = UITextAutocapitalizationTypeAllCharacters;
  else if (hints & GTK_INPUT_HINT_UPPERCASE_WORDS)
    traits.capitals = UITextAutocapitalizationTypeWords;
  else if (hints & GTK_INPUT_HINT_UPPERCASE_SENTENCES)
    traits.capitals = UITextAutocapitalizationTypeSentences;

  switch (purpose)
    {
    case GTK_INPUT_PURPOSE_DIGITS:
      traits.keyboard = UIKeyboardTypeNumberPad;
      break;
    case GTK_INPUT_PURPOSE_NUMBER:
      traits.keyboard = UIKeyboardTypeNumbersAndPunctuation;
      break;
    case GTK_INPUT_PURPOSE_PHONE:
      traits.keyboard = UIKeyboardTypePhonePad;
      break;
    case GTK_INPUT_PURPOSE_URL:
      traits.keyboard = UIKeyboardTypeURL;
      break;
    case GTK_INPUT_PURPOSE_EMAIL:
      traits.keyboard = UIKeyboardTypeEmailAddress;
      break;
    case GTK_INPUT_PURPOSE_NAME:
      traits.capitals = MAX (traits.capitals, (int) UITextAutocapitalizationTypeWords);
      break;
    case GTK_INPUT_PURPOSE_PASSWORD:
      traits.secret = TRUE;
      break;
    case GTK_INPUT_PURPOSE_PIN:
      traits.keyboard = UIKeyboardTypeNumberPad;
      traits.secret = TRUE;
      break;
    case GTK_INPUT_PURPOSE_TERMINAL:
      traits.keyboard = UIKeyboardTypeASCIICapable;
      break;
    case GTK_INPUT_PURPOSE_FREE_FORM:
      traits.correct = (hints & (GTK_INPUT_HINT_NO_SPELLCHECK | GTK_INPUT_HINT_PRIVATE)) == 0;
      break;
    case GTK_INPUT_PURPOSE_ALPHA:
    default:
      break;
    }

  return traits;
}

GtkWidget *
gtk_im_context_ios_get_active_widget (void)
{
  GtkIMContextIOS *self = _gdk_ios_text_input_get_client ();

  return self != NULL ? self->widget : NULL;
}

static void
update (GtkIMContextIOS *self)
{
  GtkInputHints hints;

  g_object_get (self, "input-hints", &hints, NULL);
  if (self->focused && (hints & GTK_INPUT_HINT_INHIBIT_OSK) == 0)
    {
      GdkIOSTextTraits traits = get_traits (self);

      _gdk_ios_text_input_start (&traits, &text_client, self);
    }
  else
    _gdk_ios_text_input_stop (self);
}

static void
gtk_im_context_ios_focus_in (GtkIMContext *context)
{
  GtkIMContextIOS *self = (GtkIMContextIOS *) context;

  self->focused = TRUE;
  update (self);
}

static void
gtk_im_context_ios_focus_out (GtkIMContext *context)
{
  GtkIMContextIOS *self = (GtkIMContextIOS *) context;

  _gdk_ios_text_input_finish (self);
  self->focused = FALSE;
  update (self);
}

static void
gtk_im_context_ios_reset (GtkIMContext *context)
{
  /* what is on the screen stays there */
  _gdk_ios_text_input_finish (context);
  GTK_IM_CONTEXT_CLASS (gtk_im_context_ios_parent_class)->reset (context);
  _gdk_ios_text_input_changed (context);
}

static void
gtk_im_context_ios_set_client_widget (GtkIMContext *context,
                                      GtkWidget    *widget)
{
  g_set_weak_pointer (&((GtkIMContextIOS *) context)->widget, widget);
}

static void
gtk_im_context_ios_set_cursor_location (GtkIMContext *context,
                                        GdkRectangle *area)
{
  ((GtkIMContextIOS *) context)->cursor = *area;
  _gdk_ios_text_input_changed (context);
}

static void
gtk_im_context_ios_get_preedit_string (GtkIMContext   *context,
                                       char          **text,
                                       PangoAttrList **attributes,
                                       int            *cursor)
{
  GtkIMContextIOS *self = (GtkIMContextIOS *) context;

  if (self->composed == NULL)
    {
      GTK_IM_CONTEXT_CLASS (gtk_im_context_ios_parent_class)->get_preedit_string (context, text, attributes, cursor);
      return;
    }

  if (text != NULL)
    *text = g_strdup (self->composed);
  if (attributes != NULL)
    {
      *attributes = pango_attr_list_new ();
      pango_attr_list_insert (*attributes, pango_attr_underline_new (PANGO_UNDERLINE_SINGLE));
    }
  if (cursor != NULL)
    *cursor = self->composed_cursor;
}

/* a tap into the widget that has the focus already */
static gboolean
gtk_im_context_ios_activate_osk (GtkIMContext *context,
                                 GdkEvent     *event)
{
  update ((GtkIMContextIOS *) context);

  return TRUE;
}

static void
gtk_im_context_ios_notify (GObject    *object,
                           GParamSpec *pspec)
{
  if (((GtkIMContextIOS *) object)->focused)
    update ((GtkIMContextIOS *) object);
  if (G_OBJECT_CLASS (gtk_im_context_ios_parent_class)->notify != NULL)
    G_OBJECT_CLASS (gtk_im_context_ios_parent_class)->notify (object, pspec);
}

static void
gtk_im_context_ios_finalize (GObject *object)
{
  GtkIMContextIOS *self = (GtkIMContextIOS *) object;

  _gdk_ios_text_input_stop (object);
  g_clear_weak_pointer (&self->widget);
  g_free (self->composed);

  G_OBJECT_CLASS (gtk_im_context_ios_parent_class)->finalize (object);
}

/* GtkIMContextSimple takes a letter with Command for text */
static gboolean
gtk_im_context_ios_filter_keypress (GtkIMContext *context,
                                    GdkEvent     *event)
{
  if (gdk_event_get_modifier_state (event) & GDK_META_MASK)
    return FALSE;

  return GTK_IM_CONTEXT_CLASS (gtk_im_context_ios_parent_class)->filter_keypress (context, event);
}

static void
gtk_im_context_ios_class_init (GtkIMContextIOSClass *klass)
{
  GtkIMContextClass *context_class = GTK_IM_CONTEXT_CLASS (klass);

  G_OBJECT_CLASS (klass)->finalize = gtk_im_context_ios_finalize;
  G_OBJECT_CLASS (klass)->notify = gtk_im_context_ios_notify;
  context_class->filter_keypress = gtk_im_context_ios_filter_keypress;
  context_class->focus_in = gtk_im_context_ios_focus_in;
  context_class->reset = gtk_im_context_ios_reset;
  context_class->set_client_widget = gtk_im_context_ios_set_client_widget;
  context_class->set_cursor_location = gtk_im_context_ios_set_cursor_location;
  context_class->get_preedit_string = gtk_im_context_ios_get_preedit_string;
  context_class->focus_out = gtk_im_context_ios_focus_out;
  context_class->activate_osk_with_event = gtk_im_context_ios_activate_osk;
}

static void
gtk_im_context_ios_init (GtkIMContextIOS *self)
{
}
