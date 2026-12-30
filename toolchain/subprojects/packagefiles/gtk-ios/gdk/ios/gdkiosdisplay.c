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
#include "gdkconfig.h"

#import <UIKit/UIKit.h>

#include "gdkdebugprivate.h"

#include "gdkioscairocontext-private.h"
#include "gdkiosclipboard-private.h"
#include "gdkiosdevice-private.h"
#include "gdkiosdisplay-private.h"
#include "gdkiosroot-private.h"
#include "gdkiossettings-private.h"
#include "gdkioskeymap-private.h"
#include "gdkiossurface-private.h"
#ifdef GDK_RENDERING_VULKAN
#include "gdkiosvulkancontext-private.h"
#endif

static GdkIOSDisplay *the_display;

GdkIOSDisplay *
gdk_ios_display_get_instance (void)
{
  return the_display;
}

/* Emit queued input events at GDK_PRIORITY_EVENTS from the GLib context,
 * just like the desktop backends. Emitting them from inside a frame-clock
 * signal handler would allow a click that closes a window to destroy the
 * surface the handler is running for. */
typedef struct
{
  GSource source;
  GdkDisplay *display;
} GdkIOSEventSource;

static gboolean
gdk_ios_event_source_prepare (GSource *source,
                              int *timeout)
{
  GdkDisplay *display = ((GdkIOSEventSource *) source)->display;

  *timeout = -1;

  return _gdk_event_queue_find_first (display) != NULL;
}

static gboolean
gdk_ios_event_source_check (GSource *source)
{
  GdkDisplay *display = ((GdkIOSEventSource *) source)->display;

  return _gdk_event_queue_find_first (display) != NULL;
}

static gboolean
gdk_ios_event_source_dispatch (GSource *source,
                               GSourceFunc callback,
                               gpointer user_data)
{
  GdkDisplay *display = ((GdkIOSEventSource *) source)->display;
  GdkEvent *event = gdk_display_get_event (display);

  if (event != NULL)
    {
      _gdk_event_emit (event);
      gdk_event_unref (event);
    }

  return G_SOURCE_CONTINUE;
}

static GSourceFuncs gdk_ios_event_source_funcs = {
  gdk_ios_event_source_prepare,
  gdk_ios_event_source_check,
  gdk_ios_event_source_dispatch,
  NULL,
};

static void
gdk_ios_display_attach_event_source (GdkIOSDisplay *self)
{
  GSource *source = g_source_new (&gdk_ios_event_source_funcs,
                                  sizeof (GdkIOSEventSource));

  ((GdkIOSEventSource *) source)->display = GDK_DISPLAY (self);
  g_source_set_static_name (source, "GDK iOS event source");
  g_source_set_priority (source, GDK_PRIORITY_EVENTS);
  g_source_set_can_recurse (source, TRUE);
  g_source_attach (source, NULL);
  g_source_unref (source);
}

G_DEFINE_TYPE (GdkIOSDisplay, gdk_ios_display, GDK_TYPE_DISPLAY)

static const char *
gdk_ios_display_get_name (GdkDisplay *display)
{
  return "ios";
}

static void
gdk_ios_display_beep (GdkDisplay *display)
{
}

static void
gdk_ios_display_sync (GdkDisplay *display)
{
}

static void
gdk_ios_display_flush (GdkDisplay *display)
{
}

static void
gdk_ios_display_queue_events (GdkDisplay *display)
{
  /* Events are delivered synchronously on the UIKit main thread via
   * _gdk_ios_display_deliver_event(). */
}

static gulong
gdk_ios_display_get_next_serial (GdkDisplay *display)
{
  GdkIOSDisplay *self = GDK_IOS_DISPLAY (display);

  return ++self->next_serial;
}

static void
gdk_ios_display_notify_startup_complete (GdkDisplay *display,
                                         const char *startup_notification_id)
{
}

static GdkKeymap *
gdk_ios_display_get_keymap (GdkDisplay *display)
{
  GdkIOSDisplay *self = GDK_IOS_DISPLAY (display);

  return self->keymap;
}

static GdkSeat *
gdk_ios_display_get_default_seat (GdkDisplay *display)
{
  GdkIOSDisplay *self = GDK_IOS_DISPLAY (display);

  return self->seat;
}

static GListModel *
gdk_ios_display_get_monitors (GdkDisplay *display)
{
  GdkIOSDisplay *self = GDK_IOS_DISPLAY (display);

  return G_LIST_MODEL (self->monitors);
}

static gboolean
gdk_ios_display_get_setting (GdkDisplay *display,
                             const char *name,
                             GValue *value)
{
  if (g_strcmp0 (name, "gtk-double-click-time") == 0)
    {
      g_value_set_int (value, 400);
      return TRUE;
    }

  /* for all but the main window, see gtk_ios_window_is_main() */
  if (g_strcmp0 (name, "gtk-decoration-layout") == 0)
    {
      g_value_set_static_string (value, ":close");
      return TRUE;
    }

  return _gdk_ios_settings_get (name, value);
}

