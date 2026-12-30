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

#import <QuartzCore/CADisplayLink.h>
#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>
#ifdef GDK_RENDERING_VULKAN
#import <Metal/Metal.h>
#endif

#include "gdkdebugprivate.h"
#include "gdkframeclockidleprivate.h"
#include "gdkframeclockprivate.h"

#include "gdkiosdisplay-private.h"
#include "gdkiosdnd-private.h"
#include "gdkiosevents-private.h"
#include "gdkiosroot-private.h"
#include "gdkiossurface-private.h"

G_DEFINE_TYPE (GdkIOSSurface, gdk_ios_surface, GDK_TYPE_SURFACE)

#ifdef GDK_RENDERING_VULKAN
/* UIView only hands out a Metal layer when +layerClass says so, and UIKit
 * rejects replacing the layer of an existing view. */
@interface GdkIOSMetalView : UIView
@end

@implementation GdkIOSMetalView

+ (Class)layerClass
{
  return [CAMetalLayer class];
}

@end
#endif

/* Every surface is a transparent container view with one subview per
 * presentation path: a UIImageView for the Cairo context and, when a GPU
 * context attaches, a Metal-backed view hosting a CAMetalLayer. */
/* The display link sets the pace: after a frame, a surface waits until the
 * screen has shown one. It runs only while a surface waits, so that an app in
 * which nothing changes does not wake up. */
static GList *awaiting_surfaces;
static CADisplayLink *display_link;
/* It stops a moment after the last frame: started anew for each frame of an
 * animation, it misses some, and the screen does not get to its full rate. */
#define IDLE_TICKS 12
static int idle_ticks;

static void
frame_shown (GdkIOSSurface *self,
             gint64         time,
             gint64         interval)
{
  GdkSurface *surface = GDK_SURFACE (self);

  self->awaiting_frame = FALSE;
  if (GDK_SURFACE_DESTROYED (surface))
    return;

  if (interval > 0)
    gdk_frame_clock_presented (gdk_surface_get_frame_clock (surface),
                               self->pending_frame_counter, time, interval);
  gdk_surface_thaw_updates (surface);
}

@interface GdkIOSDisplayLinkTarget : NSObject
@end

@implementation GdkIOSDisplayLinkTarget
- (void)fired:(CADisplayLink *)link
{
  GList *surfaces = g_steal_pointer (&awaiting_surfaces);
  gint64 time = (gint64) (link.timestamp * 1e9);
  gint64 interval = (gint64) ((link.targetTimestamp - link.timestamp) * 1e9);

  idle_ticks = surfaces != NULL ? 0 : idle_ticks + 1;
  for (GList *l = surfaces; l != NULL; l = l->next)
    frame_shown (l->data, time, interval);
  g_list_free_full (surfaces, g_object_unref);

  link.paused = awaiting_surfaces == NULL && idle_ticks >= IDLE_TICKS;
}
@end

void
_gdk_ios_surface_frame_drawn (GdkIOSSurface *self)
{
  GdkSurface *surface = GDK_SURFACE (self);

  if (GDK_SURFACE_DESTROYED (surface))
    return;

  self->pending_frame_counter =
      gdk_frame_clock_get_frame_counter (gdk_surface_get_frame_clock (surface));
  if (self->awaiting_frame)
    return;

  if (display_link == nil)
    {
      display_link = [CADisplayLink displayLinkWithTarget:[GdkIOSDisplayLinkTarget new]
                                                 selector:@selector (fired:)];
      if (UIScreen.mainScreen.maximumFramesPerSecond > 60)
        display_link.preferredFrameRateRange = CAFrameRateRangeMake (80, 120, 120);
      [display_link addToRunLoop:[NSRunLoop mainRunLoop] forMode:NSRunLoopCommonModes];
    }

  self->awaiting_frame = TRUE;
  awaiting_surfaces = g_list_prepend (awaiting_surfaces, g_object_ref (self));
  gdk_surface_freeze_updates (surface);
  display_link.paused = NO;
}

