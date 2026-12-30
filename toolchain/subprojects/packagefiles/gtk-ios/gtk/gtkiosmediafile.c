/*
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
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#include "config.h"

#include "gtkiosplayerprivate.h"

#include "gtksnapshot.h"

#import <AVFoundation/AVFoundation.h>
#import <UIKit/UIKit.h>

/* GtkMediaFile with the player of iOS. It plays the sound by itself; its
 * pictures are copied into textures, at most one for each frame of the screen.
 * A file that iOS cannot play, as Matroska, goes to GtkIOSDecoder.
 *
 * All calls come on the main thread, which GTK and UIKit share. */

#define LARGEST_SIDE 1920 /* of a picture, in pixels */

@interface GtkIOSPlayer ()
@property (nonatomic) CADisplayLink *link;
@property (nonatomic) AVPlayer *player;
@property (nonatomic) AVPlayerItem *item;
@property (nonatomic) AVPlayerItemVideoOutput *output;
@property (nonatomic) int waiting;         /* frames to look for a new picture while paused */
@property (nonatomic) BOOL watching;
@property (nonatomic) int seeks;
@end

/* The streams that are heard. Music of other apps goes on until there is one,
 * and may come back after the last. */
static NSMutableSet *heard;

/* libreios-record has the sound: another category would end the recording */
static BOOL
is_recording (void)
{
  return [AVAudioSession.sharedInstance.category isEqualToString:AVAudioSessionCategoryPlayAndRecord];
}

static void
let_others_play (void)
{
  dispatch_after (dispatch_time (DISPATCH_TIME_NOW, NSEC_PER_SEC), dispatch_get_main_queue (), ^{
    if (heard.count > 0 || is_recording ())
      return;
    /* it can take long, and must not stop the drawing */
    dispatch_async (dispatch_get_global_queue (QOS_CLASS_UTILITY, 0), ^{
      [AVAudioSession.sharedInstance setActive:NO
                                   withOptions:AVAudioSessionSetActiveOptionNotifyOthersOnDeactivation
                                         error:nil];
    });
  });
}

/* the ending of a name, from which iOS knows the format */
static NSString *
get_ending (const guchar *data,
            gsize         size)
{
  if (size >= 12 && memcmp (data + 4, "ftyp", 4) == 0)
    return memcmp (data + 8, "qt  ", 4) == 0 ? @"mov" : memcmp (data + 8, "M4A ", 4) == 0 ? @"m4a" : @"mp4";
  if (size >= 12 && memcmp (data, "RIFF", 4) == 0 && memcmp (data + 8, "WAVE", 4) == 0)
    return @"wav";
  if (size >= 12 && memcmp (data, "FORM", 4) == 0)
    return @"aiff";
  if (size >= 4 && memcmp (data, "caff", 4) == 0)
    return @"caf";
  if (size >= 4 && memcmp (data, "fLaC", 4) == 0)
    return @"flac";
  if (size >= 3 && memcmp (data, "ID3", 3) == 0)
    return @"mp3";
  if (size >= 2 && data[0] == 0xff && (data[1] & 0xf6) == 0xf0)
    return @"aac";
  if (size >= 2 && data[0] == 0xff && (data[1] & 0xe0) == 0xe0)
    return @"mp3";
  return @"mp4";
}

@implementation GtkIOSPlayer

- (void)fail:(NSError *)error
{
  if (self.stream == NULL || gtk_media_stream_get_error (GTK_MEDIA_STREAM (self.stream)) != NULL)
    return;
  gtk_media_stream_error (GTK_MEDIA_STREAM (self.stream), G_IO_ERROR, G_IO_ERROR_NOT_SUPPORTED,
                          "%s", error != nil ? error.localizedDescription.UTF8String : "iOS cannot play this file");
}

/* another player for the same file, if it is one */
- (void)decode:(NSURL *)url error:(NSError *)error
{
  GtkIOSMediaFile *file = self.stream;
  GtkIOSDecoder *decoder;

  if (!url.fileURL || !GtkIOSDecoder.isAvailable)
    {
      [self fail:error];
      return;
    }
  decoder = [GtkIOSDecoder new];
  decoder.stream = file;
  decoder.cancellable = g_cancellable_new ();
  decoder.copied = self.copied;
  self.copied = nil;
  [self close];
  CFRelease (file->player);
  file->player = (void *) CFBridgingRetain (decoder);
  [decoder openURL:url];
}

