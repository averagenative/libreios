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

#include "gdkeventsprivate.h"

#include "gdkiosdisplay-private.h"
#include "gdkiosevents-private.h"
#include "gdkiosroot-private.h"
#include "gdkioskeysyms-private.h"

static double pointer_x;
static double pointer_y;
static GdkModifierType key_modifiers;
static GdkModifierType button_modifiers;
static GdkIOSSurface *pointer_surface; /* weak */

void
_gdk_ios_events_set_modifiers (GdkModifierType state)
{
  key_modifiers = state;
}

void
_gdk_ios_events_get_pointer_state (double *x,
                                   double *y,
                                   GdkModifierType *state)
{
  if (x)
    *x = pointer_x;
  if (y)
    *y = pointer_y;
  if (state)
    *state = key_modifiers | button_modifiers;
}

/* finger -> the surface that it came down on, which gets all its events */
static GHashTable *fingers;

/* Is a finger or a button of the mouse down? */
gboolean
_gdk_ios_events_is_pressed (void)
{
  return (fingers != NULL && g_hash_table_size (fingers) > 0) || button_modifiers != 0;
}

void
_gdk_ios_events_forget_surface (GdkIOSSurface *surface)
{
  GHashTableIter iter;
  gpointer value;

  if (fingers != NULL)
    {
      g_hash_table_iter_init (&iter, fingers);
      while (g_hash_table_iter_next (&iter, NULL, &value))
        if (value == surface)
          g_hash_table_iter_remove (&iter);
    }
  if (pointer_surface == surface)
    pointer_surface = NULL;
}

static guint32
event_time_now (void)
{
  return (guint32) (g_get_monotonic_time () / 1000);
}

static GdkIOSDisplay *
get_display (void)
{
  return gdk_ios_display_get_instance ();
}

/* FINGER is only compared: the address of the UITouch, which UIKit keeps
 * for as long as the finger is down. SECONDS is when the finger was there, on
 * the clock of g_get_monotonic_time(): after a slow frame several touches come
 * at once, and with the time of now a slow finger would look very fast. */
void
_gdk_ios_events_deliver_touch (GdkEventType type,
                               gpointer finger,
                               double seconds,
                               double x,
                               double y)
{
  static gpointer first_finger;
  GdkIOSDisplay *display = get_display ();
  GdkIOSSurface *target;
  GdkModifierType state = key_modifiers;

  if (display == NULL)
    return;
  if (fingers == NULL)
    fingers = g_hash_table_new (NULL, NULL);

  if (type == GDK_TOUCH_BEGIN)
    {
      target = _gdk_ios_display_surface_at (display, x, y, NULL, NULL);
      if (target == NULL)
        return;
      if (g_hash_table_size (fingers) == 0)
        first_finger = finger;
      g_hash_table_insert (fingers, finger, target);
    }
  else
    {
      target = g_hash_table_lookup (fingers, finger);
      if (target == NULL)
        return;
    }

  if (type == GDK_TOUCH_BEGIN || type == GDK_TOUCH_UPDATE)
    state |= GDK_BUTTON1_MASK;

  _gdk_ios_display_deliver_event (display,
                                  gdk_touch_event_new (type, finger,
                                                       GDK_SURFACE (target),
                                                       display->touchscreen,
                                                       (guint32) (gint64) (seconds * 1000), state,
                                                       x - GDK_SURFACE (target)->x,
                                                       y - GDK_SURFACE (target)->y,
                                                       NULL,
                                                       finger == first_finger));

  if (type == GDK_TOUCH_END || type == GDK_TOUCH_CANCEL)
    g_hash_table_remove (fingers, finger);
}

static void
update_pointer_surface (GdkIOSDisplay *display,
                        GdkIOSSurface *new_surface,
                        double x,
                        double y,
                        guint32 time)
{
  GdkModifierType state = key_modifiers | button_modifiers;

  if (new_surface == pointer_surface)
    return;

  if (pointer_surface != NULL)
    _gdk_ios_display_deliver_event (display,
                                    gdk_crossing_event_new (GDK_LEAVE_NOTIFY,
                                                            GDK_SURFACE (pointer_surface),
                                                            display->core_pointer,
                                                            time, state, x, y,
                                                            GDK_CROSSING_NORMAL,
                                                            GDK_NOTIFY_NONLINEAR));

  pointer_surface = new_surface;

  if (new_surface != NULL)
    _gdk_ios_display_deliver_event (display,
                                    gdk_crossing_event_new (GDK_ENTER_NOTIFY,
                                                            GDK_SURFACE (new_surface),
                                                            display->core_pointer,
                                                            time, state, x, y,
                                                            GDK_CROSSING_NORMAL,
                                                            GDK_NOTIFY_NONLINEAR));
}

