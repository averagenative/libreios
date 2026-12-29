/*
 * Copyright (c) 2026 The GTK Team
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
 * The receiving half began as gdkiosdrop.c and gdkiosdnd.c of
 * https://gitlab.gnome.org/GNOME/gtk/-/merge_requests/10910 (commit fde28f5b)
 * by taozuhong.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#include "config.h"

#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

#include <glib/gi18n-lib.h>

#include "gdkcontentformats.h"
#include "gdkcontentprovider.h"
#include "gdkcontentserializer.h"
#include "gdkdragprivate.h"
#include "gdkdragsurfaceprivate.h"
#include "gdkdropprivate.h"
#include "gdkcontentformats.h"
#include "gdkseat.h"

#include "gdkiosclipboard-private.h"
#include "gdkiosdisplay-private.h"
#include "gdkiosdnd-private.h"
#include "gdkiosroot-private.h"
#include "gdkiossurface-private.h"
#include "gdkiosview-private.h"

/* Drag and drop, inside of the app and between apps.
 *
 * On a desktop GTK starts a drag when the pointer has moved far enough. On iOS
 * the system does: it waits until the finger rests, asks what is there, lifts
 * it and moves its picture. So iOS asks GTK's drag sources (GdkIOSLiftFunc),
 * and gdk_drag_begin() works only then; at other times the drag is cancelled
 * at once, as most callers rely on getting one. All drops come from iOS, also
 * those of a drag of our own. */

/* The surface that GTK draws the icon of a drag on. iOS shows a picture of its
 * own, so this one is never seen, but programs may ask for it. */

typedef struct { GdkIOSSurface parent_instance; } GdkIOSDragSurface;
typedef struct { GdkIOSSurfaceClass parent_class; } GdkIOSDragSurfaceClass;

static GType gdk_ios_drag_surface_get_type (void);

static gboolean
gdk_ios_drag_surface_present (GdkDragSurface *surface,
                              int             width,
                              int             height)
{
  return TRUE;
}

static void
gdk_ios_drag_surface_iface_init (GdkDragSurfaceInterface *iface)
{
  iface->present = gdk_ios_drag_surface_present;
}

G_DEFINE_TYPE_WITH_CODE (GdkIOSDragSurface, gdk_ios_drag_surface, GDK_TYPE_IOS_SURFACE,
                         G_IMPLEMENT_INTERFACE (GDK_TYPE_DRAG_SURFACE, gdk_ios_drag_surface_iface_init))

static void
gdk_ios_drag_surface_class_init (GdkIOSDragSurfaceClass *klass)
{
}

static void
gdk_ios_drag_surface_init (GdkIOSDragSurface *self)
{
}

/* A drag that began in this app */

typedef struct
{
  GdkDrag parent_instance;
  GdkSurface *drag_surface;
  gboolean ended;
} GdkIOSDrag;

typedef struct { GdkDragClass parent_class; } GdkIOSDragClass;

static GType gdk_ios_drag_get_type (void);
G_DEFINE_TYPE (GdkIOSDrag, gdk_ios_drag, GDK_TYPE_DRAG)

static GdkIOSLiftFunc lift_func;
static gboolean lifting;
static GdkIOSDrag *current_drag;

/* Tells the source how it went; once. ACTION is 0 if nothing took it. */
static void
end_drag (GdkIOSDrag    *self,
          GdkDragAction  action)
{
  GdkDrag *drag = GDK_DRAG (self);

  if (self->ended)
    return;
  self->ended = TRUE;

  g_object_ref (drag);
  if (current_drag == self)
    g_clear_object (&current_drag);
  if (action != 0)
    {
      gdk_drag_set_selected_action (drag, action);
      g_signal_emit_by_name (drag, "drop-performed");
      g_signal_emit_by_name (drag, "dnd-finished");
    }
  else
    g_signal_emit_by_name (drag, "cancel", GDK_DRAG_CANCEL_NO_TARGET);
  g_object_unref (drag);
}

static GdkSurface *
gdk_ios_drag_get_drag_surface (GdkDrag *drag)
{
  return ((GdkIOSDrag *) drag)->drag_surface;
}