void
_gdk_ios_display_deliver_event (GdkIOSDisplay *self,
                                GdkEvent *event)
{
  GList *node = _gdk_event_queue_append (GDK_DISPLAY (self), event);

  _gdk_windowing_got_event (GDK_DISPLAY (self), node, event,
                            ++self->next_serial);
}

GdkIOSSurface *
_gdk_ios_display_surface_at (GdkIOSDisplay *self,
                             double x,
                             double y,
                             double *local_x,
                             double *local_y)
{
  GList *lists[] = { self->popups, self->toplevels };
  guint i;

  /* Popups stack above toplevels; both lists are most-recent-first so the
   * innermost submenu wins. Coordinates are root points. */
  for (i = 0; i < G_N_ELEMENTS (lists); i++)
    {
      for (GList *l = lists[i]; l != NULL; l = l->next)
        {
          GdkSurface *surface = GDK_SURFACE (l->data);

          if (!GDK_SURFACE_IS_MAPPED (surface))
            continue;

          if (x >= surface->x && y >= surface->y &&
              x < surface->x + surface->width &&
              y < surface->y + surface->height &&
              /* the handles of a text let touches through */
              (surface->input_region == NULL ||
               cairo_region_contains_point (surface->input_region,
                                            (int) (x - surface->x), (int) (y - surface->y))))
            {
              if (local_x)
                *local_x = x - surface->x;
              if (local_y)
                *local_y = y - surface->y;
              return GDK_IOS_SURFACE (l->data);
            }
        }
    }

  return NULL;
}

static void
gdk_ios_display_finalize (GObject *object)
{
  GdkIOSDisplay *self = GDK_IOS_DISPLAY (object);

  g_clear_object (&self->seat);
  g_clear_object (&self->monitors);
  g_clear_object (&self->keymap);
  g_list_free (self->toplevels);
  g_list_free (self->popups);

  if (the_display == self)
    the_display = NULL;

  G_OBJECT_CLASS (gdk_ios_display_parent_class)->finalize (object);
}

static void
gdk_ios_display_class_init (GdkIOSDisplayClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GdkDisplayClass *display_class = GDK_DISPLAY_CLASS (klass);

  object_class->finalize = gdk_ios_display_finalize;

  display_class->toplevel_type = GDK_TYPE_IOS_TOPLEVEL;
  display_class->popup_type = GDK_TYPE_IOS_POPUP;
  display_class->cairo_context_type = GDK_TYPE_IOS_CAIRO_CONTEXT;
#ifdef GDK_RENDERING_VULKAN
  display_class->vk_context_type = GDK_TYPE_IOS_VULKAN_CONTEXT;
  display_class->vk_extension_name = VK_EXT_METAL_SURFACE_EXTENSION_NAME;
#endif

  display_class->get_name = gdk_ios_display_get_name;
  display_class->beep = gdk_ios_display_beep;
  display_class->sync = gdk_ios_display_sync;
  display_class->flush = gdk_ios_display_flush;
  display_class->queue_events = gdk_ios_display_queue_events;
  display_class->get_next_serial = gdk_ios_display_get_next_serial;
  display_class->notify_startup_complete = gdk_ios_display_notify_startup_complete;
  display_class->get_keymap = gdk_ios_display_get_keymap;
  display_class->get_default_seat = gdk_ios_display_get_default_seat;
  display_class->get_monitors = gdk_ios_display_get_monitors;
  display_class->get_setting = gdk_ios_display_get_setting;
}

static void
gdk_ios_display_init (GdkIOSDisplay *self)
{
  self->monitors = g_list_store_new (GDK_TYPE_MONITOR);
}

/* The front toplevel has the keyboard focus. */
void
_gdk_ios_display_update_focus (GdkIOSDisplay *self)
{
  GdkSurface *front = self->toplevels != NULL ? GDK_SURFACE (self->toplevels->data) : NULL;

  if (front == self->focus)
    return;

  if (self->focus != NULL)
    {
      gdk_synthesize_surface_state (self->focus, GDK_TOPLEVEL_STATE_FOCUSED, 0);
      _gdk_ios_display_deliver_event (self, gdk_focus_event_new (self->focus, self->core_keyboard, FALSE));
    }
  self->focus = front;
  if (front != NULL)
    {
      gdk_synthesize_surface_state (front, 0, GDK_TOPLEVEL_STATE_FOCUSED);
      _gdk_ios_display_deliver_event (self, gdk_focus_event_new (front, self->core_keyboard, TRUE));
    }
}

/* SURFACE is about to go, and takes no more events. */
void
_gdk_ios_display_forget_surface (GdkIOSDisplay *self,
                                 GdkSurface    *surface)
{
  self->toplevels = g_list_remove (self->toplevels, surface);
  self->popups = g_list_remove (self->popups, surface);
  if (self->focus == surface)
    self->focus = NULL;
  _gdk_ios_root_release (surface);
  _gdk_ios_display_update_focus (self);
}

