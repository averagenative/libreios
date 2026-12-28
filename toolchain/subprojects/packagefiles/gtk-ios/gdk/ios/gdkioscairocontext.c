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

#import <QuartzCore/QuartzCore.h>
#import <UIKit/UIKit.h>

#include <cairo.h>

#include "gdkioscairocontext-private.h"
#include "gdkiosroot-private.h"
#include "gdkiossurface-private.h"
#include "gdkiosutils-private.h"

struct _GdkIOSCairoContext
{
  GdkCairoContext parent_instance;
  cairo_surface_t *buffer;
  guint buffer_width;
  guint buffer_height;
};

struct _GdkIOSCairoContextClass
{
  GdkCairoContextClass parent_class;
};

G_DEFINE_TYPE (GdkIOSCairoContext, gdk_ios_cairo_context, GDK_TYPE_CAIRO_CONTEXT)

static void
gdk_ios_cairo_context_begin_frame (GdkDrawContext  *draw_context,
                                   gpointer         context_data,
                                   cairo_region_t  *region,
                                   GdkColorState  **out_color_state,
                                   GdkMemoryDepth  *out_depth)
{
  GdkIOSCairoContext *self = GDK_IOS_CAIRO_CONTEXT (draw_context);
  guint width;
  guint height;
  cairo_t *cr;

  gdk_draw_context_get_buffer_size (draw_context, &width, &height);

  /* GTK paints only what changed, so the buffer lives on between frames */
  if (self->buffer == NULL || self->buffer_width != width || self->buffer_height != height)
    {
      g_clear_pointer (&self->buffer, cairo_surface_destroy);
      self->buffer = cairo_image_surface_create (CAIRO_FORMAT_ARGB32, width, height);
      self->buffer_width = width;
      self->buffer_height = height;
      cairo_region_union_rectangle (region, &(cairo_rectangle_int_t) { 0, 0, width, height });
    }

  cr = cairo_create (self->buffer);
  gdk_cairo_region (cr, region);
  cairo_set_operator (cr, CAIRO_OPERATOR_CLEAR);
  cairo_fill (cr);
  cairo_destroy (cr);

  *out_color_state = GDK_COLOR_STATE_SRGB;
  *out_depth = gdk_color_state_get_depth (GDK_COLOR_STATE_SRGB);
}

static void
gdk_ios_cairo_context_end_frame (GdkDrawContext *draw_context,
                                 gpointer        context_data,
                                 cairo_region_t *painted)
{
  GdkIOSCairoContext *self = GDK_IOS_CAIRO_CONTEXT (draw_context);
  GdkSurface *surface = gdk_draw_context_get_surface (draw_context);
  UIImageView *view = (__bridge UIImageView *) GDK_IOS_SURFACE (surface)->image_view;
  CGImageRef image;

  if (view == nil || (image = _gdk_ios_utils_create_cg_image (self->buffer)) == NULL)
    return;

  if (GDK_IS_TOPLEVEL (surface) && surface->transient_for == NULL)
    {
      const guchar *data = cairo_image_surface_get_data (self->buffer);
      gsize stride = cairo_image_surface_get_stride (self->buffer);
      gsize middle = self->buffer_width / 2 * 4;
      guint32 top, bottom;

      memcpy (&top, data + middle, 4);
      memcpy (&bottom, data + stride * (self->buffer_height - 1) + middle, 4);
      _gdk_ios_root_set_edge_colors (top, bottom);
    }

  [CATransaction begin];
  [CATransaction setDisableActions:YES];
  view.image = [UIImage imageWithCGImage:image
                                   scale:gdk_surface_get_scale (surface)
                             orientation:UIImageOrientationUp];
  [CATransaction commit];
  CGImageRelease (image);
}

static cairo_t *
gdk_ios_cairo_context_cairo_create (GdkCairoContext *context)
{
  GdkIOSCairoContext *self = GDK_IOS_CAIRO_CONTEXT (context);

  return self->buffer != NULL ? cairo_create (self->buffer) : NULL;
}

static void
gdk_ios_cairo_context_surface_resized (GdkDrawContext *draw_context)
{
  GdkIOSCairoContext *self = GDK_IOS_CAIRO_CONTEXT (draw_context);

  /* Next begin_frame() reallocates the buffer and forces a full repaint. */
  g_clear_pointer (&self->buffer, cairo_surface_destroy);
  self->buffer_width = 0;
  self->buffer_height = 0;
}

static void
gdk_ios_cairo_context_finalize (GObject *object)
{
  GdkIOSCairoContext *self = GDK_IOS_CAIRO_CONTEXT (object);

  g_clear_pointer (&self->buffer, cairo_surface_destroy);

  G_OBJECT_CLASS (gdk_ios_cairo_context_parent_class)->finalize (object);
}

static void
gdk_ios_cairo_context_class_init (GdkIOSCairoContextClass *klass)
{
  GObjectClass *object_class = G_OBJECT_CLASS (klass);
  GdkDrawContextClass *draw_context_class = GDK_DRAW_CONTEXT_CLASS (klass);

  object_class->finalize = gdk_ios_cairo_context_finalize;

  draw_context_class->begin_frame = gdk_ios_cairo_context_begin_frame;
  draw_context_class->end_frame = gdk_ios_cairo_context_end_frame;
  draw_context_class->surface_resized = gdk_ios_cairo_context_surface_resized;
  GDK_CAIRO_CONTEXT_CLASS (klass)->cairo_create = gdk_ios_cairo_context_cairo_create;
}

static void
gdk_ios_cairo_context_init (GdkIOSCairoContext *self)
{
}