/* iOS has no way for an app to end a drag: it goes on, and offers nothing */
static void
gdk_ios_drag_cancel (GdkDrag             *drag,
                     GdkDragCancelReason  reason)
{
  end_drag ((GdkIOSDrag *) drag, 0);
}

static void
gdk_ios_drag_finalize (GObject *object)
{
  GdkIOSDrag *self = (GdkIOSDrag *) object;

  if (self->drag_surface != NULL && !GDK_SURFACE_DESTROYED (self->drag_surface))
    gdk_surface_destroy (self->drag_surface);
  self->drag_surface = NULL;

  G_OBJECT_CLASS (gdk_ios_drag_parent_class)->finalize (object);
}

static void
gdk_ios_drag_class_init (GdkIOSDragClass *klass)
{
  G_OBJECT_CLASS (klass)->finalize = gdk_ios_drag_finalize;
  GDK_DRAG_CLASS (klass)->get_drag_surface = gdk_ios_drag_get_drag_surface;
  GDK_DRAG_CLASS (klass)->cancel = gdk_ios_drag_cancel;
}

static void
gdk_ios_drag_init (GdkIOSDrag *self)
{
}

static gboolean
refuse_drag (gpointer drag)
{
  ((GdkIOSDrag *) drag)->ended = TRUE;
  /* not for want of a target: a notebook opens a window for a tab then */
  g_signal_emit_by_name (drag, "cancel", GDK_DRAG_CANCEL_USER_CANCELLED);

  return G_SOURCE_REMOVE;
}

GdkDrag *
_gdk_ios_dnd_drag_begin (GdkSurface         *surface,
                         GdkDevice          *device,
                         GdkContentProvider *content,
                         GdkDragAction       actions,
                         double              dx,
                         double              dy)
{
  GdkIOSDrag *self;

  self = g_object_new (gdk_ios_drag_get_type (),
                       "device", device,
                       "content", content,
                       "actions", actions,
                       "selected-action", actions & GDK_ACTION_COPY ? GDK_ACTION_COPY : actions & GDK_ACTION_MOVE,
                       "surface", surface,
                       NULL);
  self->drag_surface = g_object_new (gdk_ios_drag_surface_get_type (),
                                     "display", gdk_surface_get_display (surface),
                                     NULL);
  if (lifting && current_drag == NULL)
    current_drag = g_object_ref (self);
  else
    g_idle_add_full (G_PRIORITY_DEFAULT, refuse_drag, g_object_ref (self), g_object_unref);

  return GDK_DRAG (self);
}

/* Holds the drag until iOS lets go of the item, which can be on any thread */
@interface GdkIOSDragContent : NSObject
@property (nonatomic) GdkDrag *drag;
@end

@implementation GdkIOSDragContent

- (void)dealloc
{
  GdkDrag *drag = self.drag;

  dispatch_async (dispatch_get_main_queue (), ^{ g_object_unref (drag); });
}

@end

typedef void (^GdkIOSLoaded) (NSData *data, NSError *error);

static void
written (GObject      *drag,
         GAsyncResult *result,
         gpointer      data)
{
  GMemoryOutputStream *stream = data;
  GdkIOSLoaded loaded = (__bridge_transfer GdkIOSLoaded) g_object_steal_data (G_OBJECT (stream), "loaded");
  GError *error = NULL;

  if (gdk_drag_write_finish (GDK_DRAG (drag), result, &error))
    loaded ([NSData dataWithBytes:g_memory_output_stream_get_data (stream)
                           length:g_memory_output_stream_get_data_size (stream)], nil);
  else
    loaded (nil, [NSError errorWithDomain:NSItemProviderErrorDomain
                                     code:NSItemProviderItemUnavailableError
                                 userInfo:@{ NSLocalizedDescriptionKey: @(error->message) }]);
  g_clear_error (&error);
  g_object_unref (stream);
}

