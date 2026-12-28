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
#include "gtkadjustment.h"
#include "gtknative.h"
#include "gtkscrollable.h"
#include "gtktextview.h"
#include "gtkviewport.h"
#include "gtkwindow.h"

#include "gdk/ios/gdkiosroot-private.h"

#import <UIKit/UIKit.h>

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

/* What has to stay in view: the line of the cursor, or the whole widget */
static gboolean
get_focus_bounds (GtkWidget       *focus,
                  GtkWidget       *target,
                  graphene_rect_t *bounds)
{
  if (!gtk_widget_compute_bounds (focus, target, bounds))
    return FALSE;

  if (GTK_IS_TEXT_VIEW (focus))
    {
      GdkRectangle cursor;
      int x, y;

      gtk_text_view_get_cursor_locations (GTK_TEXT_VIEW (focus), NULL, &cursor, NULL);
      gtk_text_view_buffer_to_window_coords (GTK_TEXT_VIEW (focus), GTK_TEXT_WINDOW_WIDGET,
                                             cursor.x, cursor.y, &x, &y);
      bounds->origin.y += y;
      bounds->size.height = cursor.height;
    }

  return TRUE;
}

#define FOCUS_MARGIN 12

static gboolean
show_focus (gpointer window)
{
  GtkWidget *focus = gtk_window_get_focus (window);

  if (focus == NULL)
    return G_SOURCE_REMOVE;

  if (GTK_IS_TEXT_VIEW (focus))
    gtk_text_view_scroll_mark_onscreen (GTK_TEXT_VIEW (focus),
                                        gtk_text_buffer_get_insert (gtk_text_view_get_buffer (GTK_TEXT_VIEW (focus))));

  for (GtkWidget *widget = gtk_widget_get_parent (focus); widget != NULL; widget = gtk_widget_get_parent (widget))
    {
      GtkAdjustment *adjustment;
      graphene_rect_t bounds;
      double top, bottom, height;

      if (!GTK_IS_VIEWPORT (widget) || !get_focus_bounds (focus, widget, &bounds))
        continue;

      adjustment = gtk_scrollable_get_vadjustment (GTK_SCROLLABLE (widget));
      height = gtk_widget_get_height (widget);
      top = bounds.origin.y - FOCUS_MARGIN;
      bottom = bounds.origin.y + bounds.size.height + FOCUS_MARGIN;
      if (top < 0 || bottom - top > height)
        gtk_adjustment_set_value (adjustment, gtk_adjustment_get_value (adjustment) + top);
      else if (bottom > height)
        gtk_adjustment_set_value (adjustment, gtk_adjustment_get_value (adjustment) + bottom - height);
    }

  return G_SOURCE_REMOVE;
}

/* GTK scrolls to a widget when it gets the focus. On iOS the keyboard comes
 * after that and makes the window lower. */
static void
follow_height (GtkWidget *window)
{
  static GQuark quark;
  int height = gtk_widget_get_height (window);
  int last;

  if (quark == 0)
    quark = g_quark_from_static_string ("gtk-ios-height");
  last = GPOINTER_TO_INT (g_object_get_qdata (G_OBJECT (window), quark));
  g_object_set_qdata (G_OBJECT (window), quark, GINT_TO_POINTER (height));
  if (height < last)
    g_idle_add_full (G_PRIORITY_DEFAULT, show_focus, g_object_ref (window), g_object_unref);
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

  if (GTK_IS_WINDOW (widget))
    follow_height (widget);

  if (!GTK_IS_WINDOW (widget) || !gtk_ios_window_is_main (GTK_WINDOW (widget)))
    return;

  surface = gtk_native_get_surface (GTK_NATIVE (widget));
  middle = gdk_surface_get_width (surface) / 2;
  _gdk_ios_root_set_edge_colors (get_color (root, middle, 0),
                                 get_color (root, middle, gdk_surface_get_height (surface) - 1));
}

GtkTextDirection
gtk_ios_get_locale_direction (void)
{
  NSString *language = NSLocale.preferredLanguages.firstObject;

  if (language != nil &&
      [NSLocale characterDirectionForLanguage:language] == NSLocaleLanguageDirectionRightToLeft)
    return GTK_TEXT_DIR_RTL;

  return GTK_TEXT_DIR_LTR;
}

@interface GtkIOSPreview : NSObject <UIDocumentInteractionControllerDelegate>
@end

@implementation GtkIOSPreview
- (UIViewController *)documentInteractionControllerViewControllerForPreview:(UIDocumentInteractionController *)controller
{
  UIView *root = (__bridge UIView *) _gdk_ios_root_get_root_view ();
  UIViewController *parent = root.window.rootViewController;

  while (parent.presentedViewController != nil && !parent.presentedViewController.isBeingDismissed)
    parent = parent.presentedViewController;

  return parent;
}
@end

/* No other app can read a file of this one: iOS shows it here, with a button
 * to share it, or only offers to share what it cannot show. */
static gboolean
show_file (NSURL *url)
{
  static UIDocumentInteractionController *controller;
  static GtkIOSPreview *delegate;
  UIView *root = (__bridge UIView *) _gdk_ios_root_get_root_view ();

  if (![NSFileManager.defaultManager isReadableFileAtPath:url.path])
    return FALSE;

  if (delegate == nil)
    delegate = [GtkIOSPreview new];
  controller = [UIDocumentInteractionController interactionControllerWithURL:url];
  controller.delegate = delegate;

  return [controller presentPreviewAnimated:YES] ||
         [controller presentOptionsMenuFromRect:CGRectMake (CGRectGetMidX (root.bounds), CGRectGetMaxY (root.bounds) - 1, 1, 1)
                                         inView:root
                                       animated:YES];
}

/* Takes TASK */
void
gtk_ios_show_uri (const char *uri,
                  GTask      *task)
{
  NSURL *url = [NSURL URLWithString:@(uri)];

  if (url.isFileURL)
    {
      if (show_file (url))
        g_task_return_boolean (task, TRUE);
      else
        g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_FAILED, "iOS cannot show %s", uri);
      g_object_unref (task);
      return;
    }

  if (url == nil)
    {
      g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_INVALID_ARGUMENT, "%s is not an address", uri);
      g_object_unref (task);
      return;
    }

  [UIApplication.sharedApplication openURL:url
                                   options:@{}
                         completionHandler:^(BOOL opened) {
    if (opened)
      g_task_return_boolean (task, TRUE);
    else
      g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED, "No app opens %s", url.absoluteString.UTF8String);
    g_object_unref (task);
  }];
}
