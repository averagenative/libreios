/*
 * Copyright (c) 2026 The GTK Team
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
 * fde28f5b) by taozuhong. Changed by the LibreiOS project in 2026.
 *
 * SPDX-License-Identifier: LGPL-2.1-or-later
 */

#include "config.h"

#import <UIKit/UIKit.h>

#include <math.h>

#include "gdkiosdisplay-private.h"
#include "gdkiosevents-private.h"
#include "gdkioskeysyms-private.h"
#include "gdkiosroot-private.h"
#include "gdkiostextinput-private.h"
#include "gdkiosview-private.h"

/* Input of the view that fills the window: each finger is a touch sequence;
 * a mouse or trackpad is a pointer; a hardware keyboard gives keys. */

/* UIKit makes text of KEY for the text input, with the layout and the dead
 * keys of the keyboard. All others, and shortcuts, are for GTK. */
static BOOL
is_typing (UIKey *key)
{
  unichar c = key.characters.length > 0 ? [key.characters characterAtIndex:0] : 0;

  if (!_gdk_ios_text_input_is_active () ||
      (key.modifierFlags & (UIKeyModifierControl | UIKeyModifierCommand)) != 0)
    return NO;
  /* a dead key has no character yet; function keys have a long name */
  return key.characters.length == 0 ? key.keyCode < UIKeyboardHIDUsageKeyboardCapsLock
                                    : key.characters.length < 3 && c >= ' ' && c != 0x7f &&
                                      !(c >= 0xf700 && c <= 0xf8ff);
}

/* as on macOS */
#define KEY_REPEAT_DELAY 0.5
#define KEY_REPEAT_INTERVAL 0.05

@interface GdkIOSView ()
@property (nonatomic, strong) NSTimer *repeatTimer;
@property (nonatomic, strong) UIKey *repeatKey;
@end

@implementation GdkIOSView

- (instancetype)initWithFrame:(CGRect)frame
{
  self = [super initWithFrame:frame];
  if (self != nil)
    {
      self.multipleTouchEnabled = YES;
      self.backgroundColor = [UIColor clearColor];

      UIHoverGestureRecognizer *hover =
          [[UIHoverGestureRecognizer alloc] initWithTarget:self
                                                    action:@selector (onHover:)];
      [self addGestureRecognizer:hover];

      UIPanGestureRecognizer *scroll =
          [[UIPanGestureRecognizer alloc] initWithTarget:self
                                                  action:@selector (onScroll:)];
      scroll.allowedScrollTypesMask = UIScrollTypeMaskAll;
      scroll.allowedTouchTypes = @[]; /* scroll-typed input only */
      scroll.maximumNumberOfTouches = 0;
      [self addGestureRecognizer:scroll];
    }

  return self;
}

- (BOOL)canBecomeFirstResponder
{
  return YES;
}

- (void)layoutSubviews
{
  [super layoutSubviews];
  _gdk_ios_display_bounds_changed ();
}

- (void)onHover:(UIHoverGestureRecognizer *)recognizer
{
  CGPoint p = [recognizer locationInView:self];

  _gdk_ios_events_deliver_motion (p.x + self.offset, p.y);
}

- (void)onScroll:(UIPanGestureRecognizer *)recognizer
{
  CGPoint translation = [recognizer translationInView:self];
  gboolean is_stop = (recognizer.state == UIGestureRecognizerStateEnded ||
                      recognizer.state == UIGestureRecognizerStateCancelled);

  [recognizer setTranslation:CGPointZero inView:self];
  /* GDK scroll deltas: positive = content moves up/left. */
  _gdk_ios_events_deliver_scroll (-translation.x, -translation.y,
                                  is_stop, FALSE);
}

- (void)deliver:(NSSet<UITouch *> *)touches
          event:(UIEvent *)event
          touch:(GdkEventType)touch_type
        pointer:(GdkEventType)pointer_type
{
  for (UITouch *touch in touches)
    {
      CGPoint p = [touch locationInView:self];

      p.x += self.offset;

      if (touch.type != UITouchTypeIndirectPointer)
        _gdk_ios_events_deliver_touch (touch_type, (__bridge gpointer) touch,
                                       touch.timestamp, p.x, p.y);
      else if (pointer_type == GDK_MOTION_NOTIFY)
        _gdk_ios_events_deliver_motion (p.x, p.y);
      else
        {
          /* the mask is empty again when the button comes up */
          if (pointer_type == GDK_BUTTON_PRESS)
            self.button = (event.buttonMask & UIEventButtonMaskSecondary) ? 3 : 1;
          _gdk_ios_events_deliver_button (pointer_type, self.button, p.x, p.y);
        }
    }
}

