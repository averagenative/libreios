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

#include "libreios-media.h"

#include <dlfcn.h>

/* Plays what the player of iOS cannot, with libreios-media, if the program is
 * linked with it. GTK does not need it, so it looks for its functions. */

static struct
{
  __typeof__ (libreios_media_new) *new;
  __typeof__ (libreios_media_play) *play;
  __typeof__ (libreios_media_pause) *pause;
  __typeof__ (libreios_media_seek) *seek;
  __typeof__ (libreios_media_set_volume) *set_volume;
  __typeof__ (libreios_media_free) *free;
} library;

@implementation GtkIOSDecoder
{
  LibreiosMedia *media;
}

+ (BOOL)isAvailable
{
  static gsize looked = 0;

  if (g_once_init_enter (&looked))
    {
      library.play = dlsym (RTLD_SELF, "libreios_media_play");
      library.pause = dlsym (RTLD_SELF, "libreios_media_pause");
      library.seek = dlsym (RTLD_SELF, "libreios_media_seek");
      library.set_volume = dlsym (RTLD_SELF, "libreios_media_set_volume");
      library.free = dlsym (RTLD_SELF, "libreios_media_free");
      if (library.play && library.pause && library.seek && library.set_volume && library.free)
        library.new = dlsym (RTLD_SELF, "libreios_media_new");
      g_once_init_leave (&looked, 1);
    }
  return library.new != NULL;
}

/* The program may drop the stream when it hears of a change: each event holds
 * it while it is told */

static GtkIOSDecoder *
get_decoder (gpointer user_data)
{
  return (__bridge GtkIOSDecoder *) user_data;
}

static void
on_prepared (LibreiosMedia *media,
             gboolean       has_sound,
             gboolean       has_video,
             int            width,
             int            height,
             gint64         duration,
             gpointer       user_data)
{
  GtkIOSDecoder *self = get_decoder (user_data);
  GtkMediaStream *stream = g_object_ref (GTK_MEDIA_STREAM (self.stream));

  if (has_video)
    {
      self.stream->width = width;
      self.stream->height = height;
      gdk_paintable_invalidate_size (GDK_PAINTABLE (stream));
    }
  gtk_media_stream_stream_prepared (stream, has_sound, has_video, duration > 0, duration);
  if (self.stream != NULL)
    {
      [self updateSound];
      if (gtk_media_stream_get_playing (stream))
        [self play];
    }
  g_object_unref (stream);
}

static void
on_picture (LibreiosMedia *media,
            GBytes        *pixels,
            int            width,
            int            height,
            gsize          stride,
            gpointer       user_data)
{
  GtkIOSMediaFile *file = get_decoder (user_data).stream;

  g_clear_object (&file->texture);
  file->texture = gdk_memory_texture_new (width, height, GDK_MEMORY_B8G8R8X8, pixels, stride);
  gdk_paintable_invalidate_contents (GDK_PAINTABLE (file));
}

static void
on_moved (LibreiosMedia *media,
          gint64         position,
          gpointer       user_data)
{
  gtk_media_stream_update (GTK_MEDIA_STREAM (get_decoder (user_data).stream), position);
}

static void
on_sought (LibreiosMedia *media,
           gint64         position,
           gpointer       user_data)
{
  GtkMediaStream *stream = g_object_ref (GTK_MEDIA_STREAM (get_decoder (user_data).stream));

  if (gtk_media_stream_is_seeking (stream))
    gtk_media_stream_seek_success (stream);
  gtk_media_stream_update (stream, position);
  g_object_unref (stream);
}

static void
on_ended (LibreiosMedia *media,
          gpointer       user_data)
{
  GtkIOSDecoder *self = get_decoder (user_data);
  GtkMediaStream *stream = g_object_ref (GTK_MEDIA_STREAM (self.stream));

  if (gtk_media_stream_get_loop (stream))
    library.play (media);
  else
    {
      gtk_media_stream_update (stream, gtk_media_stream_get_duration (stream));
      if (self.stream != NULL)
        gtk_media_stream_stream_ended (stream);
      if (self.stream != NULL)
        [self updateHeard:NO];
    }
  g_object_unref (stream);
}

static void
on_interrupted (LibreiosMedia *media,
                gpointer       user_data)
{
  gtk_media_stream_pause (GTK_MEDIA_STREAM (get_decoder (user_data).stream));
}

static void
on_failed (LibreiosMedia *media,
           const char    *message,
           gpointer       user_data)
{
  GtkIOSDecoder *self = get_decoder (user_data);

  [self updateHeard:NO];
  [self fail:nil];
}

- (void)openURL:(NSURL *)url
{
  static const LibreiosMediaEvents events = {
    .prepared = on_prepared, .picture = on_picture, .moved = on_moved, .sought = on_sought,
    .ended = on_ended, .interrupted = on_interrupted, .failed = on_failed
  };

  media = library.new (url.fileSystemRepresentation, &events, (__bridge void *) self);
}

- (void)play
{
  [self prepareSound];
  library.play (media);
}

- (void)pause
{
  library.pause (media);
  [self updateHeard:NO];
}

- (void)seek:(gint64)timestamp
{
  library.seek (media, timestamp);
}

- (void)updateSound
{
  GtkMediaStream *stream = GTK_MEDIA_STREAM (self.stream);
  double volume = gtk_media_stream_get_muted (stream) ? 0 : gtk_media_stream_get_volume (stream);

  library.set_volume (media, volume * volume * volume); /* as the GStreamer backend */
  [self updateHeard:gtk_media_stream_get_playing (stream)];
}

- (void)close
{
  library.free (media);
  media = NULL;
  [super close];
}

@end