static NSArray<UIDragItem *> *
get_items (GdkDrag *drag)
{
  static const struct { const char *mime; NSString *type; } types[] = {
    { "text/html", @"public.html" },
    { "image/png", @"public.png" },
    { "text/plain;charset=utf-8", @"public.utf8-plain-text" },
  };
  NSMutableArray<UIDragItem *> *items = [NSMutableArray new];
  GdkContentProvider *provider = gdk_drag_get_content (drag);
  GdkContentFormats *formats = gdk_content_provider_ref_formats (provider);
  NSItemProvider *item = [NSItemProvider new];
  GValue value = G_VALUE_INIT;
  GSList *files = NULL;

  /* a file is an item of its own, with its name */
  if (gdk_content_formats_contain_gtype (formats, GDK_TYPE_FILE_LIST))
    {
      g_value_init (&value, GDK_TYPE_FILE_LIST);
      if (gdk_content_provider_get_value (provider, &value, NULL) && g_value_get_boxed (&value) != NULL)
        files = gdk_file_list_get_files (g_value_get_boxed (&value));
    }
  else if (gdk_content_formats_contain_gtype (formats, G_TYPE_FILE))
    {
      g_value_init (&value, G_TYPE_FILE);
      if (gdk_content_provider_get_value (provider, &value, NULL) && g_value_get_object (&value) != NULL)
        files = g_slist_prepend (NULL, g_value_get_object (&value));
    }
  for (GSList *l = files; l != NULL; l = l->next)
    {
      char *path = g_file_get_path (l->data);
      NSItemProvider *file = path == NULL ? nil :
        [[NSItemProvider alloc] initWithContentsOfURL:[NSURL fileURLWithPath:@(path)]];

      if (file != nil)
        {
          file.suggestedName = @(path).lastPathComponent;
          [items addObject:[[UIDragItem alloc] initWithItemProvider:file]];
        }
      g_free (path);
    }
  g_slist_free (files);
  if (G_IS_VALUE (&value))
    g_value_unset (&value);

  formats = gdk_content_formats_union_serialize_mime_types (formats);
  for (guint i = 0; items.count == 0 && i < G_N_ELEMENTS (types); i++)
    {
      const char *mime = g_intern_string (types[i].mime);
      GdkIOSDragContent *content;

      if (!gdk_content_formats_contain_mime_type (formats, mime))
        continue;
      content = [GdkIOSDragContent new];
      content.drag = g_object_ref (drag);
      [item registerDataRepresentationForTypeIdentifier:types[i].type
                                             visibility:NSItemProviderRepresentationVisibilityAll
                                            loadHandler:^NSProgress * (GdkIOSLoaded loaded) {
        GdkIOSLoaded copy = [loaded copy];

        dispatch_async (dispatch_get_main_queue (), ^{
          GOutputStream *stream = g_memory_output_stream_new_resizable ();

          g_object_set_data (G_OBJECT (stream), "loaded", (__bridge_retained gpointer) copy);
          gdk_drag_write_async (content.drag, mime, stream, G_PRIORITY_DEFAULT, NULL, written, stream);
        });
        return nil;
      }];
    }
  if (item.registeredTypeIdentifiers.count > 0)
    [items addObject:[[UIDragItem alloc] initWithItemProvider:item]];
  /* what only this program understands; iOS wants an item all the same */
  if (items.count == 0)
    [items addObject:[[UIDragItem alloc] initWithItemProvider:item]];
  gdk_content_formats_unref (formats);

  return items;
}

/* A drop, of our own drag or that of another app */

typedef struct
{
  GdkDrop parent_instance;
  gpointer items; /* NSArray<NSItemProvider *> */
  GdkDragAction action;
} GdkIOSDrop;

typedef struct { GdkDropClass parent_class; } GdkIOSDropClass;

static GType gdk_ios_drop_get_type (void);
G_DEFINE_TYPE (GdkIOSDrop, gdk_ios_drop, GDK_TYPE_DROP)

static void
gdk_ios_drop_status (GdkDrop       *drop,
                     GdkDragAction  actions,
                     GdkDragAction  preferred)
{
  GdkIOSDrop *self = (GdkIOSDrop *) drop;

  self->action = preferred != 0 ? preferred :
                 actions & GDK_ACTION_COPY ? GDK_ACTION_COPY : actions & GDK_ACTION_MOVE;
}

