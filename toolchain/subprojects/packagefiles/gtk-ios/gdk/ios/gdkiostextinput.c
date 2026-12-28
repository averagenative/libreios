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

#import <UIKit/UIKit.h>

#include "gdkkeysyms.h"

#include "gdkiosevents-private.h"
#include "gdkiosroot-private.h"
#include "gdkiostextinput-private.h"

/* The view that has the on-screen keyboard. It is empty: GTK draws the text,
 * and its input method gets what is typed. While no text widget has the
 * focus, the first responder is the GdkIOSView, which has no keyboard. */

@interface GdkIOSTextInput : UIView <UIKeyInput>
@property (nonatomic) GdkIOSTextTraits traits;
@property (nonatomic) GdkIOSTextFunc commit;
@property (nonatomic) gpointer client;
@end

static GdkIOSTextInput *text_input;

static void
press_key (guint keycode,
           guint keyval)
{
  _gdk_ios_events_deliver_key (GDK_KEY_PRESS, keycode, keyval, 0);
  _gdk_ios_events_deliver_key (GDK_KEY_RELEASE, keycode, keyval, 0);
}

@implementation GdkIOSTextInput

- (BOOL)canBecomeFirstResponder
{
  return YES;
}

- (BOOL)hasText
{
  return YES; /* or the delete key would not repeat */
}

- (void)insertText:(NSString *)text
{
  if ([text isEqualToString:@"\n"])
    press_key (UIKeyboardHIDUsageKeyboardReturnOrEnter, GDK_KEY_Return);
  else if ([text isEqualToString:@"\t"])
    press_key (UIKeyboardHIDUsageKeyboardTab, GDK_KEY_Tab);
  else if (self.commit != NULL)
    self.commit (text.UTF8String, self.client);
}

- (void)deleteBackward
{
  press_key (UIKeyboardHIDUsageKeyboardDeleteOrBackspace, GDK_KEY_BackSpace);
}

- (UIKeyboardType)keyboardType
{
  return (UIKeyboardType) self.traits.keyboard;
}

- (UITextAutocapitalizationType)autocapitalizationType
{
  return (UITextAutocapitalizationType) self.traits.capitals;
}

- (BOOL)isSecureTextEntry
{
  return self.traits.secret;
}

/* UIKit can correct nothing: it does not see the text */
- (UITextAutocorrectionType)autocorrectionType
{
  return UITextAutocorrectionTypeNo;
}

- (UITextSpellCheckingType)spellCheckingType
{
  return UITextSpellCheckingTypeNo;
}

@end

void
_gdk_ios_text_input_start (const GdkIOSTextTraits *traits,
                           GdkIOSTextFunc          commit,
                           gpointer                data)
{
  gboolean changed;

  if (text_input == nil)
    {
      text_input = [[GdkIOSTextInput alloc] initWithFrame:CGRectZero];
      [(__bridge UIView *) _gdk_ios_root_get_root_view () addSubview:text_input];
    }

  changed = memcmp (traits, &(GdkIOSTextTraits) { text_input.traits.keyboard,
                                                  text_input.traits.capitals,
                                                  text_input.traits.secret }, sizeof *traits) != 0;
  text_input.traits = *traits;
  text_input.commit = commit;
  text_input.client = data;
  if (!text_input.isFirstResponder)
    [text_input becomeFirstResponder];
  else if (changed)
    [text_input reloadInputViews];
}

/* When the focus goes from one text widget to the next, the next one starts
 * before the main loop is idle, and the keyboard stays. */
static gboolean
hide_when_unused (gpointer unused)
{
  if (text_input.client == NULL && text_input.isFirstResponder)
    [(__bridge UIView *) _gdk_ios_root_get_root_view () becomeFirstResponder];

  return G_SOURCE_REMOVE;
}

void
_gdk_ios_text_input_stop (gpointer data)
{
  if (text_input == nil || text_input.client != data)
    return;

  text_input.client = NULL;
  text_input.commit = NULL;
  g_idle_add (hide_when_unused, NULL);
}

gboolean
_gdk_ios_text_input_is_active (void)
{
  return text_input != nil && text_input.isFirstResponder;
}