/* An app that is not on the screen must not use the GPU: iOS refuses the
 * work, and Vulkan's device is lost for good. What changes meanwhile is drawn
 * when the app is back. */
void
_gdk_ios_surface_set_in_background (GdkIOSSurface *self,
                                    gboolean       in_background)
{
  GdkSurface *surface = GDK_SURFACE (self);

  for (GList *l = surface->children; l != NULL; l = l->next)
    _gdk_ios_surface_set_in_background (l->data, in_background);

  if (self->in_background == in_background || GDK_SURFACE_DESTROYED (surface))
    return;

  self->in_background = in_background;
  if (in_background)
    gdk_surface_freeze_updates (surface);
  else
    gdk_surface_thaw_updates (surface);
}

/* A hidden surface shows no frame to wait for */
static void
stop_awaiting_frame (GdkIOSSurface *self)
{
  if (!self->awaiting_frame)
    return;

  awaiting_surfaces = g_list_remove (awaiting_surfaces, self);
  frame_shown (self, 0, 0);
  g_object_unref (self);
}

/* A toplevel that was hidden can be in another window than before */
static void
move_to_root (GdkIOSSurface *self)
{
  UIView *root = (__bridge UIView *) _gdk_ios_root_get_view (GDK_SURFACE (self));
  UIView *container = (__bridge UIView *) self->view;

  if (container.superview != root)
    [root addSubview:container];
}

void
_gdk_ios_surface_attach_layer (GdkIOSSurface *self)
{
  if (self->layer != NULL)
    {
      move_to_root (self);
      return;
    }

  UIView *container = [[UIView alloc] initWithFrame:CGRectZero];
  container.backgroundColor = [UIColor clearColor];
  container.opaque = NO;
  container.layer.anchorPoint = CGPointMake (0, 0);
  container.layer.contentsScale = self->scale;

  UIImageView *image_view = [[UIImageView alloc] initWithFrame:container.bounds];
  image_view.backgroundColor = [UIColor clearColor];
  image_view.opaque = NO;
  image_view.contentMode = UIViewContentModeScaleToFill;
  image_view.autoresizingMask =
      UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;
  [container addSubview:image_view];

  self->view = (__bridge_retained gpointer) container;
  self->layer = (__bridge_retained gpointer) container.layer;
  self->image_view = (__bridge_retained gpointer) image_view;

  move_to_root (self);
}

#ifdef GDK_RENDERING_VULKAN
gpointer
_gdk_ios_surface_get_metal_layer (GdkIOSSurface *self)
{
  UIView *container;

  if (self->layer == NULL)
    _gdk_ios_surface_attach_layer (self);

  container = (__bridge UIView *) self->view;

  if (self->metal_view == NULL)
    {
      GdkIOSMetalView *view = [[GdkIOSMetalView alloc] initWithFrame:container.bounds];
      /* the touches come to this view first: without it a second finger is lost */
      view.multipleTouchEnabled = YES;
      CAMetalLayer *layer = (CAMetalLayer *) view.layer;
      id<MTLDevice> device = MTLCreateSystemDefaultDevice ();

      /* the corners and the shadow of a menu are transparent */
      view.backgroundColor = [UIColor clearColor];
      view.opaque = NO;
      view.autoresizingMask =
          UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleHeight;

      layer.contentsScale = self->scale;
      layer.opaque = NO;
      layer.pixelFormat = MTLPixelFormatBGRA8Unorm;
      layer.framebufferOnly = YES;
      if (device != nil)
        layer.device = device;

      [container insertSubview:view belowSubview:(__bridge UIView *) self->image_view];
      self->metal_view = (__bridge_retained gpointer) view;

      if (self->image_view != NULL)
        {
          UIImageView *image_view = (__bridge UIImageView *) self->image_view;
          image_view.hidden = YES;
        }
    }

  return (__bridge gpointer) ((__bridge UIView *) self->metal_view).layer;
}

/* When Vulkan did not start: Cairo draws into the image view */
void
_gdk_ios_surface_drop_metal_layer (GdkIOSSurface *self)
{
  if (self->metal_view == NULL)
    return;

  UIView *view = (__bridge_transfer UIView *) self->metal_view;

  self->metal_view = NULL;
  [view removeFromSuperview];
  ((__bridge UIImageView *) self->image_view).hidden = NO;
}