void
_gdk_ios_events_deliver_motion (double x,
                                double y)
{
  GdkIOSDisplay *display = get_display ();
  GdkIOSSurface *target;
  double local_x = 0;
  double local_y = 0;
  guint32 time;

  if (display == NULL)
    return;

  pointer_x = x;
  pointer_y = y;

  target = _gdk_ios_display_surface_at (display, x, y, &local_x, &local_y);
  time = event_time_now ();
  update_pointer_surface (display, target, local_x, local_y, time);

  if (target == NULL)
    return;

  _gdk_ios_display_deliver_event (display,
                                  gdk_motion_event_new (GDK_SURFACE (target),
                                                        display->core_pointer,
                                                        NULL, time,
                                                        key_modifiers | button_modifiers,
                                                        local_x, local_y, NULL));
}

void
_gdk_ios_events_deliver_button (GdkEventType type,
                                guint button,
                                double x,
                                double y)
{
  GdkIOSDisplay *display = get_display ();
  GdkIOSSurface *target;
  double local_x = 0;
  double local_y = 0;
  guint32 time;
  GdkModifierType button_mask;
  GdkModifierType state;

  if (display == NULL || button < 1 || button > 9)
    return;

  pointer_x = x;
  pointer_y = y;

  target = _gdk_ios_display_surface_at (display, x, y, &local_x, &local_y);
  time = event_time_now ();
  update_pointer_surface (display, target, local_x, local_y, time);

  if (target == NULL)
    return;

  button_mask = (GdkModifierType) (GDK_BUTTON1_MASK << (button - 1));
  /* As elsewhere in GDK, the state is the one before the event */
  state = key_modifiers | button_modifiers;
  if (type == GDK_BUTTON_PRESS)
    button_modifiers |= button_mask;
  _gdk_ios_display_deliver_event (display,
                                  gdk_button_event_new (type,
                                                        GDK_SURFACE (target),
                                                        display->core_pointer,
                                                        NULL, time, state,
                                                        button, local_x, local_y, NULL));

  if (type == GDK_BUTTON_RELEASE)
    button_modifiers &= ~button_mask;
}

void
_gdk_ios_events_deliver_scroll (double dx,
                                double dy,
                                gboolean is_stop,
                                gboolean zoom)
{
  GdkIOSDisplay *display = get_display ();
  GdkIOSSurface *target;
  double local_x = 0;
  double local_y = 0;
  GdkModifierType state;

  if (display == NULL)
    return;

  target = _gdk_ios_display_surface_at (display,
                                        pointer_x, pointer_y,
                                        &local_x, &local_y);
  if (target == NULL)
    return;

  state = key_modifiers | button_modifiers;
  if (zoom)
    state |= GDK_CONTROL_MASK;

  _gdk_ios_display_deliver_event (display,
                                  gdk_scroll_event_new (GDK_SURFACE (target),
                                                        display->core_pointer,
                                                        NULL, event_time_now (),
                                                        state, dx, dy, is_stop,
                                                        GDK_SCROLL_UNIT_SURFACE,
                                                        GDK_SCROLL_RELATIVE_DIRECTION_UNKNOWN));
}

void
_gdk_ios_events_deliver_key (GdkEventType type,
                             guint keycode,
                             guint keyval,
                             GdkModifierType state)
{
  GdkIOSDisplay *display = get_display ();
  GdkSurface *target;
  gboolean is_modifier;
  guint normal;
  guint level;
  GdkTranslatedKey translated;
  GdkTranslatedKey no_lock;

  if (display == NULL || display->toplevels == NULL ||
      keyval == GDK_KEY_VoidSymbol)
    return;

  target = GDK_SURFACE (display->toplevels->data);
  is_modifier = ((keyval >= GDK_KEY_Shift_L && keyval <= GDK_KEY_Hyper_R) ||
                 keyval == GDK_KEY_Caps_Lock);

  normal = _gdk_ios_keysyms_translate_keycode (keycode, FALSE);
  level = (normal != GDK_KEY_VoidSymbol && normal != keyval) ? 1 : 0;

  translated.keyval = keyval;
  translated.consumed = level ? GDK_SHIFT_MASK : 0;
  translated.layout = 0;
  translated.level = level;

  no_lock = translated;
  no_lock.consumed = 0;

  _gdk_ios_display_deliver_event (display,
                                  gdk_key_event_new (type, target,
                                                     display->core_keyboard,
                                                     event_time_now (),
                                                     keycode, state, is_modifier,
                                                     &translated, &no_lock, NULL));
}