- (void)openURL:(NSURL *)url
{
  AVURLAsset *asset = [AVURLAsset URLAssetWithURL:url options:nil];

  [asset loadValuesAsynchronouslyForKeys:@[@"tracks", @"duration", @"playable"] completionHandler:^{
    dispatch_async (dispatch_get_main_queue (), ^{ [self openAsset:asset]; });
  }];
}

- (void)openAsset:(AVURLAsset *)asset
{
  AVAssetTrack *track;
  NSError *error = nil;

  if (self.stream == NULL)
    return;
  if ([asset statusOfValueForKey:@"tracks" error:&error] != AVKeyValueStatusLoaded ||
      [asset statusOfValueForKey:@"playable" error:&error] != AVKeyValueStatusLoaded || !asset.playable)
    {
      [self decode:asset.URL error:error];
      return;
    }
  /* iOS would play a film without the pictures or the sound it does not know */
  for (AVAssetTrack *part in asset.tracks)
    if (([part.mediaType isEqualToString:AVMediaTypeVideo] || [part.mediaType isEqualToString:AVMediaTypeAudio]) &&
        !part.decodable && asset.URL.fileURL && GtkIOSDecoder.isAvailable)
      {
        [self decode:asset.URL error:nil];
        return;
      }

  self.item = [AVPlayerItem playerItemWithAsset:asset];
  track = [asset tracksWithMediaType:AVMediaTypeVideo].firstObject;
  if (track != nil)
    {
      CGSize natural = track.naturalSize;
      CGRect shown = CGRectApplyAffineTransform (CGRectMake (0, 0, natural.width, natural.height),
                                                 track.preferredTransform);
      double largest = MAX (shown.size.width, shown.size.height);
      double scale = largest > LARGEST_SIDE ? LARGEST_SIDE / largest : 1;

      self.stream->width = MAX (1, round (shown.size.width));
      self.stream->height = MAX (1, round (shown.size.height));
      self.output = [[AVPlayerItemVideoOutput alloc] initWithPixelBufferAttributes:@{
        (id) kCVPixelBufferPixelFormatTypeKey: @(kCVPixelFormatType_32BGRA),
        (id) kCVPixelBufferWidthKey: @(MAX (1, round (self.stream->width * scale))),
        (id) kCVPixelBufferHeightKey: @(MAX (1, round (self.stream->height * scale))) }];
      /* a film of a phone that was held upright is stored lying */
      if (!CGAffineTransformIsIdentity (track.preferredTransform))
        self.item.videoComposition = [AVVideoComposition videoCompositionWithPropertiesOfAsset:asset];
      [self.item addOutput:self.output];
    }

  self.player = [AVPlayer playerWithPlayerItem:self.item];
  self.player.actionAtItemEnd = AVPlayerActionAtItemEndPause;
  [self.item addObserver:self forKeyPath:@"status" options:NSKeyValueObservingOptionInitial context:NULL];
  [self.player addObserver:self forKeyPath:@"rate" options:0 context:NULL];
  self.watching = YES;
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector (ended:)
                                             name:AVPlayerItemDidPlayToEndTimeNotification object:self.item];
  [NSNotificationCenter.defaultCenter addObserver:self selector:@selector (stopped:)
                                             name:AVPlayerItemFailedToPlayToEndTimeNotification object:self.item];
  self.link = [CADisplayLink displayLinkWithTarget:self selector:@selector (tick:)];
  self.link.paused = YES;
  [self.link addToRunLoop:NSRunLoop.mainRunLoop forMode:NSRunLoopCommonModes];
}

- (void)observeValueForKeyPath:(NSString *)path ofObject:(id)object
                        change:(NSDictionary *)change context:(void *)context
{
  dispatch_async (dispatch_get_main_queue (), ^{
    if (self.stream == NULL)
      return;
    if ([path isEqualToString:@"status"])
      [self statusChanged];
    else
      [self rateChanged];
  });
}