- (void)touchesBegan:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
  _gdk_ios_root_activate ((__bridge gpointer) self);
  [self deliver:touches event:event touch:GDK_TOUCH_BEGIN pointer:GDK_BUTTON_PRESS];
}

- (void)touchesMoved:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
  UITouch *touch = touches.anyObject;

  /* The view ends where the keyboard begins. A finger that comes from above
   * and goes on over the keyboard takes it away, as in other apps. */
  if (event.allTouches.count == 1 && touch.type == UITouchTypeDirect && _gdk_ios_text_input_is_active () &&
      [touch locationInView:self].y > CGRectGetMaxY (self.bounds) + 12)
    _gdk_ios_text_input_hide_keyboard ();
  [self deliver:touches event:event touch:GDK_TOUCH_UPDATE pointer:GDK_MOTION_NOTIFY];
}

- (void)touchesEnded:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
  [self deliver:touches event:event touch:GDK_TOUCH_END pointer:GDK_BUTTON_RELEASE];
}

- (void)touchesCancelled:(NSSet<UITouch *> *)touches withEvent:(UIEvent *)event
{
  [self deliver:touches event:event touch:GDK_TOUCH_CANCEL pointer:GDK_BUTTON_RELEASE];
}

/* UIKit tells of a held key once; it repeats only the ones that make text */
- (void)repeatKey:(UIKey *)key after:(NSTimeInterval)delay
{
  __weak GdkIOSView *weak = self;

  [self.repeatTimer invalidate];
  self.repeatKey = key;
  self.repeatTimer = [NSTimer timerWithTimeInterval:delay
                                            repeats:NO
                                              block:^(NSTimer *timer) {
    GdkIOSView *me = weak;

    if (me == nil || me.repeatKey != key)
      return;
    [me deliverKey:key type:GDK_KEY_PRESS];
    /* the program may have closed the window, or run a dialog */
    if (me.repeatKey == key)
      [me repeatKey:key after:KEY_REPEAT_INTERVAL];
  }];
  [NSRunLoop.mainRunLoop addTimer:self.repeatTimer forMode:NSRunLoopCommonModes];
}

- (void)stopRepeat
{
  [self.repeatTimer invalidate];
  self.repeatTimer = nil;
  self.repeatKey = nil;
}

- (void)deliverKey:(UIKey *)key type:(GdkEventType)type
{
  GdkModifierType state = _gdk_ios_keysyms_get_modifiers (key.modifierFlags);

  _gdk_ios_events_set_modifiers (state);
  _gdk_ios_events_deliver_key (type, (guint) key.keyCode,
                               _gdk_ios_keysyms_get_keyval (key), state);
}

- (void)pressesBegan:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event
{
  BOOL handled = NO;

  _gdk_ios_root_activate ((__bridge gpointer) self);

  for (UIPress *press in presses)
    {
      UIKey *key = press.key;

      if (key == nil || is_typing (key))
        continue;

      handled = YES;
      [self stopRepeat];
      if (!_gdk_ios_keysyms_is_modifier (key))
        [self repeatKey:key after:KEY_REPEAT_DELAY];
      [self deliverKey:key type:GDK_KEY_PRESS];
    }

  if (!handled)
    [super pressesBegan:presses withEvent:event];
}

- (void)pressesEnded:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event
{
  BOOL handled = NO;

  [self stopRepeat];
  for (UIPress *press in presses)
    {
      if (press.key != nil && !is_typing (press.key))
        {
          [self deliverKey:press.key type:GDK_KEY_RELEASE];
          handled = YES;
        }
    }

  if (!handled)
    [super pressesEnded:presses withEvent:event];
}

/* The app went to the background, for example */
- (void)pressesCancelled:(NSSet<UIPress *> *)presses withEvent:(UIPressesEvent *)event
{
  [self pressesEnded:presses withEvent:event];
}

@end