void
_gdk_ios_surface_update_metal_layer (GdkIOSSurface *self,
                                     int width,
                                     int height,
                                     double scale)
{
  UIView *view;
  CAMetalLayer *layer;

  if (self->metal_view == NULL)
    return;

  view = (__bridge UIView *) self->metal_view;
  layer = (CAMetalLayer *) view.layer;

  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  view.frame = CGRectMake (0, 0, width, height);
  layer.contentsScale = scale;
  layer.drawableSize = CGSizeMake (MAX (width, 1) * scale,
                                   MAX (height, 1) * scale);
  [CATransaction commit];
}
#endif

void
_gdk_ios_surface_detach_layer (GdkIOSSurface *self)
{
  if (self->layer == NULL)
    return;

  UIView *container = (__bridge_transfer UIView *) self->view;
  CALayer *layer = (__bridge_transfer CALayer *) self->layer;
  UIImageView *image_view = self->image_view != NULL
      ? (__bridge_transfer UIImageView *) self->image_view
      : nil;
  UIView *metal_view = self->metal_view != NULL
      ? (__bridge_transfer UIView *) self->metal_view
      : nil;
  self->view = NULL;
  self->layer = NULL;
  self->image_view = NULL;
  self->metal_view = NULL;

  [image_view removeFromSuperview];
  [metal_view removeFromSuperview];
  [container removeFromSuperview];
  (void) layer;
}

void
_gdk_ios_surface_apply_frame (GdkIOSSurface *self,
                              int x,
                              int y,
                              int width,
                              int height)
{
  GdkSurface *surface = GDK_SURFACE (self);
  gboolean changed = (x != surface->x || y != surface->y ||
                      width != surface->width || height != surface->height);

  surface->x = x;
  surface->y = y;
  surface->width = width;
  surface->height = height;

  if (self->view != NULL)
    {
      UIView *container = (__bridge UIView *) self->view;
      CGRect frame = CGRectMake (x - _gdk_ios_root_get_offset (surface), y, width, height);

      if (!CGRectEqualToRect (container.frame, frame))
        {
          [CATransaction begin];
          [CATransaction setDisableActions:YES];
          container.frame = frame;
          [CATransaction commit];
        }
    }

#ifdef GDK_RENDERING_VULKAN
  _gdk_ios_surface_update_metal_layer (self, width, height, self->scale);
#endif

  /* Only kick GTK when the geometry actually changed: compute_size runs
   * this on every layout pass and unconditionally requesting another
   * layout would spin the layout loop forever. */
  if (changed)
    {
      _gdk_surface_update_size (surface);
      gdk_surface_invalidate_rect (surface, NULL);
      gdk_surface_request_layout (surface);
    }
}

static void
gdk_ios_surface_hide (GdkSurface *surface)
{
  GdkIOSSurface *self = GDK_IOS_SURFACE (surface);
  GdkIOSDisplay *display = GDK_IOS_DISPLAY (gdk_surface_get_display (surface));

  if (self->popup_grab)
    {
      gdk_seat_ungrab (display->seat, surface);
      self->popup_grab = FALSE;
    }
  _gdk_ios_display_forget_surface (display, surface);
  stop_awaiting_frame (self);

  if (self->layer != NULL)
    {
      CALayer *layer = (__bridge CALayer *) self->layer;
      [CATransaction begin];
      [CATransaction setDisableActions:YES];
      layer.hidden = YES;
      [CATransaction commit];
    }

  gdk_surface_set_is_mapped (surface, FALSE);
}

static void
gdk_ios_surface_get_geometry (GdkSurface *surface,
                              int *x,
                              int *y,
                              int *width,
                              int *height)
{
  if (x)
    *x = surface->x;
  if (y)
    *y = surface->y;
  if (width)
    *width = surface->width;
  if (height)
    *height = surface->height;
}