- (void)statusChanged
{
  GtkMediaStream *stream = GTK_MEDIA_STREAM (self.stream);
  AVAsset *asset = self.item.asset;
  gint64 duration;

  if (self.item.status == AVPlayerItemStatusFailed)
    [self fail:self.item.error];
  if (self.item.status != AVPlayerItemStatusReadyToPlay || gtk_media_stream_is_prepared (stream))
    return;

  duration = CMTIME_IS_NUMERIC (self.item.duration) ? CMTimeGetSeconds (self.item.duration) * G_USEC_PER_SEC : 0;
  if (self.output != nil)
    gdk_paintable_invalidate_size (GDK_PAINTABLE (stream));
  gtk_media_stream_stream_prepared (stream, [asset tracksWithMediaType:AVMediaTypeAudio].count > 0,
                                    self.output != nil, duration > 0, duration);
  if (self.stream == NULL)
    return;
  [self updateSound];
  if (gtk_media_stream_get_playing (stream))
    [self play];
  else
    [self look];
}

- (void)pauseIfStopped
{
  GtkMediaStream *stream = GTK_MEDIA_STREAM (self.stream);

  if (self.stream != NULL && self.player.rate == 0 && self.seeks == 0 && gtk_media_stream_get_playing (stream))
    gtk_media_stream_pause (stream);
}

/* iOS stops the player for a call, and a film in the background */
- (void)rateChanged
{
  CMTime left = CMTimeSubtract (self.item.duration, self.item.currentTime);

  if (CMTIME_IS_NUMERIC (left) && CMTimeGetSeconds (left) < 0.5)
    /* most likely the end: the length of some sounds is only a guess, and
     * they end before it. The word of the end comes a little later */
    dispatch_after (dispatch_time (DISPATCH_TIME_NOW, NSEC_PER_SEC / 2), dispatch_get_main_queue (),
                    ^{ [self pauseIfStopped]; });
  else
    [self pauseIfStopped];
}

- (void)ended:(NSNotification *)notification
{
  dispatch_async (dispatch_get_main_queue (), ^{
    GtkMediaStream *stream = GTK_MEDIA_STREAM (self.stream);

    if (self.stream == NULL || gtk_media_stream_get_ended (stream))
      return;
    if (gtk_media_stream_get_loop (stream))
      {
        self.seeks++;
        [self.player seekToTime:kCMTimeZero toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero
              completionHandler:^(BOOL finished) {
          self.seeks--;
          if (self.stream != NULL && gtk_media_stream_get_playing (GTK_MEDIA_STREAM (self.stream)))
            [self.player play];
        }];
        return;
      }
    gtk_media_stream_update (stream, gtk_media_stream_get_duration (stream));
    gtk_media_stream_stream_ended (stream);
  });
}

- (void)stopped:(NSNotification *)notification
{
  dispatch_async (dispatch_get_main_queue (), ^{
    [self fail:notification.userInfo[AVPlayerItemFailedToPlayToEndTimeErrorKey]];
  });
}

/* PLAYING, as the stream only knows of it after it has asked to play */
- (void)updateHeard:(BOOL)playing
{
  GtkMediaStream *stream = GTK_MEDIA_STREAM (self.stream);
  BOOL sound = playing && self.stream != NULL && gtk_media_stream_has_audio (stream) &&
               !gtk_media_stream_get_muted (stream) && gtk_media_stream_get_volume (stream) > 0;
  NSValue *key = [NSValue valueWithNonretainedObject:self];

  if (heard == nil)
    heard = [NSMutableSet new];
  if (sound == [heard containsObject:key])
    return;
  if (sound)
    {
      [heard addObject:key];
      /* also with the silent switch on, as other players */
      if (!is_recording ())
        [AVAudioSession.sharedInstance setCategory:AVAudioSessionCategoryPlayback error:nil];
    }
  else
    {
      [heard removeObject:key];
      if (heard.count == 0)
        let_others_play ();
    }
}

- (void)updateSound
{
  GtkMediaStream *stream = GTK_MEDIA_STREAM (self.stream);
  double volume = gtk_media_stream_get_volume (stream);

  self.player.muted = gtk_media_stream_get_muted (stream);
  self.player.volume = volume * volume * volume; /* as the GStreamer backend */
  [self updateHeard:gtk_media_stream_get_playing (stream)];
}

- (void)prepareSound
{
  GtkMediaStream *stream = GTK_MEDIA_STREAM (self.stream);
  BOOL sound = gtk_media_stream_has_audio (stream) && !gtk_media_stream_get_muted (stream);

  /* a player without sound must not end the music of another app */
  if (!sound && heard.count == 0 && !is_recording ())
    [AVAudioSession.sharedInstance setCategory:AVAudioSessionCategoryAmbient error:nil];
  [self updateHeard:YES];
}

