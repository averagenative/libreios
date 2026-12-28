/* gtkios.c: Utility functions used by the iOS port
 *
 * Copyright (C) 2026 The GTK Team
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
 * fde28f5b) by taozuhong.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#include "config.h"

#include "gtkprivate.h"
#include "gtknative.h"
#include "gtkwindow.h"

#include "gdk/ios/gdkiosroot-private.h"

#import <Foundation/Foundation.h>

/* iOS applications live inside a read-only .app bundle, and the compiled-in
 * installation prefix does not exist on the device. Resolve GTK's data,
 * locale and configuration directories relative to the bundle's resources
 * directory, which is the .app root on iOS. */
static const char *
get_bundle_path (void)
{
  static char *path = NULL;

  if (path == NULL)
    {
      @autoreleasepool
      {
        NSString *resources = [[NSBundle mainBundle] resourcePath];

        if (resources != nil)
          path = g_strdup ([resources fileSystemRepresentation]);
        else
          path = g_strdup (g_get_current_dir ());
      }
    }

  return path;
}

const char *
_gtk_get_datadir (void)
{
  static char *path = NULL;

  if (path == NULL)
    path = g_build_filename (get_bundle_path (), "share", NULL);

  return path;
}

const char *
_gtk_get_libdir (void)
{
  static char *path = NULL;

  if (path == NULL)
    path = g_build_filename (get_bundle_path (), "Frameworks", NULL);

  return path;
}

const char *
_gtk_get_localedir (void)
{
  static char *path = NULL;

  if (path == NULL)
    path = g_build_filename (get_bundle_path (), "share", "locale", NULL);

  return path;
}

const char *
_gtk_get_sysconfdir (void)
{
  static char *path = NULL;

  if (path == NULL)
    path = g_build_filename (get_bundle_path (), "etc", NULL);

  return path;
}

const char *
_gtk_get_data_prefix (void)
{
  return get_bundle_path ();
}

/* The first window is the app itself: it has no title bar of its own and no
 * close button, for the system closes apps. Any other window needs them. */
gboolean
gtk_ios_window_is_main (GtkWindow *window)
{
  static GtkWindow *main_window;

  if (main_window == NULL && gtk_window_get_transient_for (window) == NULL)
    g_set_weak_pointer (&main_window, window);

  return window == main_window;
}

static guint32
get_color (GskRenderNode *node,
           int            x,
           int            y)
{
  guint32 pixel = 0;
  cairo_surface_t *surface = cairo_image_surface_create_for_data ((guchar *) &pixel, CAIRO_FORMAT_ARGB32, 1, 1, 4);
  cairo_t *cr = cairo_create (surface);

  cairo_translate (cr, -x, -y);
  gsk_render_node_draw (node, cr);
  cairo_destroy (cr);
  cairo_surface_destroy (surface);

  return pixel;
}

/* The app does not draw behind the clock and the home bar. The system shows
 * the colors of the app's own edges there. What the GPU drew cannot be read
 * back cheaply, so the two pixels are drawn once more. */
void
gtk_ios_window_drawn (GtkWidget     *widget,
                      GskRenderNode *root)
{
  GdkSurface *surface;
  int middle;

  if (!GTK_IS_WINDOW (widget) || !gtk_ios_window_is_main (GTK_WINDOW (widget)))
    return;

  surface = gtk_native_get_surface (GTK_NATIVE (widget));
  middle = gdk_surface_get_width (surface) / 2;
  _gdk_ios_root_set_edge_colors (get_color (root, middle, 0),
                                 get_color (root, middle, gdk_surface_get_height (surface) - 1));
}