static void
gdk_ios_surface_get_root_coords (GdkSurface *surface,
                                 int x,
                                 int y,
                                 int *root_x,
                                 int *root_y)
{
  if (root_x)
    *root_x = surface->x + x;
  if (root_y)
    *root_y = surface->y + y;
}

static gboolean
gdk_ios_surface_get_device_state (GdkSurface *surface,
                                  GdkDevice *device,
                                  double *x,
                                  double *y,
                                  GdkModifierType *mask)
{
  double root_x = 0;
  double root_y = 0;
  GdkModifierType state = 0;

  _gdk_ios_events_get_pointer_state (&root_x, &root_y, &state);

  if (x)
    *x = root_x - surface->x;
  if (y)
    *y = root_y - surface->y;
  if (mask)
    *mask = state;

  return TRUE;
}

static void
gdk_ios_surface_set_input_region (GdkSurface *surface,
                                  cairo_region_t *region)
{
  /* _gdk_ios_display_surface_at() looks at it */
}

static void
gdk_ios_surface_destroy (GdkSurface *surface,
                         gboolean foreign_destroy)
{
  GdkIOSSurface *self = GDK_IOS_SURFACE (surface);
  GdkIOSDisplay *display = GDK_IOS_DISPLAY (gdk_surface_get_display (surface));
  GdkFrameClock *clock = gdk_surface_get_frame_clock (surface);

  _gdk_ios_display_forget_surface (display, surface);
  _gdk_ios_events_forget_surface (self);
  stop_awaiting_frame (self);
  _gdk_ios_surface_detach_layer (self);

  /* Every surface in this backend has its own idle frame clock, but common
   * code only disposes the clock for parentless surfaces (other backends
   * share the parent's clock for popups). Dispose it here when a popup has
   * its own clock so no clock source can outlive its surface. */
  if (clock != NULL && surface->parent != NULL)
    g_object_run_dispose (G_OBJECT (clock));
}

static double
gdk_ios_surface_get_scale (GdkSurface *surface)
{
  GdkIOSSurface *self = GDK_IOS_SURFACE (surface);

  return self->scale > 0 ? self->scale : 1.0;
}

static gboolean
gdk_ios_surface_compute_size (GdkSurface *surface)
{
  return FALSE;
}

static void
gdk_ios_surface_constructed (GObject *object)
{
  GdkIOSSurface *self = GDK_IOS_SURFACE (object);
  GdkSurface *surface = GDK_SURFACE (object);
  GdkFrameClock *frame_clock;

  self->scale = _gdk_ios_root_get_scale ();
  frame_clock = _gdk_frame_clock_idle_new ();
  gdk_surface_set_frame_clock (surface, frame_clock);
  g_object_unref (frame_clock);

  G_OBJECT_CLASS (gdk_ios_surface_parent_class)->constructed (object);
}

static void
gdk_ios_surface_finalize (GObject *object)
{
  GdkIOSSurface *self = GDK_IOS_SURFACE (object);

  _gdk_ios_surface_detach_layer (self);

  G_OBJECT_CLASS (gdk_ios_surface_parent_class)->finalize (object);
}

static void
gdk_ios_surface_class_init (GdkIOSSurfaceClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GdkSurfaceClass *surface_class = GDK_SURFACE_CLASS (klass);

  object_class->constructed = gdk_ios_surface_constructed;
  object_class->finalize = gdk_ios_surface_finalize;

  surface_class->drag_begin = _gdk_ios_dnd_drag_begin;
  surface_class->hide = gdk_ios_surface_hide;
  surface_class->get_geometry = gdk_ios_surface_get_geometry;
  surface_class->get_root_coords = gdk_ios_surface_get_root_coords;
  surface_class->get_device_state = gdk_ios_surface_get_device_state;
  surface_class->set_input_region = gdk_ios_surface_set_input_region;
  surface_class->destroy = gdk_ios_surface_destroy;
  surface_class->get_scale = gdk_ios_surface_get_scale;
  surface_class->compute_size = gdk_ios_surface_compute_size;
}

static void
gdk_ios_surface_init (GdkIOSSurface *self)
{
}