void
_gdk_ios_display_bounds_changed (void)
{
  if (the_display == NULL)
    return;

  _gdk_ios_root_update_monitors ();

  for (GList *l = the_display->toplevels; l != NULL; l = l->next)
    gdk_surface_request_layout (GDK_SURFACE (l->data));
}

/* The toplevels of a window come to the front, in the order that they had */
void
_gdk_ios_display_raise (GdkIOSDisplay *self,
                        GdkIOSMonitor *monitor)
{
  GList *front = NULL, *others = NULL;

  for (GList *l = self->toplevels; l != NULL; l = l->next)
    if (_gdk_ios_root_get_monitor (l->data) == GDK_MONITOR (monitor))
      front = g_list_append (front, l->data);
    else
      others = g_list_append (others, l->data);
  g_list_free (self->toplevels);
  self->toplevels = g_list_concat (front, others);
  _gdk_ios_display_update_focus (self);
}

/* MONITOR is NULL for all windows */
void
_gdk_ios_display_set_suspended (GdkIOSDisplay *self,
                                GdkIOSMonitor *monitor,
                                gboolean       suspended)
{
  for (GList *l = self->toplevels; l != NULL; l = l->next)
    if (monitor == NULL || _gdk_ios_root_get_monitor (l->data) == GDK_MONITOR (monitor))
      {
        _gdk_ios_surface_set_in_background (l->data, suspended);
        gdk_synthesize_surface_state (GDK_SURFACE (l->data),
                                      suspended ? 0 : GDK_TOPLEVEL_STATE_SUSPENDED,
                                      suspended ? GDK_TOPLEVEL_STATE_SUSPENDED : 0);
      }

#ifdef GDK_RENDERING_VULKAN
  /* nor may the last frame still be on its way to the GPU */
  if (suspended && GDK_DISPLAY (self)->vk_device != VK_NULL_HANDLE)
    {
      vkDeviceWaitIdle (GDK_DISPLAY (self)->vk_device);
      gdk_display_vulkan_pipeline_cache_save (GDK_DISPLAY (self));
    }
#endif

  /* The app stops soon after this returns, so let the program know now. */
  if (suspended)
    for (int i = 0; i < 20 && g_main_context_iteration (NULL, FALSE); i++)
      ;
}

/* The display lives as long as the app: the observers are never removed. */
static void
watch_app_state (GdkIOSDisplay *self)
{
  NSNotificationCenter *center = NSNotificationCenter.defaultCenter;

  [center addObserverForName:UIApplicationDidEnterBackgroundNotification
                      object:nil
                       queue:nil
                  usingBlock:^(NSNotification *note) { _gdk_ios_display_set_suspended (self, NULL, TRUE); }];
  [center addObserverForName:UIApplicationWillEnterForegroundNotification
                      object:nil
                       queue:nil
                  usingBlock:^(NSNotification *note) { _gdk_ios_display_set_suspended (self, NULL, FALSE); }];
}

GdkDisplay *
_gdk_ios_display_open (const char *display_name)
{
  GdkIOSDisplay *self;

  /* a frame that iOS refuses must not be the last one */
  g_setenv ("MVK_CONFIG_RESUME_LOST_DEVICE", "1", FALSE);
  GdkIOSMonitor *monitor;

  if (the_display != NULL)
    return GDK_DISPLAY (the_display);

  if (!_gdk_ios_root_attach ())
    {
      GDK_DEBUG (MISC, "The app has no window yet");
      return NULL;
    }

  self = g_object_new (GDK_TYPE_IOS_DISPLAY, NULL);
  the_display = self;

  gdk_ios_display_attach_event_source (self);

  self->keymap = g_object_new (GDK_TYPE_IOS_KEYMAP,
                               "display", self,
                               NULL);
  monitor = _gdk_ios_root_add_first_monitor (GDK_DISPLAY (self));
  g_list_store_append (self->monitors, monitor);
  g_object_unref (monitor);

  self->seat = GDK_SEAT (_gdk_ios_seat_new (GDK_DISPLAY (self)));
  self->core_pointer = gdk_seat_get_pointer (self->seat);
  self->core_keyboard = gdk_seat_get_keyboard (self->seat);
  self->touchscreen = GDK_IOS_SEAT (self->seat)->logical_touchscreen;
  gdk_display_add_seat (GDK_DISPLAY (self), self->seat);

#ifdef GDK_RENDERING_VULKAN
  /* Vulkan is MoltenVK over Metal here, and there is no OpenGL */
  gdk_display_set_prefer_vulkan (GDK_DISPLAY (self), TRUE);
#endif

  GDK_DISPLAY (self)->clipboard = _gdk_ios_clipboard_new (GDK_DISPLAY (self));
  watch_app_state (self);
  _gdk_ios_settings_watch (GDK_DISPLAY (self));

  g_signal_emit_by_name (self, "opened");

  return GDK_DISPLAY (self);
}
