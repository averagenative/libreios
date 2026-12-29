/* GTK - The GIMP Toolkit
 * gtkfilechoosernativeios.c: the file and photo pickers of iOS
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

#include "gtkfilechoosernativeprivate.h"
#include "gtknativedialogprivate.h"

#include "deprecated/gtkdialog.h"
#include "deprecated/gtkfilechooser.h"
#include "gtkfilefilter.h"
#include "gtkprivate.h"

#include "gdk/ios/gdkiosroot-private.h"

#import <PhotosUI/PhotosUI.h>
#import <UIKit/UIKit.h>
#import <UniformTypeIdentifiers/UniformTypeIdentifiers.h>

G_GNUC_BEGIN_IGNORE_DEPRECATIONS

/* iOS lets the app into a file outside its folder only until the app ends,
 * unless the app keeps a "bookmark" of it. A program remembers the path, in its
 * recent files or in a session, so the bookmarks are kept here and opened at the
 * next start, before the program looks for its files. The newest come first. */
#define MAX_KEPT_FILES 100

static NSURL *
get_kept_files_url (void)
{
  return [NSURL fileURLWithPath:[@(g_get_user_data_dir ()) stringByAppendingPathComponent:@"gtk-4.0/ios-files.plist"]];
}

static NSArray<NSDictionary *> *
load_kept_files (void)
{
  NSArray *kept = [NSArray arrayWithContentsOfURL:get_kept_files_url () error:nil];
  NSMutableArray<NSDictionary *> *valid = [NSMutableArray array];

  for (NSDictionary *item in kept)
    if ([item isKindOfClass:[NSDictionary class]] &&
        [item[@"path"] isKindOfClass:[NSString class]] &&
        [item[@"bookmark"] isKindOfClass:[NSData class]])
      [valid addObject:item];

  return valid;
}

static void
save_kept_files (NSArray<NSDictionary *> *kept)
{
  NSURL *url = get_kept_files_url ();
  NSData *data = [NSPropertyListSerialization dataWithPropertyList:kept
                                                            format:NSPropertyListBinaryFormat_v1_0
                                                           options:0
                                                             error:nil];

  [NSFileManager.defaultManager createDirectoryAtURL:url.URLByDeletingLastPathComponent
                         withIntermediateDirectories:YES
                                          attributes:nil
                                               error:nil];
  [data writeToURL:url options:NSDataWritingAtomic error:nil];
}

/* The program has access to URLS now */
static void
keep_files (NSArray<NSURL *> *urls)
{
  NSMutableArray<NSDictionary *> *kept = [NSMutableArray array];
  NSMutableSet<NSString *> *paths = [NSMutableSet set];

  for (NSURL *url in urls)
    {
      NSData *bookmark = [url bookmarkDataWithOptions:NSURLBookmarkCreationMinimalBookmark
                       includingResourceValuesForKeys:nil
                                        relativeToURL:nil
                                                error:nil];

      if (bookmark == nil || [paths containsObject:url.path])
        continue;
      [paths addObject:url.path];
      [kept addObject:@{ @"path": url.path, @"bookmark": bookmark }];
    }
  for (NSDictionary *item in load_kept_files ())
    if (![paths containsObject:item[@"path"]])
      [kept addObject:item];
  if (kept.count > MAX_KEPT_FILES)
    [kept removeObjectsInRange:NSMakeRange (MAX_KEPT_FILES, kept.count - MAX_KEPT_FILES)];
  save_kept_files (kept);
}

void
gtk_ios_open_kept_files (void)
{
  static gboolean opened = FALSE;
  gint64 start = g_get_monotonic_time ();
  NSArray<NSDictionary *> *kept;
  guint n_opened = 0;

  if (opened)
    return;
  opened = TRUE;

  kept = load_kept_files ();
  for (NSDictionary *item in kept)
    {
      BOOL stale = NO;
      NSURL *url = [NSURL URLByResolvingBookmarkData:item[@"bookmark"]
                                             options:NSURLBookmarkResolutionWithoutUI | NSURLBookmarkResolutionWithoutMounting
                                       relativeToURL:nil
                                 bookmarkDataIsStale:&stale
                                               error:nil];

      /* One that does not open stays: a file of iCloud can be back later */
      if ([url startAccessingSecurityScopedResource])
        n_opened++;
    }

  if (kept.count > 0)
    g_debug ("Opened %u of %u kept files in %d ms", n_opened, (guint) kept.count,
             (int) ((g_get_monotonic_time () - start) / 1000));
}

