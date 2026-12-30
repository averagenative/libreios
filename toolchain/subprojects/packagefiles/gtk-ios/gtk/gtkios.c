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
#include "gtksnapshot.h"
#include "gtktextview.h"
#include "gtkviewport.h"
#include "gtkwindow.h"

#include "gtkactionmuxerprivate.h"
#include "gtkcssprovider.h"
#include "gtkdragsourceprivate.h"
#include "gtkeditable.h"
#include "gtkstyleprovider.h"
#include "gtktext.h"
#include "gtkwidgetpaintable.h"
#include "gtkwidgetprivate.h"
#include "deprecated/gtkstylecontext.h"

#include "gdk/ios/gdkiosdnd-private.h"
#include "gdk/ios/gdkiosroot-private.h"
#include "gdk/ios/gdkiostextinput-private.h"
#include "gtkimcontextiosprivate.h"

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

  /* with windows of iOS, which have a button to close them */
  if (UIApplication.sharedApplication.supportsMultipleScenes)
    return gtk_window_get_transient_for (window) == NULL;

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
 * back cheaply, so the two pixels are drawn once more. The lower one is at the
 * side: in the middle the rows of a list pass by, and each has its color. */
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
  _gdk_ios_root_set_edge_colors (surface, get_color (root, middle, 0),
                                 get_color (root, 1, gdk_surface_get_height (surface) - 1));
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

static GdkTexture *
get_picture (GtkWidget    *widget,
             GdkPaintable *paintable,
             int           width,
             int           height)
{
  GtkNative *native = gtk_widget_get_native (widget);
  double scale = gdk_surface_get_scale (gtk_native_get_surface (native));
  GtkSnapshot *snapshot = gtk_snapshot_new ();
  GskRenderNode *node;
  GdkTexture *texture;

  gtk_snapshot_scale (snapshot, scale, scale);
  gdk_paintable_snapshot (paintable, snapshot, width, height);
  node = gtk_snapshot_free_to_node (snapshot);
  if (node == NULL)
    return NULL;
  texture = gsk_renderer_render_texture (gtk_native_get_renderer (native), node,
                                         &GRAPHENE_RECT_INIT (0, 0, ceil (width * scale), ceil (height * scale)));
  gsk_render_node_unref (node);

  return texture;
}

/* The innermost drag source at a place, as a long touch means it */
static gboolean
gtk_ios_lift (GdkSurface       *surface,
              double            x,
              double            y,
              GdkTexture      **picture,
              graphene_rect_t  *area)
{
  GtkNative *native = gtk_native_get_for_surface (surface);
  double dx, dy;

  if (native == NULL)
    return FALSE;
  gtk_native_get_surface_transform (native, &dx, &dy);

  for (GtkWidget *widget = gtk_widget_pick (GTK_WIDGET (native), x - dx, y - dy, GTK_PICK_DEFAULT);
       widget != NULL;
       widget = gtk_widget_get_parent (widget))
    {
      GListModel *controllers = gtk_widget_observe_controllers (widget);
      guint n = g_list_model_get_n_items (controllers);

      for (guint i = 0; i < n; i++)
        {
          GtkEventController *controller = g_list_model_get_item (controllers, i);
          graphene_point_t point;
          GdkPaintable *paintable;
          int width, height;

          if (!GTK_IS_DRAG_SOURCE (controller) ||
              gtk_event_controller_get_propagation_phase (controller) == GTK_PHASE_NONE ||
              !gtk_widget_compute_point (GTK_WIDGET (native), widget, &GRAPHENE_POINT_INIT (x - dx, y - dy), &point) ||
              !gtk_widget_compute_bounds (widget, GTK_WIDGET (native), area) ||
              !gtk_drag_source_lift (GTK_DRAG_SOURCE (controller), point.x, point.y, &paintable))
            {
              g_object_unref (controller);
              continue;
            }

          if (paintable == NULL)
            paintable = gtk_widget_paintable_new (widget);
          width = MAX (gdk_paintable_get_intrinsic_width (paintable), 1);
          height = MAX (gdk_paintable_get_intrinsic_height (paintable), 1);
          *picture = get_picture (widget, paintable, width, height);
          graphene_rect_init (area,
                              area->origin.x + dx + (area->size.width - width) / 2,
                              area->origin.y + dy + (area->size.height - height) / 2, width, height);
          g_object_unref (paintable);
          g_object_unref (controller);
          g_object_unref (controllers);
          return TRUE;
        }
      g_object_unref (controllers);
    }

  return FALSE;
}