- (void)play
{
  GtkMediaStream *stream = GTK_MEDIA_STREAM (self.stream);

  [self prepareSound];
  if (gtk_media_stream_get_ended (stream))
    {
      self.seeks++;
      [self.player seekToTime:kCMTimeZero toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero
            completionHandler:^(BOOL finished) {
        self.seeks--;
        if (self.stream != NULL && gtk_media_stream_get_playing (GTK_MEDIA_STREAM (self.stream)))
          [self.player play];
      }];
    }
  else
    [self.player play];
  self.link.paused = NO;
}

- (void)pause
{
  [self.player pause];
  [self updateHeard:NO];
  [self look];
}

/* the picture at a place where the film stands still */
- (void)look
{
  if (self.output == nil)
    return;
  self.waiting = 60;
  self.link.paused = NO;
}

- (void)seek:(gint64)timestamp
{
  self.seeks++;
  /* while paused, it is only done when somebody asks for the picture */
  [self look];
  [self.player seekToTime:CMTimeMake (timestamp, G_USEC_PER_SEC)
          toleranceBefore:kCMTimeZero toleranceAfter:kCMTimeZero
        completionHandler:^(BOOL finished) {
    dispatch_async (dispatch_get_main_queue (), ^{
      GtkMediaStream *stream = GTK_MEDIA_STREAM (self.stream);

      self.seeks--;
      /* one that was overtaken by the next is not the end of it */
      if (self.stream == NULL || self.seeks > 0 || !gtk_media_stream_is_seeking (stream))
        return;
      if (finished)
        {
          gtk_media_stream_seek_success (stream);
          gtk_media_stream_update (stream, timestamp);
          [self look];
        }
      else
        gtk_media_stream_seek_failed (stream);
    });
  }];
}

- (void)tick:(CADisplayLink *)link
{
  GtkMediaStream *stream = GTK_MEDIA_STREAM (self.stream);
  BOOL playing;

  if (self.stream == NULL)
    return;

  /* the program may drop the stream when it hears of a change */
  g_object_ref (stream);
  playing = gtk_media_stream_get_playing (stream);
  if (self.output != nil && [self copyPicture:[self.output itemTimeForHostTime:link.targetTimestamp]])
    self.waiting = 0;
  if (playing && self.seeks == 0 && gtk_media_stream_is_prepared (stream))
    {
      gint64 now = MAX (0, CMTimeGetSeconds (self.item.currentTime) * G_USEC_PER_SEC);

      /* the slider and the clock need no more */
      if (ABS (now - gtk_media_stream_get_timestamp (stream)) >= G_USEC_PER_SEC / 10)
        gtk_media_stream_update (stream, now);
    }
  if (!playing && self.seeks == 0 && (self.waiting == 0 || --self.waiting == 0))
    self.link.paused = YES;
  g_object_unref (stream);
}

- (BOOL)copyPicture:(CMTime)time
{
  CVPixelBufferRef buffer;
  gsize stride, height;
  GBytes *bytes;

  if (![self.output hasNewPixelBufferForItemTime:time])
    return NO;
  buffer = [self.output copyPixelBufferForItemTime:time itemTimeForDisplay:NULL];
  if (buffer == NULL)
    return NO;

  CVPixelBufferLockBaseAddress (buffer, kCVPixelBufferLock_ReadOnly);
  stride = CVPixelBufferGetBytesPerRow (buffer);
  height = CVPixelBufferGetHeight (buffer);
  bytes = g_bytes_new (CVPixelBufferGetBaseAddress (buffer), stride * height);
  g_clear_object (&self.stream->texture);
  self.stream->texture = gdk_memory_texture_new (CVPixelBufferGetWidth (buffer), height,
                                                 GDK_MEMORY_B8G8R8X8, bytes, stride);
  g_bytes_unref (bytes);
  CVPixelBufferUnlockBaseAddress (buffer, kCVPixelBufferLock_ReadOnly);
  CVPixelBufferRelease (buffer);
  gdk_paintable_invalidate_contents (GDK_PAINTABLE (self.stream));
  return YES;
}

- (void)close
{
  [self.player pause];
  self.stream = NULL;
  [self updateHeard:NO];
  g_cancellable_cancel (self.cancellable);
  g_object_unref (self.cancellable);
  self.cancellable = NULL;
  [self.link invalidate];
  if (self.watching)
    {
      [self.item removeObserver:self forKeyPath:@"status"];
      [self.player removeObserver:self forKeyPath:@"rate"];
      [NSNotificationCenter.defaultCenter removeObserver:self];
    }
  if (self.copied != nil)
    [NSFileManager.defaultManager removeItemAtURL:self.copied error:nil];
}