/* The picker keeps no strong reference to its delegate: mode_data has it. */
@interface GtkIOSFilePicker : NSObject <UIDocumentPickerDelegate,
                                        PHPickerViewControllerDelegate,
                                        UIAdaptivePresentationControllerDelegate>
@property (nonatomic) GtkFileChooserNative *chooser; /* owned until the answer */
@property (nonatomic, strong) UIViewController *controller;
@property (nonatomic, strong) NSURL *placeholder; /* the empty file of "save" */
@end

@implementation GtkIOSFilePicker

/* PATHS is nil when nothing was chosen */
- (void)answer:(NSArray<NSString *> *)paths
{
  GtkFileChooserNative *chooser = self.chooser;
  GtkIOSFilePicker *me = self;

  if (chooser == NULL)
    return;

  self.chooser = NULL;
  if (chooser->mode_data != NULL)
    me = (__bridge_transfer GtkIOSFilePicker *) g_steal_pointer (&chooser->mode_data);
  if (me.placeholder != nil)
    [NSFileManager.defaultManager removeItemAtURL:me.placeholder.URLByDeletingLastPathComponent error:nil];

  g_slist_free_full (g_steal_pointer (&chooser->custom_files), g_object_unref);
  for (NSString *path in paths)
    chooser->custom_files = g_slist_append (chooser->custom_files,
                                            g_file_new_for_path (path.fileSystemRepresentation));

  _gtk_native_dialog_emit_response (GTK_NATIVE_DIALOG (chooser),
                                    paths.count > 0 ? GTK_RESPONSE_ACCEPT : GTK_RESPONSE_CANCEL);
  g_object_unref (chooser);
}

- (void)documentPicker:(UIDocumentPickerViewController *)picker
    didPickDocumentsAtURLs:(NSArray<NSURL *> *)urls
{
  NSMutableArray<NSString *> *paths = [NSMutableArray array];

  for (NSURL *url in urls)
    {
      /* Never stopped: a GFile does not say when the program is done with it */
      [url startAccessingSecurityScopedResource];
      [paths addObject:url.path];
    }
  keep_files (urls);
  [self answer:paths];
}

- (void)documentPickerWasCancelled:(UIDocumentPickerViewController *)picker
{
  [self answer:nil];
}

- (void)presentationControllerDidDismiss:(UIPresentationController *)presentation
{
  [self answer:nil];
}