static void
paste_into_focus (void)
{
  GtkWidget *widget = gtk_im_context_ios_get_active_widget ();

  if (widget != NULL)
    gtk_widget_activate_action (widget, "clipboard.paste", NULL);
}

/* The cursor and the selection in the blue of iOS, and a handle that is seen on
 * light and dark. Below the priority of a program, which can change it. */
void
gtk_ios_add_style (GdkDisplay *display)
{
  static const char style[] =
    "text, textview { caret-color: #0a84ff; }"
    "text > selection, textview > text > selection { background-color: alpha(#0a84ff, 0.35); color: inherit; }"
    "cursor-handle { all: unset; padding: 24px 20px; }"
    "cursor-handle > contents { min-width: 20px; min-height: 20px; border-radius: 50%;"
    "  background-color: #0a84ff; }"
    "cursor-handle.top > contents { border-top-right-radius: 0; }"
    "cursor-handle.bottom > contents { border-top-left-radius: 0; }";
  GtkCssProvider *provider = gtk_css_provider_new ();

  gtk_css_provider_load_from_string (provider, style);
  gtk_style_context_add_provider_for_display (display, GTK_STYLE_PROVIDER (provider),
                                              GTK_STYLE_PROVIDER_PRIORITY_SETTINGS);
  g_object_unref (provider);

  _gdk_ios_dnd_set_lift_func (gtk_ios_lift);
  _gdk_ios_text_input_set_paste_func (paste_into_focus);
}

/* the selection or the cursor of a text widget, in the widget */
static gboolean
get_selection_area (GtkWidget       *widget,
                    graphene_rect_t *area)
{
  graphene_rect_t start, end, visible;

  if (GTK_IS_TEXT (widget))
    {
      int a, b;

      gtk_editable_get_selection_bounds (GTK_EDITABLE (widget), &a, &b);
      gtk_text_compute_cursor_extents (GTK_TEXT (widget), a, &start, NULL);
      gtk_text_compute_cursor_extents (GTK_TEXT (widget), b, &end, NULL);
    }
  else
    {
      GtkTextView *view = GTK_TEXT_VIEW (widget);
      GtkTextIter iters[2];
      graphene_rect_t *rects[] = { &start, &end };

      gtk_text_buffer_get_selection_bounds (gtk_text_view_get_buffer (view), &iters[0], &iters[1]);
      for (int i = 0; i < 2; i++)
        {
          GdkRectangle caret;

          gtk_text_view_get_cursor_locations (view, &iters[i], &caret, NULL);
          gtk_text_view_buffer_to_window_coords (view, GTK_TEXT_WINDOW_WIDGET, caret.x, caret.y, &caret.x, &caret.y);
          graphene_rect_init (rects[i], caret.x, caret.y, 1, caret.height);
        }
    }

  graphene_rect_union (&start, &end, area);
  /* a cursor has no width, and may be at the very edge */
  graphene_rect_inset (area, -1, 0);
  graphene_rect_init (&visible, 0, 0, gtk_widget_get_width (widget), gtk_widget_get_height (widget));
  return graphene_rect_intersection (area, &visible, area);
}