@end

static void gtk_ios_media_file_paintable_init (GdkPaintableInterface *iface);

G_DEFINE_TYPE_WITH_CODE (GtkIOSMediaFile, gtk_ios_media_file, GTK_TYPE_MEDIA_FILE,
                         G_IMPLEMENT_INTERFACE (GDK_TYPE_PAINTABLE, gtk_ios_media_file_paintable_init)
                         g_io_extension_point_implement (GTK_MEDIA_FILE_EXTENSION_POINT_NAME,
                                                         g_define_type_id, "avfoundation", 10))

static GtkIOSPlayer *
get_player (gpointer self)
{
  return (__bridge GtkIOSPlayer *) ((GtkIOSMediaFile *) self)->player;
}

static void
gtk_ios_media_file_snapshot (GdkPaintable *paintable,
                             GdkSnapshot  *snapshot,
                             double        width,
                             double        height)
{
  GtkIOSMediaFile *self = GTK_IOS_MEDIA_FILE (paintable);

  if (self->texture != NULL)
    gtk_snapshot_append_texture (snapshot, self->texture, &GRAPHENE_RECT_INIT (0, 0, width, height));
}

static GdkPaintable *
gtk_ios_media_file_get_current_image (GdkPaintable *paintable)
{
  GtkIOSMediaFile *self = GTK_IOS_MEDIA_FILE (paintable);

  if (self->texture != NULL)
    return GDK_PAINTABLE (g_object_ref (self->texture));
  return gdk_paintable_new_empty (self->width, self->height);
}

static int
gtk_ios_media_file_get_intrinsic_width (GdkPaintable *paintable)
{
  return GTK_IOS_MEDIA_FILE (paintable)->width;
}

static int
gtk_ios_media_file_get_intrinsic_height (GdkPaintable *paintable)
{
  return GTK_IOS_MEDIA_FILE (paintable)->height;
}

static void
gtk_ios_media_file_paintable_init (GdkPaintableInterface *iface)
{
  iface->snapshot = gtk_ios_media_file_snapshot;
  iface->get_current_image = gtk_ios_media_file_get_current_image;
  iface->get_intrinsic_width = gtk_ios_media_file_get_intrinsic_width;
  iface->get_intrinsic_height = gtk_ios_media_file_get_intrinsic_height;
}

/* The player reads only files and the network, so any other stream is copied
 * into a file first. */
static void
copy_stream (GTask        *task,
             gpointer      source,
             gpointer      stream,
             GCancellable *cancellable)
{
  guchar start[12];
  gsize size;
  GError *error = NULL;
  NSString *name;
  GFile *file;
  GFileOutputStream *out;

  if (!g_input_stream_read_all (stream, start, sizeof start, &size, cancellable, &error))
    {
      g_task_return_error (task, error);
      return;
    }
  name = [NSUUID.UUID.UUIDString stringByAppendingPathExtension:get_ending (start, size)];
  name = [NSTemporaryDirectory () stringByAppendingPathComponent:name];
  file = g_file_new_for_path (name.fileSystemRepresentation);
  out = g_file_create (file, G_FILE_CREATE_PRIVATE, cancellable, &error);
  if (out != NULL &&
      g_output_stream_write_all (G_OUTPUT_STREAM (out), start, size, NULL, cancellable, &error) &&
      g_output_stream_splice (G_OUTPUT_STREAM (out), stream, G_OUTPUT_STREAM_SPLICE_CLOSE_TARGET,
                              cancellable, &error) >= 0)
    g_task_return_pointer (task, g_strdup (name.fileSystemRepresentation), g_free);
  else
    {
      g_file_delete (file, NULL, NULL);
      g_task_return_error (task, error);
    }
  g_clear_object (&out);
  g_object_unref (file);
}