- (void)picker:(PHPickerViewController *)picker
    didFinishPicking:(NSArray<PHPickerResult *> *)results
{
  NSMutableDictionary<NSNumber *, NSString *> *paths = [NSMutableDictionary dictionary];
  dispatch_group_t group = dispatch_group_create ();

  [picker dismissViewControllerAnimated:YES completion:nil];

  [results enumerateObjectsUsingBlock:^(PHPickerResult *result, NSUInteger i, BOOL *stop) {
    NSItemProvider *provider = result.itemProvider;
    NSString *type = nil;

    for (NSString *identifier in provider.registeredTypeIdentifiers)
      {
        UTType *candidate = [UTType typeWithIdentifier:identifier];

        if ([candidate conformsToType:UTTypeImage] || [candidate conformsToType:UTTypeMovie])
          {
            type = identifier;
            break;
          }
      }
    if (type == nil)
      return;

    dispatch_group_enter (group);
    [provider loadFileRepresentationForTypeIdentifier:type
                                    completionHandler:^(NSURL *url, NSError *error) {
      /* On another thread, and the file is gone after this block */
      if (url != nil)
        {
          NSFileManager *files = NSFileManager.defaultManager;
          NSURL *folder = [[NSURL fileURLWithPath:NSTemporaryDirectory () isDirectory:YES]
              URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
          NSURL *copy = [folder URLByAppendingPathComponent:url.lastPathComponent];

          if ([files createDirectoryAtURL:folder withIntermediateDirectories:YES attributes:nil error:&error] &&
              [files copyItemAtURL:url toURL:copy error:&error])
            {
              @synchronized (paths)
                {
                  paths[@(i)] = copy.path;
                }
            }
        }
      if (error != nil)
        g_warning ("cannot read the photo: %s", error.localizedDescription.UTF8String);
      dispatch_group_leave (group);
    }];
  }];

  dispatch_group_notify (group, dispatch_get_main_queue (), ^{
    NSArray<NSNumber *> *order = [paths.allKeys sortedArrayUsingSelector:@selector (compare:)];

    [self answer:[paths objectsForKeys:order notFoundMarker:@""]];
  });
}

@end

/* A pattern like *.[pP][nN][gG], or NULL when it is anything else */
static char *
get_suffix (const char *pattern)
{
  GString *suffix;

  if (!g_str_has_prefix (pattern, "*."))
    return NULL;

  suffix = g_string_new (NULL);
  for (const char *p = pattern + 2; *p != '\0'; p++)
    {
      if (p[0] == '[' && p[1] != '\0' && p[2] != '\0' && p[3] == ']')
        {
          g_string_append_c (suffix, g_ascii_tolower (p[1]));
          p += 3;
        }
      else if (g_ascii_isalnum (*p) || *p == '.' || *p == '-' || *p == '_')
        g_string_append_c (suffix, *p);
      else
        return (char *) g_string_free (suffix, TRUE);
    }

  return g_string_free (suffix, FALSE);
}

static UTType *
get_type (guint32     kind,
          const char *value)
{
  if (kind == 0)
    {
      char *suffix = get_suffix (value);
      const char *last = suffix != NULL ? strrchr (suffix, '.') : NULL;
      UTType *type = nil;

      if (suffix != NULL && *suffix != '\0')
        type = [UTType typeWithFilenameExtension:@(last != NULL ? last + 1 : suffix)];
      g_free (suffix);
      return type;
    }

  if (strcmp (value, "image/*") == 0)
    return UTTypeImage;
  if (strcmp (value, "video/*") == 0)
    return UTTypeMovie;
  if (strcmp (value, "audio/*") == 0)
    return UTTypeAudio;
  if (strcmp (value, "text/*") == 0)
    return UTTypeText;
  /* GIO's content types are MIME types or, with Cocoa, Apple's own */
  if (strchr (value, '/') != NULL)
    return [UTType typeWithMIMEType:@(value)];
  return [UTType typeWithIdentifier:@(value)];
}

/* iOS lets nobody choose between filters, so all of them count together. What
 * iOS cannot express must not hide a file: then every file can be chosen. */
static NSArray<UTType *> *
get_types (GtkFileChooser *chooser)
{
  NSMutableOrderedSet<UTType *> *types = [NSMutableOrderedSet orderedSet];
  GListModel *filters = gtk_file_chooser_get_filters (chooser);
  GListStore *all = g_list_store_new (GTK_TYPE_FILE_FILTER);
  gboolean every = FALSE;

  for (guint i = 0; i < g_list_model_get_n_items (filters); i++)
    {
      GtkFileFilter *filter = g_list_model_get_item (filters, i);

      g_list_store_append (all, filter);
      g_object_unref (filter);
    }
  if (g_list_model_get_n_items (G_LIST_MODEL (all)) == 0 && gtk_file_chooser_get_filter (chooser) != NULL)
    g_list_store_append (all, gtk_file_chooser_get_filter (chooser));

  for (guint i = 0; i < g_list_model_get_n_items (G_LIST_MODEL (all)); i++)
    {
      GtkFileFilter *filter = g_list_model_get_item (G_LIST_MODEL (all), i);
      GVariant *variant = g_variant_ref_sink (gtk_file_filter_to_gvariant (filter));
      GVariantIter *iter;
      guint32 kind;
      const char *value;

      g_variant_get (variant, "(&sa(us))", NULL, &iter);
      while (g_variant_iter_next (iter, "(u&s)", &kind, &value))
        {
          UTType *type = get_type (kind, value);

          if (type != nil)
            [types addObject:type];
          else
            every = TRUE;
        }
      g_variant_iter_free (iter);
      g_variant_unref (variant);
      g_object_unref (filter);
    }

  g_object_unref (all);
  g_object_unref (filters);

  return every || types.count == 0 ? @[ UTTypeItem ] : types.array;
}

/* The photo picker, when the dialog is for nothing but pictures and films */
static PHPickerViewController *
create_photo_picker (NSArray<UTType *> *types,
                     gboolean           multiple)
{
  gboolean images = FALSE, movies = FALSE;
  PHPickerConfiguration *configuration;

  for (UTType *type in types)
    {
      if ([type conformsToType:UTTypeImage])
        images = TRUE;
      else if ([type conformsToType:UTTypeMovie])
        movies = TRUE;
      else
        return nil;
    }

  /* Without a photo library in it, there is no question for permission */
  configuration = [PHPickerConfiguration new];
  configuration.selectionLimit = multiple ? 0 : 1;
  /* JPEG instead of HEIC, which most programs do not read */
  configuration.preferredAssetRepresentationMode = PHPickerConfigurationAssetRepresentationModeCompatible;
  if (images && movies)
    configuration.filter = [PHPickerFilter anyFilterMatchingSubfilters:@[ PHPickerFilter.imagesFilter, PHPickerFilter.videosFilter ]];
  else
    configuration.filter = images ? PHPickerFilter.imagesFilter : PHPickerFilter.videosFilter;

  return [[PHPickerViewController alloc] initWithConfiguration:configuration];
}

/* The picker exports an empty file under the suggested name. The person picks
 * the folder and can change the name, and the program writes to that file. */
static UIDocumentPickerViewController *
create_save_picker (GtkFileChooserNative *self,
                    GtkIOSFilePicker     *delegate)
{
  NSString *name = self->current_name != NULL ? @(self->current_name).lastPathComponent : nil;
  NSFileManager *files = NSFileManager.defaultManager;
  NSURL *folder;
  NSURL *file;

  if (name.length == 0 && self->current_file != NULL)
    {
      char *base = g_file_get_basename (self->current_file);

      name = base != NULL ? @(base) : nil;
      g_free (base);
    }
  if (name.length == 0)
    name = @"Untitled";

  folder = [[NSURL fileURLWithPath:NSTemporaryDirectory () isDirectory:YES]
      URLByAppendingPathComponent:NSUUID.UUID.UUIDString isDirectory:YES];
  file = [folder URLByAppendingPathComponent:name];
  if (![files createDirectoryAtURL:folder withIntermediateDirectories:YES attributes:nil error:nil] ||
      ![[NSData data] writeToURL:file atomically:NO])
    return nil;

  delegate.placeholder = file;
  return [[UIDocumentPickerViewController alloc] initForExportingURLs:@[ file ] asCopy:YES];
}

gboolean
gtk_file_chooser_native_ios_show (GtkFileChooserNative *self)
{
  GtkFileChooser *chooser = GTK_FILE_CHOOSER (self);
  GtkFileChooserAction action = gtk_file_chooser_get_action (chooser);
  gboolean multiple = gtk_file_chooser_get_select_multiple (GTK_FILE_CHOOSER (self->dialog));
  UIView *root = (__bridge UIView *) _gdk_ios_root_get_root_view ();
  UIViewController *parent = root.window.rootViewController;
  GtkIOSFilePicker *delegate = [GtkIOSFilePicker new];
  UIViewController *controller = nil;

  if (parent == nil)
    return FALSE;
  while (parent.presentedViewController != nil && !parent.presentedViewController.isBeingDismissed)
    parent = parent.presentedViewController;

  if (action == GTK_FILE_CHOOSER_ACTION_OPEN)
    {
      NSArray<UTType *> *types = get_types (chooser);
      PHPickerViewController *photos = create_photo_picker (types, multiple);

      photos.delegate = delegate;
      controller = photos;
      if (controller == nil)
        controller = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:types asCopy:NO];
    }
  else if (action == GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER)
    controller = [[UIDocumentPickerViewController alloc] initForOpeningContentTypes:@[ UTTypeFolder ] asCopy:NO];
  else
    controller = create_save_picker (self, delegate);
  if (controller == nil)
    return FALSE;

  if ([controller isKindOfClass:[UIDocumentPickerViewController class]])
    {
      UIDocumentPickerViewController *documents = (UIDocumentPickerViewController *) controller;
      char *folder = self->current_folder != NULL ? g_file_get_path (self->current_folder) : NULL;

      documents.delegate = delegate;
      documents.shouldShowFileExtensions = YES;
      if (action != GTK_FILE_CHOOSER_ACTION_SAVE)
        documents.allowsMultipleSelection = multiple;
      if (folder != NULL)
        documents.directoryURL = [NSURL fileURLWithPath:@(folder) isDirectory:YES];
      g_free (folder);
    }

  delegate.chooser = g_object_ref (self);
  delegate.controller = controller;
  controller.presentationController.delegate = delegate;
  self->mode_data = (__bridge_retained gpointer) delegate;
  [parent presentViewController:controller animated:YES completion:nil];

  return TRUE;
}

/* The program closed the dialog: no answer */
void
gtk_file_chooser_native_ios_hide (GtkFileChooserNative *self)
{
  GtkIOSFilePicker *delegate;

  if (self->mode_data == NULL)
    return;

  delegate = (__bridge_transfer GtkIOSFilePicker *) g_steal_pointer (&self->mode_data);
  delegate.chooser = NULL;
  [delegate.controller dismissViewControllerAnimated:YES completion:nil];
  if (delegate.placeholder != nil)
    [NSFileManager.defaultManager removeItemAtURL:delegate.placeholder.URLByDeletingLastPathComponent error:nil];
  g_object_unref (self);
}

G_GNUC_END_IGNORE_DEPRECATIONS