static void
gdk_ios_drop_finish (GdkDrop       *drop,
                     GdkDragAction  action)
{
  GdkDrag *drag = gdk_drop_get_drag (drop);

  if (drag != NULL)
    end_drag ((GdkIOSDrag *) drag, action);
}

static BOOL
is_file (NSItemProvider *item)
{
  return item.suggestedName.length > 0 && [item hasItemConformingToTypeIdentifier:UTTypeData.identifier];
}

static NSItemProvider *
find_item (NSArray<NSItemProvider *> *items,
           UTType                    *type)
{
  for (NSItemProvider *item in items)
    if ([item hasItemConformingToTypeIdentifier:type.identifier])
      return item;
  return nil;
}

static GdkContentFormats *
get_formats (NSArray<NSItemProvider *> *items)
{
  GdkContentFormatsBuilder *builder = gdk_content_formats_builder_new ();
  BOOL files = NO;

  for (NSItemProvider *item in items)
    files = files || is_file (item);
  if (files || find_item (items, UTTypeURL) != nil)
    gdk_content_formats_builder_add_mime_type (builder, "text/uri-list");
  if (find_item (items, UTTypeImage) != nil)
    gdk_content_formats_builder_add_mime_type (builder, "image/png");
  if (find_item (items, UTTypeHTML) != nil)
    gdk_content_formats_builder_add_mime_type (builder, "text/html");
  if (find_item (items, UTTypeText) != nil || find_item (items, UTTypeURL) != nil)
    {
      gdk_content_formats_builder_add_mime_type (builder, "text/plain;charset=utf-8");
      gdk_content_formats_builder_add_mime_type (builder, "text/plain");
    }

  return gdk_content_formats_builder_free_to_formats (builder);
}

static void
return_data (GTask   *task,
             NSData  *data,
             NSError *error)
{
  if (data != nil)
    g_task_return_pointer (task,
                           g_memory_input_stream_new_from_data (g_memdup2 (data.bytes, data.length), data.length, g_free),
                           g_object_unref);
  else
    g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_FAILED, "%s",
                             error != nil ? error.localizedDescription.UTF8String : _("No compatible formats to transfer contents."));
  g_object_unref (task);
}

static void
own_written (GObject      *drag,
             GAsyncResult *result,
             gpointer      data)
{
  GTask *task = data;
  GMemoryOutputStream *stream = g_object_get_data (G_OBJECT (task), "stream");
  GError *error = NULL;

  if (gdk_drag_write_finish (GDK_DRAG (drag), result, &error))
    return_data (task, [NSData dataWithBytes:g_memory_output_stream_get_data (stream)
                                      length:g_memory_output_stream_get_data_size (stream)], nil);
  else
    {
      g_task_return_error (task, error);
      g_object_unref (task);
    }
}

