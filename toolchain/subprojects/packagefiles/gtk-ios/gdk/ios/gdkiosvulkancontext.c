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
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#include "config.h"

#include "gdkconfig.h"

#ifdef GDK_RENDERING_VULKAN

#import <QuartzCore/CAMetalLayer.h>

#include "gdkiosvulkancontext-private.h"

#include "gdkiossurface-private.h"

G_DEFINE_TYPE (GdkIOSVulkanContext, gdk_ios_vulkan_context, GDK_TYPE_VULKAN_CONTEXT)

static VkResult
gdk_ios_vulkan_context_create_surface (GdkVulkanContext *context,
                                       VkSurfaceKHR     *surface)
{
  GdkSurface *gdk_surface = gdk_draw_context_get_surface (GDK_DRAW_CONTEXT (context));
  CAMetalLayer *layer = (__bridge CAMetalLayer *) _gdk_ios_surface_get_metal_layer (GDK_IOS_SURFACE (gdk_surface));

  return GDK_VK_CHECK (vkCreateMetalSurfaceEXT,
                       gdk_vulkan_context_get_instance (context),
                       &(VkMetalSurfaceCreateInfoEXT) {
                         .sType = VK_STRUCTURE_TYPE_METAL_SURFACE_CREATE_INFO_EXT,
                         .pNext = NULL,
                         .flags = 0,
                         .pLayer = layer,
                       },
                       NULL,
                       surface);
}

static gboolean
gdk_ios_vulkan_context_surface_attach (GdkDrawContext  *context,
                                       GError         **error)
{
  GdkSurface *surface = gdk_draw_context_get_surface (context);

  _gdk_ios_surface_get_metal_layer (GDK_IOS_SURFACE (surface));

  return GDK_DRAW_CONTEXT_CLASS (gdk_ios_vulkan_context_parent_class)->surface_attach (context, error);
}

/* GDK remembers for each image of the swapchain what changed since it was
 * shown, and repaints only that. In MoltenVK an image stands for whatever
 * drawable Metal has next, so what is in it is not known: repaint all of it. */
static void
gdk_ios_vulkan_context_begin_frame (GdkDrawContext  *context,
                                    gpointer         context_data,
                                    cairo_region_t  *region,
                                    GdkColorState  **out_color_state,
                                    GdkMemoryDepth  *out_depth)
{
  guint width, height;

  gdk_draw_context_get_buffer_size (context, &width, &height);
  cairo_region_union_rectangle (region, &(cairo_rectangle_int_t) { 0, 0, width, height });

  GDK_DRAW_CONTEXT_CLASS (gdk_ios_vulkan_context_parent_class)->begin_frame (context, context_data, region,
                                                                             out_color_state, out_depth);
}

static void
gdk_ios_vulkan_context_end_frame (GdkDrawContext *context,
                                  gpointer        context_data,
                                  cairo_region_t *painted)
{
  GDK_DRAW_CONTEXT_CLASS (gdk_ios_vulkan_context_parent_class)->end_frame (context, context_data, painted);

  _gdk_ios_surface_frame_drawn (GDK_IOS_SURFACE (gdk_draw_context_get_surface (context)));
}

static void
gdk_ios_vulkan_context_surface_resized (GdkDrawContext *context)
{
  GdkSurface *surface = gdk_draw_context_get_surface (context);
  double scale = gdk_surface_get_scale (surface);

  _gdk_ios_surface_update_metal_layer (GDK_IOS_SURFACE (surface),
                                       surface->width,
                                       surface->height,
                                       scale);

  GDK_DRAW_CONTEXT_CLASS (gdk_ios_vulkan_context_parent_class)->surface_resized (context);
}

static void
gdk_ios_vulkan_context_class_init (GdkIOSVulkanContextClass *klass)
{
  GdkVulkanContextClass *vulkan_context_class = GDK_VULKAN_CONTEXT_CLASS (klass);
  GdkDrawContextClass *draw_context_class = GDK_DRAW_CONTEXT_CLASS (klass);

  vulkan_context_class->create_surface = gdk_ios_vulkan_context_create_surface;

  draw_context_class->surface_attach = gdk_ios_vulkan_context_surface_attach;
  draw_context_class->begin_frame = gdk_ios_vulkan_context_begin_frame;
  draw_context_class->end_frame = gdk_ios_vulkan_context_end_frame;
  draw_context_class->surface_resized = gdk_ios_vulkan_context_surface_resized;
}

static void
gdk_ios_vulkan_context_init (GdkIOSVulkanContext *self)
{
}

#endif /* GDK_RENDERING_VULKAN */
