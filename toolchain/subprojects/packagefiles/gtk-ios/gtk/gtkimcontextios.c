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

#include "gdk/ios/gdkiostextinput-private.h"

typedef struct
{
  GtkIMContextSimple parent_instance;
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

static void
on_text (const char *text,
         gpointer    data)
{
  g_signal_emit_by_name (data, "commit", text);
}

static GdkIOSTextTraits
get_traits (GtkIMContextIOS *self)
{
  GtkInputPurpose purpose;
  GtkInputHints hints;
  GdkIOSTextTraits traits = { UIKeyboardTypeDefault, UITextAutocapitalizationTypeNone, FALSE };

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
    case GTK_INPUT_PURPOSE_ALPHA:
    default:
      break;
    }

  return traits;
}

static void
update (GtkIMContextIOS *self)
{
  GtkInputHints hints;

  g_object_get (self, "input-hints", &hints, NULL);
  if (self->focused && (hints & GTK_INPUT_HINT_INHIBIT_OSK) == 0)
    {
      GdkIOSTextTraits traits = get_traits (self);

      _gdk_ios_text_input_start (&traits, on_text, self);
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

  self->focused = FALSE;
  update (self);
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
  _gdk_ios_text_input_stop (object);

  G_OBJECT_CLASS (gtk_im_context_ios_parent_class)->finalize (object);
}

static void
gtk_im_context_ios_class_init (GtkIMContextIOSClass *klass)
{
  GtkIMContextClass *context_class = GTK_IM_CONTEXT_CLASS (klass);

  G_OBJECT_CLASS (klass)->finalize = gtk_im_context_ios_finalize;
  G_OBJECT_CLASS (klass)->notify = gtk_im_context_ios_notify;
  context_class->focus_in = gtk_im_context_ios_focus_in;
  context_class->focus_out = gtk_im_context_ios_focus_out;
  context_class->activate_osk_with_event = gtk_im_context_ios_activate_osk;
}

static void
gtk_im_context_ios_init (GtkIMContextIOS *self)
{
}