static void
gdk_ios_drop_read_async (GdkDrop             *drop,
                         GdkContentFormats   *formats,
                         int                  io_priority,
                         GCancellable        *cancellable,
                         GAsyncReadyCallback  callback,
                         gpointer             user_data)
{
  NSArray<NSItemProvider *> *items = (__bridge NSArray *) ((GdkIOSDrop *) drop)->items;
  GTask *task = g_task_new (drop, cancellable, callback, user_data);
  GdkDrag *drag = gdk_drop_get_drag (drop);
  const char *mime = gdk_content_formats_match_mime_type (formats, gdk_drop_get_formats (drop));
  NSItemProvider *item = nil;
  Class wanted = Nil;

  mime = mime != NULL ? g_intern_string (mime) : NULL;
  g_task_set_source_tag (task, gdk_ios_drop_read_async);
  g_task_set_priority (task, io_priority);
  g_task_set_task_data (task, (gpointer) mime, NULL);

  if (mime == NULL)
    {
      g_task_return_new_error (task, G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                               _("No compatible formats to transfer contents."));
      g_object_unref (task);
      return;
    }
  if (drag != NULL)
    {
      GOutputStream *stream = g_memory_output_stream_new_resizable ();

      g_object_set_data_full (G_OBJECT (task), "stream", stream, g_object_unref);
      gdk_drag_write_async (drag, mime, stream, io_priority, cancellable, own_written, task);
      return;
    }

  if (g_str_equal (mime, "text/uri-list"))
    {
      NSMutableArray<NSItemProvider *> *files = [NSMutableArray new];

      for (NSItemProvider *candidate in items)
        if (is_file (candidate))
          [files addObject:candidate];
      if (files.count > 0)
        {
          _gdk_ios_clipboard_read_files (task, (__bridge gpointer) files);
          return;
        }
      item = find_item (items, UTTypeURL);
      wanted = NSURL.class;
    }
  else if (g_str_equal (mime, "image/png"))
    {
      item = find_item (items, UTTypeImage);
      wanted = UIImage.class;
    }
  else if (g_str_equal (mime, "text/html"))
    {
      item = find_item (items, UTTypeHTML);
      [item loadDataRepresentationForTypeIdentifier:UTTypeHTML.identifier
                                  completionHandler:^(NSData *data, NSError *error) {
        dispatch_async (dispatch_get_main_queue (), ^{ return_data (task, data, error); });
      }];
      if (item == nil)
        return_data (task, nil, nil);
      return;
    }
  else
    {
      item = find_item (items, UTTypeText);
      wanted = NSString.class;
      if (item == nil)
        {
          item = find_item (items, UTTypeURL);
          wanted = NSURL.class;
        }
    }

  if (item == nil || ![item canLoadObjectOfClass:wanted])
    {
      return_data (task, nil, nil);
      return;
    }
  [item loadObjectOfClass:wanted completionHandler:^(id<NSItemProviderReading> object, NSError *error) {
    dispatch_async (dispatch_get_main_queue (), ^{
      id result = object;
      NSData *data = nil;

      if ([result isKindOfClass:UIImage.class])
        data = (__bridge_transfer NSData *) _gdk_ios_clipboard_png ((__bridge gpointer) result);
      else if ([result isKindOfClass:NSURL.class])
        data = [((NSURL *) result).absoluteString dataUsingEncoding:NSUTF8StringEncoding];
      else if ([result isKindOfClass:NSString.class])
        data = [(NSString *) result dataUsingEncoding:NSUTF8StringEncoding];
      return_data (task, data, error);
    });
  }];
}

static GInputStream *
gdk_ios_drop_read_finish (GdkDrop       *drop,
                          GAsyncResult  *result,
                          const char   **out_mime_type,
                          GError       **error)
{
  GTask *task = G_TASK (result);

  if (out_mime_type != NULL)
    *out_mime_type = g_task_had_error (task) ? NULL : g_task_get_task_data (task);
  return g_task_propagate_pointer (task, error);
}

static void
gdk_ios_drop_finalize (GObject *object)
{
  GdkIOSDrop *self = (GdkIOSDrop *) object;

  if (self->items != NULL)
    CFRelease (self->items);

  G_OBJECT_CLASS (gdk_ios_drop_parent_class)->finalize (object);
}

static void
gdk_ios_drop_class_init (GdkIOSDropClass *klass)
{
  GdkDropClass *drop_class = GDK_DROP_CLASS (klass);

  G_OBJECT_CLASS (klass)->finalize = gdk_ios_drop_finalize;
  drop_class->status = gdk_ios_drop_status;
  drop_class->finish = gdk_ios_drop_finish;
  drop_class->read_async = gdk_ios_drop_read_async;
  drop_class->read_finish = gdk_ios_drop_read_finish;
}

static void
gdk_ios_drop_init (GdkIOSDrop *self)
{
}

/* What iOS asks and tells */

@interface GdkIOSDnd : NSObject <UIDragInteractionDelegate, UIDropInteractionDelegate>
@property (nonatomic) UIImage *picture;
@property (nonatomic) CGRect area;
@property (nonatomic) GdkDrag *drag; /* of the session, a reference */
@property (nonatomic) GdkDrop *drop; /* a reference */
@end

static CGPoint
get_place (id<UIDragDropSession> session,
           id<UIInteraction>     interaction)
{
  CGPoint point = [session locationInView:interaction.view];

  point.x += ((GdkIOSView *) interaction.view).offset;

  return point;
}

@implementation GdkIOSDnd