static void
add_menu_items (GtkWidget  *widget,
                GMenuModel *model,
                GArray     *items)
{
  GtkActionMuxer *muxer = _gtk_widget_get_action_muxer (widget, FALSE);

  for (int i = 0; i < g_menu_model_get_n_items (model); i++)
    {
      GMenuModel *section = g_menu_model_get_item_link (model, i, G_MENU_LINK_SECTION);
      char *action = NULL, *label = NULL, *icon = NULL;
      gboolean enabled = FALSE;

      if (section != NULL)
        {
          add_menu_items (widget, section, items);
          g_object_unref (section);
          continue;
        }
      /* those that GTK shows for a touch; the keyboard has the emoji and delete */
      if (g_menu_model_get_item_attribute (model, i, "touch-icon", "s", &icon) &&
          g_menu_model_get_item_attribute (model, i, G_MENU_ATTRIBUTE_ACTION, "s", &action) &&
          g_menu_model_get_item_attribute (model, i, G_MENU_ATTRIBUTE_LABEL, "s", &label) &&
          !g_str_equal (action, "misc.insert-emoji") && !g_str_equal (action, "selection.delete") &&
          muxer != NULL && gtk_action_muxer_query_action (muxer, action, &enabled, NULL, NULL, NULL, NULL) && enabled)
        {
          char **parts = g_strsplit (label, "_", -1);
          GdkIOSMenuItem item = { g_steal_pointer (&action), g_strjoinv ("", parts) };

          g_array_append_val (items, item);
          g_strfreev (parts);
        }
      g_free (action);
      g_free (label);
      g_free (icon);
    }
}

static void
activate_menu_item (gpointer    widget,
                    const char *action)
{
  gtk_widget_activate_action (widget, action, NULL);
}

static void
menu_owner_unmapped (GtkWidget *widget,
                     gpointer   unused)
{
  _gdk_ios_text_menu_hide (widget);
}

/* the selection or the cursor, in the surface of WIDGET */
static gboolean
get_menu_area (GtkWidget    *widget,
               GdkRectangle *result)
{
  GtkNative *native = gtk_widget_get_native (widget);
  graphene_rect_t area;
  graphene_point_t point;
  double x, y;

  if (native == NULL || !gtk_widget_get_mapped (widget) || !get_selection_area (widget, &area) ||
      !gtk_widget_compute_point (widget, GTK_WIDGET (native), &area.origin, &point))
    return FALSE;

  gtk_native_get_surface_transform (native, &x, &y);
  *result = (GdkRectangle) { point.x + x, point.y + y, area.size.width, area.size.height };
  return TRUE;
}

static gboolean
follow_text (GtkWidget     *widget,
             GdkFrameClock *clock,
             gpointer       unused)
{
  GdkRectangle area;

  if (!_gdk_ios_text_menu_is_open (widget))
    {
      g_object_set_data (G_OBJECT (widget), "gtk-ios-menu-follows", NULL);
      return G_SOURCE_REMOVE;
    }
  if (get_menu_area (widget, &area))
    _gdk_ios_text_menu_move (gtk_native_get_surface (gtk_widget_get_native (widget)), &area, widget);

  return G_SOURCE_CONTINUE;
}

/* The menu of iOS for the text of WIDGET, a GtkText or GtkTextView. */
void
gtk_ios_show_edit_menu (GtkWidget  *widget,
                        GMenuModel *model)
{
  GtkNative *native = gtk_widget_get_native (widget);
  GArray *items;
  GdkRectangle area;

  if (!get_menu_area (widget, &area))
    return;

  items = g_array_new (FALSE, FALSE, sizeof (GdkIOSMenuItem));
  add_menu_items (widget, model, items);
  if (items->len > 0)
    {
      g_signal_handlers_disconnect_by_func (widget, menu_owner_unmapped, NULL);
      g_signal_connect (widget, "unmap", G_CALLBACK (menu_owner_unmapped), NULL);
      _gdk_ios_text_menu_show (gtk_native_get_surface (native), &area,
                               (GdkIOSMenuItem *) items->data, items->len, activate_menu_item, widget);
      if (g_object_get_data (G_OBJECT (widget), "gtk-ios-menu-follows") == NULL)
        {
          g_object_set_data (G_OBJECT (widget), "gtk-ios-menu-follows", GINT_TO_POINTER (TRUE));
          gtk_widget_add_tick_callback (widget, follow_text, NULL, NULL);
        }
    }
  for (guint i = 0; i < items->len; i++)
    {
      g_free ((char *) g_array_index (items, GdkIOSMenuItem, i).action);
      g_free ((char *) g_array_index (items, GdkIOSMenuItem, i).label);
    }
  g_array_unref (items);
}

void
gtk_ios_hide_edit_menu (GtkWidget *widget)
{
  _gdk_ios_text_menu_hide (widget);
}

gboolean
gtk_ios_edit_menu_is_open (GtkWidget *widget)
{
  return _gdk_ios_text_menu_is_open (widget);
}
