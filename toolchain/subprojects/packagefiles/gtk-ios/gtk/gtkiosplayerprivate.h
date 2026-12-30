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

#pragma once

#include "gtkiosmediafileprivate.h"

#include "gtkmediafileprivate.h"

#import <AVFoundation/AVFoundation.h>

/* A player of a GtkIOSMediaFile: GtkIOSPlayer is that of iOS, GtkIOSDecoder the
 * one for all that iOS cannot play, in a program with libreios-media. Both are
 * used on the main thread only. */

struct _GtkIOSMediaFile
{
  GtkMediaFile parent_instance;

  gpointer player; /* a GtkIOSPlayer, retained; NULL when closed */
  GdkTexture *texture;
  int width, height;
};

@interface GtkIOSPlayer : NSObject
@property (nonatomic) GtkIOSMediaFile *stream; /* NULL when closed */
@property (nonatomic) NSURL *copied;           /* a file to delete */
@property (nonatomic) GCancellable *cancellable;
- (void)openURL:(NSURL *)url;
- (void)play;
- (void)pause;
- (void)seek:(gint64)timestamp;
- (void)updateSound;
- (void)close;
/* for the players themselves */
- (void)fail:(NSError *)error;
- (void)prepareSound;
- (void)updateHeard:(BOOL)playing;
@end

@interface GtkIOSDecoder : GtkIOSPlayer
+ (BOOL)isAvailable;
@end
