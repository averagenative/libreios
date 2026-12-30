/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* libreios-media.h - films and sounds that iOS cannot play
 *
 * iOS opens no Matroska, WebM or AVI, and Ogg only since lately. This library
 * plays them with FFmpeg, and with the phone's own decoder for H.264, HEVC and
 * AV1. Link "libreios-media" (pkg-config).
 *
 * A GTK program needs no more than that: GtkVideo and GtkMediaFile then play
 * these files too, and the program calls nothing of this header.
 *
 * Any other program gives a file and gets pictures; the sound plays by itself,
 * as the AVAudioSession of the app says. Call the functions on the main thread,
 * where the events come too. A place is in microseconds from the start.
 *
 * It reads only files. A film that somebody sent cannot make it open an address.
 */

#ifndef LIBREIOS_MEDIA_H
#define LIBREIOS_MEDIA_H

#include <glib.h>

G_BEGIN_DECLS

typedef struct _LibreiosMedia LibreiosMedia;

/**
 * LibreiosMediaEvents:
 * @prepared: the file is open, and can be played; @width and @height are those
 *   to show, @duration is 0 if it is not known
 * @picture: show this one now, until the next: @width by @height pixels of
 *   blue, green, red and an unused byte, at most 1920 on a side. Keep it with
 *   g_bytes_ref()
 * @moved: where it is, some times a second
 * @sought: the last libreios_media_seek() is done
 * @ended: it is at the end and stands still; libreios_media_play() starts again
 * @interrupted: iOS needs the sound, as for a call, the headphones were pulled
 *   out, or the app left the screen: it stands still
 * @failed: it cannot be played; nothing else comes after this
 *
 * What the program wants to hear of; any may be %NULL. An event may call any
 * function, also libreios_media_free().
 */
typedef struct {
	void (*prepared)(LibreiosMedia *media, gboolean has_sound, gboolean has_video,
		gint width, gint height, gint64 duration, gpointer user_data);
	void (*picture)(LibreiosMedia *media, GBytes *pixels, gint width, gint height, gsize stride, gpointer user_data);
	void (*moved)(LibreiosMedia *media, gint64 position, gpointer user_data);
	void (*sought)(LibreiosMedia *media, gint64 position, gpointer user_data);
	void (*ended)(LibreiosMedia *media, gpointer user_data);
	void (*interrupted)(LibreiosMedia *media, gpointer user_data);
	void (*failed)(LibreiosMedia *media, const gchar *message, gpointer user_data);
} LibreiosMediaEvents;

/**
 * libreios_media_new:
 * @path: a file; it can be deleted after @prepared
 * @events: what to call; it must stay, so make it static
 * @user_data: for @events
 *
 * Opens @path in the background. It stands still until libreios_media_play().
 *
 * Returns: free it with libreios_media_free()
 */
LibreiosMedia *libreios_media_new(const gchar *path, const LibreiosMediaEvents *events, gpointer user_data);

/**
 * libreios_media_play:
 * @media: a film or sound; it starts when it is prepared
 */
void libreios_media_play(LibreiosMedia *media);

void libreios_media_pause(LibreiosMedia *media);

/**
 * libreios_media_seek:
 * @media: a film or sound
 * @position: where to go, exactly
 *
 * It goes on playing if it did. Only the last of several is reported.
 */
void libreios_media_seek(LibreiosMedia *media, gint64 position);

/**
 * libreios_media_set_volume:
 * @media: a film or sound
 * @volume: 0 to 1, as a share of the loudness of the file
 */
void libreios_media_set_volume(LibreiosMedia *media, gdouble volume);

gint64 libreios_media_get_position(LibreiosMedia *media);

/**
 * libreios_media_free:
 * @media: (nullable): no event comes after this
 */
void libreios_media_free(LibreiosMedia *media);

G_END_DECLS

#endif /* LIBREIOS_MEDIA_H */