- (NSArray<UIDragItem *> *)dragInteraction:(UIDragInteraction *)interaction
                  itemsForBeginningSession:(id<UIDragSession>)session
{
  CGPoint point = get_place (session, interaction);
  GdkIOSDisplay *display = gdk_ios_display_get_instance ();
  GdkTexture *texture = NULL;
  graphene_rect_t area;
  GdkIOSSurface *surface;
  gboolean found;
  double x, y;

  if (display == NULL || lift_func == NULL || current_drag != NULL)
    return @[];
  surface = _gdk_ios_display_surface_at (display, point.x, point.y, &x, &y);
  if (surface == NULL)
    return @[];

  lifting = TRUE;
  found = lift_func (GDK_SURFACE (surface), x, y, &texture, &area);
  lifting = FALSE;
  if (!found || current_drag == NULL)
    {
      g_clear_object (&texture);
      return @[];
    }

  self.picture = nil;
  if (texture != NULL)
    {
      GBytes *bytes = gdk_texture_save_to_png_bytes (texture);

      self.picture = [UIImage imageWithData:[NSData dataWithBytes:g_bytes_get_data (bytes, NULL)
                                                           length:g_bytes_get_size (bytes)]];
      self.area = CGRectMake (GDK_SURFACE (surface)->x - _gdk_ios_root_get_offset (GDK_SURFACE (surface)) + area.origin.x, GDK_SURFACE (surface)->y + area.origin.y,
                              area.size.width, area.size.height);
      g_bytes_unref (bytes);
      g_object_unref (texture);
    }
  g_clear_object (&_drag);
  _drag = g_object_ref (GDK_DRAG (current_drag));

  return get_items (self.drag);
}

- (UITargetedDragPreview *)dragInteraction:(UIDragInteraction *)interaction
                     previewForLiftingItem:(UIDragItem *)item
                                   session:(id<UIDragSession>)session
{
  UIImageView *view;
  UIDragPreviewTarget *target;

  if (self.picture == nil)
    return nil;
  view = [[UIImageView alloc] initWithImage:self.picture];
  view.frame = CGRectMake (0, 0, self.area.size.width, self.area.size.height);
  target = [[UIDragPreviewTarget alloc] initWithContainer:interaction.view
                                                   center:CGPointMake (CGRectGetMidX (self.area), CGRectGetMidY (self.area))];
  return [[UITargetedDragPreview alloc] initWithView:view parameters:[UIDragPreviewParameters new] target:target];
}

- (BOOL)dragInteraction:(UIDragInteraction *)interaction
  sessionAllowsMoveOperation:(id<UIDragSession>)session
{
  return self.drag != NULL && (gdk_drag_get_actions (self.drag) & GDK_ACTION_MOVE) != 0;
}

- (void)endWith:(GdkDragAction)action
{
  GdkDrag *drag = self.drag;

  if (drag == NULL)
    return;
  _drag = NULL;
  end_drag ((GdkIOSDrag *) drag, action);
  g_object_unref (drag);
}

/* the finger let go before it moved */
- (void)dragInteraction:(UIDragInteraction *)interaction
                   item:(UIDragItem *)item
willAnimateCancelWithAnimator:(id<UIDragAnimating>)animator
{
  [self endWith:0];
}

- (void)dragInteraction:(UIDragInteraction *)interaction
                session:(id<UIDragSession>)session
    didEndWithOperation:(UIDropOperation)operation
{
  if (operation == UIDropOperationCancel || operation == UIDropOperationForbidden)
    [self endWith:0];
  else if (self.drop == NULL || gdk_drop_get_drag (self.drop) != self.drag)
    [self endWith:operation == UIDropOperationMove ? GDK_ACTION_MOVE : GDK_ACTION_COPY];
  else
    g_clear_object (&_drag); /* the widget that got it says when it has read it */
}

- (BOOL)dropInteraction:(UIDropInteraction *)interaction
       canHandleSession:(id<UIDropSession>)session
{
  return YES;
}

- (void)leave
{
  GdkDrop *drop = self.drop;

  if (drop == NULL)
    return;
  _drop = NULL;
  gdk_drop_emit_leave_event (drop, TRUE, GDK_CURRENT_TIME);
  g_object_unref (drop);
}