static void
on_copied (GObject      *object,
           GAsyncResult *result,
           gpointer      user_data)
{
  GtkIOSPlayer *player = (__bridge_transfer GtkIOSPlayer *) user_data;
  GError *error = NULL;
  char *path = g_task_propagate_pointer (G_TASK (result), &error);

  if (path != NULL)
    {
      NSURL *url = [NSURL fileURLWithPath:@(path)];

      if (player.stream != NULL)
        {
          player.copied = url;
          [player openURL:url];
        }
      else
        [NSFileManager.defaultManager removeItemAtURL:url error:nil];
      g_free (path);
    }
  else if (player.stream != NULL)
    gtk_media_stream_gerror (GTK_MEDIA_STREAM (player.stream), error);
  else
    g_error_free (error);
}

static void
gtk_ios_media_file_open (GtkMediaFile *media_file)
{
  GtkIOSMediaFile *self = GTK_IOS_MEDIA_FILE (media_file);
  GFile *file = gtk_media_file_get_file (media_file);
  GInputStream *stream = gtk_media_file_get_input_stream (media_file);
  GtkIOSPlayer *player = [GtkIOSPlayer new];
  char *path = file != NULL ? g_file_get_path (file) : NULL;
  char *uri = file != NULL ? g_file_get_uri (file) : NULL;

  player.stream = self;
  player.cancellable = g_cancellable_new ();
  self->player = (void *) CFBridgingRetain (player);

  if (path != NULL)
    [player openURL:[NSURL fileURLWithPath:@(path)]];
  else if (uri != NULL && (g_str_has_prefix (uri, "https:") || g_str_has_prefix (uri, "http:")))
    [player openURL:[NSURL URLWithString:@(uri)]];
  else
    {
      GError *error = NULL;

      stream = stream != NULL ? g_object_ref (stream) :
               file != NULL ? G_INPUT_STREAM (g_file_read (file, NULL, &error)) : NULL;
      if (stream != NULL)
        {
          GTask *task = g_task_new (NULL, player.cancellable, on_copied, (void *) CFBridgingRetain (player));

          g_task_set_task_data (task, stream, g_object_unref);
          g_task_run_in_thread (task, copy_stream);
          g_object_unref (task);
        }
      else if (error != NULL)
        gtk_media_stream_gerror (GTK_MEDIA_STREAM (self), error);
    }
  g_free (path);
  g_free (uri);
}

static void
gtk_ios_media_file_close (GtkMediaFile *media_file)
{
  GtkIOSMediaFile *self = GTK_IOS_MEDIA_FILE (media_file);

  if (self->player != NULL)
    {
      GtkIOSPlayer *player = CFBridgingRelease (self->player);

      self->player = NULL;
      [player close];
    }
  g_clear_object (&self->texture);
  self->width = self->height = 0;
}

static gboolean
gtk_ios_media_file_play (GtkMediaStream *stream)
{
  if (GTK_IOS_MEDIA_FILE (stream)->player == NULL)
    return FALSE;
  /* else it starts when it is prepared */
  if (gtk_media_stream_is_prepared (stream))
    [get_player (stream) play];
  return TRUE;
}

static void
gtk_ios_media_file_pause (GtkMediaStream *stream)
{
  [get_player (stream) pause];
}

static void
gtk_ios_media_file_seek (GtkMediaStream *stream,
                         gint64          timestamp)
{
  [get_player (stream) seek:timestamp];
}

static void
gtk_ios_media_file_update_audio (GtkMediaStream *stream,
                                 gboolean        muted,
                                 double          volume)
{
  if (GTK_IOS_MEDIA_FILE (stream)->player != NULL)
    [get_player (stream) updateSound];
}

static void
gtk_ios_media_file_dispose (GObject *object)
{
  gtk_ios_media_file_close (GTK_MEDIA_FILE (object));

  G_OBJECT_CLASS (gtk_ios_media_file_parent_class)->dispose (object);
}

static void
gtk_ios_media_file_class_init (GtkIOSMediaFileClass *klass)
{
  GtkMediaFileClass *file_class = GTK_MEDIA_FILE_CLASS (klass);
  GtkMediaStreamClass *stream_class = GTK_MEDIA_STREAM_CLASS (klass);

  G_OBJECT_CLASS (klass)->dispose = gtk_ios_media_file_dispose;
  file_class->open = gtk_ios_media_file_open;
  file_class->close = gtk_ios_media_file_close;
  stream_class->play = gtk_ios_media_file_play;
  stream_class->pause = gtk_ios_media_file_pause;
  stream_class->seek = gtk_ios_media_file_seek;
  stream_class->update_audio = gtk_ios_media_file_update_audio;
}

static void
gtk_ios_media_file_init (GtkIOSMediaFile *self)
{
}