- (UIDropProposal *)dropInteraction:(UIDropInteraction *)interaction
                   sessionDidUpdate:(id<UIDropSession>)session
{
  CGPoint point = get_place (session, interaction);
  GdkIOSDisplay *display = gdk_ios_display_get_instance ();
  GdkDrag *drag = session.localDragSession != nil ? self.drag : NULL;
  GdkDragAction action;
  GdkIOSSurface *surface;
  double x, y;

  surface = display == NULL ? NULL : _gdk_ios_display_surface_at (display, point.x, point.y, &x, &y);
  if (self.drop != NULL && (GdkSurface *) surface != gdk_drop_get_surface (self.drop))
    [self leave];
  if (surface == NULL || (session.localDragSession != nil && drag == NULL))
    return [[UIDropProposal alloc] initWithDropOperation:UIDropOperationCancel];

  if (self.drop == NULL)
    {
      NSArray<NSItemProvider *> *items = [session.items valueForKey:@"itemProvider"];
      /* as data too: a target for a list of files takes a file */
      GdkContentFormats *formats = drag != NULL ? gdk_content_formats_union_serialize_mime_types (gdk_content_formats_ref (gdk_drag_get_formats (drag)))
                                                : get_formats (items);

      _drop = g_object_new (gdk_ios_drop_get_type (),
                            "actions", drag != NULL ? gdk_drag_get_actions (drag) : GDK_ACTION_COPY,
                            "device", gdk_seat_get_pointer (gdk_display_get_default_seat (GDK_DISPLAY (display))),
                            "drag", drag,
                            "formats", formats,
                            "surface", surface,
                            NULL);
      ((GdkIOSDrop *) _drop)->items = (__bridge_retained gpointer) items;
      gdk_content_formats_unref (formats);
      gdk_drop_emit_enter_event (_drop, TRUE, x, y, GDK_CURRENT_TIME);
    }
  gdk_drop_emit_motion_event (self.drop, TRUE, x, y, GDK_CURRENT_TIME);

  action = ((GdkIOSDrop *) self.drop)->action;
  return [[UIDropProposal alloc] initWithDropOperation:action & GDK_ACTION_MOVE ? UIDropOperationMove :
                                                       action != 0 ? UIDropOperationCopy : UIDropOperationCancel];
}

- (void)dropInteraction:(UIDropInteraction *)interaction
         sessionDidExit:(id<UIDropSession>)session
{
  [self leave];
}

- (void)dropInteraction:(UIDropInteraction *)interaction
            performDrop:(id<UIDropSession>)session
{
  CGPoint point = get_place (session, interaction);

  GdkIOSDrop *drop = (GdkIOSDrop *) self.drop;

  if (drop == NULL)
    return;
  /* the items had only names of types until now, and would never load */
  CFRelease (drop->items);
  drop->items = (__bridge_retained gpointer) [session.items valueForKey:@"itemProvider"];
  gdk_drop_emit_drop_event (self.drop, TRUE,
                            point.x - gdk_drop_get_surface (self.drop)->x,
                            point.y - gdk_drop_get_surface (self.drop)->y, GDK_CURRENT_TIME);
}

- (void)dropInteraction:(UIDropInteraction *)interaction
          sessionDidEnd:(id<UIDropSession>)session
{
  g_clear_object (&_drop);
}

@end

void
_gdk_ios_dnd_set_lift_func (GdkIOSLiftFunc func)
{
  lift_func = func;
}

void
_gdk_ios_dnd_install (gpointer view)
{
  static GdkIOSDnd *delegate; /* the interactions do not hold it */
  UIDragInteraction *drag;

  /* one for all windows: a drag goes from one to the other */
  if (delegate == nil)
    delegate = [GdkIOSDnd new];
  drag = [[UIDragInteraction alloc] initWithDelegate:delegate];
  drag.enabled = YES; /* a phone needs this */
  [(__bridge UIView *) view addInteraction:drag];
  [(__bridge UIView *) view addInteraction:[[UIDropInteraction alloc] initWithDelegate:delegate]];
}
