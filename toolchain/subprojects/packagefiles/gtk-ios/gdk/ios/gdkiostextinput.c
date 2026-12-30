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

#ifdef HAVE_ACCESSKIT
#include <accesskit.h>
#endif

#include "gdkkeysyms.h"

#include "gdkiosevents-private.h"
#include "gdkiosroot-private.h"
#include "gdkiossurface-private.h"
#include "gdkiostextinput-private.h"

/* The view that has the on-screen keyboard. It is empty: GTK draws the text,
 * and its input method gets what is typed. While no text widget has the
 * focus, the first responder is the GdkIOSView, which has no keyboard.
 *
 * UIKit corrects, suggests and composes by reading and replacing text. There
 * is no copy of the text here: each question is answered from the widget, so
 * that the two cannot differ. Only the text that is being composed is kept
 * here, as it is not yet in the widget; UIKit sees it at the cursor.
 *
 * Positions are UTF-16 units, counted from GdkIOSText.base. */

#ifdef HAVE_ACCESSKIT

/* VoiceOver asks for the text through AccessKit, which knows its own kind of
 * positions only. */

static UITextPosition *
make_position (NSInteger offset)
{
  return (__bridge_transfer UITextPosition *) accesskit_ios_text_position_new ((size_t) MAX (offset, 0));
}

static UITextRange *
make_range (NSInteger a,
            NSInteger b)
{
  return (__bridge_transfer UITextRange *) accesskit_ios_text_range_new ((size_t) MAX (MIN (a, b), 0),
                                                                         (size_t) MAX (MAX (a, b), 0));
}

static NSInteger
offset_of (UITextPosition *position)
{
  size_t offset = 0;

  accesskit_ios_text_position_index ((__bridge void *) position, &offset);
  return (NSInteger) offset;
}

#else

@interface GdkIOSTextPosition : UITextPosition
@property (nonatomic) NSInteger offset;
@end

@implementation GdkIOSTextPosition

- (BOOL)isEqual:(id)other
{
  return [other isKindOfClass:[GdkIOSTextPosition class]] &&
         ((GdkIOSTextPosition *) other).offset == self.offset;
}

- (NSUInteger)hash
{
  return (NSUInteger) self.offset;
}

@end

@interface GdkIOSTextRange : UITextRange
@property (nonatomic) NSInteger from;
@property (nonatomic) NSInteger to;
@end

static UITextPosition *
make_position (NSInteger offset)
{
  GdkIOSTextPosition *position = [GdkIOSTextPosition new];

  position.offset = offset;
  return position;
}

static UITextRange *
make_range (NSInteger a,
            NSInteger b)
{
  GdkIOSTextRange *range = [GdkIOSTextRange new];

  range.from = MIN (a, b);
  range.to = MAX (a, b);
  return range;
}

@implementation GdkIOSTextRange

- (UITextPosition *)start
{
  return make_position (self.from);
}

- (UITextPosition *)end
{
  return make_position (self.to);
}

- (BOOL)isEmpty
{
  return self.from == self.to;
}

- (BOOL)isEqual:(id)other
{
  return [other isKindOfClass:[GdkIOSTextRange class]] &&
         ((GdkIOSTextRange *) other).from == self.from &&
         ((GdkIOSTextRange *) other).to == self.to;
}

- (NSUInteger)hash
{
  return (NSUInteger) (self.from * 31 + self.to);
}

@end

static NSInteger
offset_of (UITextPosition *position)
{
  return ((GdkIOSTextPosition *) position).offset;
}

#endif

/* What UIKit sees: the text of the widget with the composed text in it. */
@interface GdkIOSDocument : NSObject
@property (nonatomic) NSString *text;
@property (nonatomic) NSInteger base;
@property (nonatomic) NSInteger cursor; /* these are offsets into text */
@property (nonatomic) NSInteger anchor;
@property (nonatomic) NSInteger marked;
@property (nonatomic) NSInteger marked_length;
@end

@implementation GdkIOSDocument
@end

static NSInteger
units (NSString *text,
       int       characters)
{
  NSInteger i = 0;

  for (; characters > 0 && i < (NSInteger) text.length; characters--)
    i += (i + 1 < (NSInteger) text.length &&
          CFStringIsSurrogateHighCharacter ([text characterAtIndex:i]) &&
          CFStringIsSurrogateLowCharacter ([text characterAtIndex:i + 1])) ? 2 : 1;
  return i;
}

static int
characters (NSString *text,
            NSInteger end)
{
  int n = 0;

  for (NSInteger i = 0; i < end; i++)
    n += !(i > 0 && CFStringIsSurrogateLowCharacter ([text characterAtIndex:i]) &&
           CFStringIsSurrogateHighCharacter ([text characterAtIndex:i - 1]));
  return n;
}

@interface GdkIOSTextInput : UIView <UITextInput, UIEditMenuInteractionDelegate>
@property (nonatomic) UIEditMenuInteraction *menu;
@property (nonatomic) NSDictionary<NSString *, NSString *> *menu_items; /* labels by action; nil for no menu */
@property (nonatomic) NSArray<NSString *> *menu_order;
@property (nonatomic) CGRect menu_area;
@property (nonatomic) GdkIOSMenuCallback menu_callback;
@property (nonatomic) gpointer menu_owner;
@property (nonatomic) CFTimeInterval menu_closed;
@property (nonatomic) int menu_serial;
@property (nonatomic) GdkIOSTextTraits traits;
@property (nonatomic) const GdkIOSTextClient *client;
@property (nonatomic) gpointer client_data;
@property (nonatomic) NSString *composed; /* nil for none */
@property (nonatomic) NSRange composed_selection;
@property (nonatomic) int working;        /* the change comes from UIKit */
@property (nonatomic) BOOL telling;       /* UIKit is hearing of a change */
@property (nonatomic) guint check;
@property (nonatomic) GdkIOSDocument *seen; /* what UIKit knows */
@property (nonatomic) gpointer adapter;   /* of AccessKit, for the window of the text; NULL for none */
@end

static GdkIOSTextInput *text_input;

static void
press_key (guint keycode,
           guint keyval)
{
  _gdk_ios_events_deliver_key (GDK_KEY_PRESS, keycode, keyval, 0);
  _gdk_ios_events_deliver_key (GDK_KEY_RELEASE, keycode, keyval, 0);
}

/* pastes into the text that has the focus */
static void (*paste_func) (void);

@implementation GdkIOSTextInput

@synthesize inputDelegate = _inputDelegate;
@synthesize tokenizer = _tokenizer;
@synthesize markedTextStyle = _markedTextStyle;

- (BOOL)canBecomeFirstResponder
{
  return YES;
}

/* nil if the widget does not tell its text, as a terminal */
- (GdkIOSDocument *)document
{
  GdkIOSText text = { NULL, 0, 0, 0 };
  GdkIOSDocument *document;
  NSString *string;

  if (self.client == NULL || !self.client->get_text (self.client_data, &text))
    return nil;

  string = [NSString stringWithUTF8String:text.text ? text.text : ""];
  g_free (text.text);
  if (string == nil)
    return nil;

  document = [GdkIOSDocument new];
  document.base = text.base;
  document.cursor = units (string, text.cursor);
  document.anchor = units (string, text.anchor);
  document.marked = document.cursor;
  if (self.composed != nil)
    {
      NSInteger start = MIN (document.cursor, document.anchor);
      NSInteger end = MAX (document.cursor, document.anchor);

      string = [string stringByReplacingCharactersInRange:NSMakeRange (start, end - start)
                                               withString:self.composed];
      document.marked = start;
      document.marked_length = self.composed.length;
      document.anchor = start + self.composed_selection.location;
      document.cursor = document.anchor + self.composed_selection.length;
    }
  document.text = string;
  return document;
}

- (NSInteger)clamp:(UITextPosition *)position in:(GdkIOSDocument *)document
{
  return CLAMP (offset_of (position) - document.base, 0, (NSInteger) document.text.length);
}

/* a position in DOCUMENT as characters of the widget's text */
- (int)characterAt:(NSInteger)offset in:(GdkIOSDocument *)document
{
  int n = characters (document.text, MIN (offset, document.marked));

  if (offset > document.marked + document.marked_length)
    n += characters (document.text, offset) -
         characters (document.text, document.marked + document.marked_length);
  return n;
}

- (void)begin
{
  self.working++;
}

- (void)end
{
  self.working--;
  if (self.working == 0)
    self.seen = [self document];
}

- (void)showComposed:(NSString *)text selected:(NSRange)selection
{
  self.composed = text.length > 0 ? text : nil;
  self.composed_selection = selection;
  if (self.client != NULL)
    self.client->compose (self.client_data, text.length > 0 ? text.UTF8String : "",
                          characters (text ?: @"", NSMaxRange (selection)));
}

- (void)commit:(NSString *)text
{
  if (self.client != NULL && text.length > 0)
    self.client->commit (self.client_data, text.UTF8String);
}

/* UIKeyInput */

- (BOOL)hasText
{
  return YES; /* or the delete key would not repeat */
}

- (void)insertText:(NSString *)text
{
  if (self.telling)
    return;
  [self begin];
  if (self.composed != nil)
    {
      NSString *composed = self.composed;

      [self showComposed:nil selected:NSMakeRange (0, 0)];
      if ([text isEqualToString:@"\n"])
        text = composed; /* Return accepts the text and does nothing else */
    }
  if ([text isEqualToString:@"\n"])
    press_key (UIKeyboardHIDUsageKeyboardReturnOrEnter, GDK_KEY_Return);
  else if ([text isEqualToString:@"\t"])
    press_key (UIKeyboardHIDUsageKeyboardTab, GDK_KEY_Tab);
  else
    [self commit:text];
  [self end];
}

- (void)deleteBackward
{
  GdkIOSDocument *document = [self document];

  if (self.telling)
    return;
  [self begin];
  if (self.composed != nil)
    {
      NSRange last = [self.composed rangeOfComposedCharacterSequenceAtIndex:self.composed.length - 1];

      [self showComposed:[self.composed substringToIndex:last.location]
                selected:NSMakeRange (last.location, 0)];
    }
  else if (document == nil || self.traits.secret || (document.cursor == document.anchor && document.cursor == 0))
    /* a program may do something of its own at the start of a text */
    press_key (UIKeyboardHIDUsageKeyboardDeleteOrBackspace, GDK_KEY_BackSpace);
  else
    {
      NSInteger start = MIN (document.cursor, document.anchor);
      NSInteger end = MAX (document.cursor, document.anchor);

      /* at once, not with a key event: UIKit reads the text right after */
      if (start == end)
        start = [document.text rangeOfComposedCharacterSequenceAtIndex:start - 1].location;
      [self remove:start to:end in:document];
    }
  [self end];
}

- (void)remove:(NSInteger)start to:(NSInteger)end in:(GdkIOSDocument *)document
{
  int cursor = [self characterAt:document.cursor in:document];
  int from = [self characterAt:start in:document];
  int to = [self characterAt:end in:document];

  if (to > from)
    self.client->remove (self.client_data, from - cursor, to - from);
}

/* VoiceOver */

- (UIView *)hitTest:(CGPoint)point withEvent:(UIEvent *)event
{
  return nil; /* touches are for GTK */
}

- (NSString *)accessibilityValue
{
  NSString *text = [self document].text;

  return self.traits.secret ? [@"" stringByPaddingToLength:text.length withString:@"\u2022" startingAtIndex:0] : text;
}

#ifdef HAVE_ACCESSKIT
/* to the element of the text widget, which has the name and the place */
- (void)accessibilityElementDidBecomeFocused
{
  accesskit_ios_queued_events *events = NULL;

  [super accessibilityElementDidBecomeFocused];
  if (self.adapter != NULL && [self accessibilityElementIsFocused])
    events = accesskit_ios_subclassing_adapter_redirect_accessibility_focus (self.adapter);
  if (events != NULL)
    accesskit_ios_queued_events_raise (events);
}
#endif

/* Reading and replacing */

- (NSString *)textInRange:(UITextRange *)range
{
  GdkIOSDocument *document = [self document];
  NSInteger start, end;

  if (document == nil || range == nil)
    return @"";
  start = [self clamp:range.start in:document];
  end = [self clamp:range.end in:document];
  return [document.text substringWithRange:NSMakeRange (start, MAX (end - start, 0))];
}

- (void)replaceRange:(UITextRange *)range withText:(NSString *)text
{
  GdkIOSDocument *document;
  NSInteger start, end, cursor, anchor, low, high;

  if (self.telling)
    return;
  [self begin];
  document = [self document];
  if (document != nil && self.composed != nil)
    {
      start = [self clamp:range.start in:document];
      end = [self clamp:range.end in:document];
      if (start >= document.marked && end <= document.marked + document.marked_length)
        {
          NSString *composed = [self.composed stringByReplacingCharactersInRange:NSMakeRange (start - document.marked, end - start)
                                                                      withString:text];

          [self showComposed:nil selected:NSMakeRange (0, 0)];
          [self commit:composed];
          [self end];
          return;
        }
      /* the same positions, now that the composed text is in the widget */
      [self unmarkText];
      document = [self document];
    }
  if (document == nil)
    {
      [self commit:text];
      [self end];
      return;
    }

  start = [self clamp:range.start in:document];
  end = [self clamp:range.end in:document];
  cursor = document.cursor;
  anchor = document.anchor;
  low = MIN (start, MIN (cursor, anchor));
  high = MAX (end, MAX (cursor, anchor));
  if (cursor != anchor && low == start && high == end &&
      MIN (cursor, anchor) == start && MAX (cursor, anchor) == end && text.length > 0)
    [self commit:text]; /* replaces the selection */
  else if (self.traits.secret || (low == start && high == end))
    {
      [self remove:start to:end in:document];
      [self commit:text];
    }
  else
    {
      /* GTK only inserts at the cursor: replace all that is between */
      NSString *before = [document.text substringWithRange:NSMakeRange (low, start - low)];
      NSString *after = [document.text substringWithRange:NSMakeRange (end, high - end)];
      NSInteger place = cursor >= end ? cursor - (end - start) + (NSInteger) text.length
                                      : MIN (cursor, start + (NSInteger) text.length);

      [self remove:low to:high in:document];
      [self commit:[NSString stringWithFormat:@"%@%@%@", before, text, after]];
      document = [self document];
      if (document != nil && document.cursor != place && place <= (NSInteger) document.text.length)
        self.client->select (self.client_data, characters (document.text, place),
                             characters (document.text, place));
    }
  [self end];
}

- (UITextRange *)selectedTextRange
{
  GdkIOSDocument *document = [self document];

  return document == nil ? nil : make_range (document.base + document.cursor, document.base + document.anchor);
}

- (void)setSelectedTextRange:(UITextRange *)range
{
  GdkIOSDocument *document = [self document];
  NSInteger start, end;

  if (document == nil || range == nil || self.telling)
    return;
  start = [self clamp:range.start in:document];
  end = [self clamp:range.end in:document];
  if (start == MIN (document.cursor, document.anchor) && end == MAX (document.cursor, document.anchor))
    return;

  [self begin];
  if (self.composed != nil && start >= document.marked && end <= document.marked + document.marked_length)
    [self showComposed:self.composed selected:NSMakeRange (start - document.marked, end - start)];
  else
    {
      [self unmarkText];
      document = [self document];
      if (document != nil)
        self.client->select (self.client_data, characters (document.text, end),
                             characters (document.text, start));
    }
  [self end];
}

/* Composing */

- (UITextRange *)markedTextRange
{
  GdkIOSDocument *document = self.composed != nil ? [self document] : nil;

  return document == nil ? nil : make_range (document.base + document.marked,
                                             document.base + document.marked + document.marked_length);
}

- (void)setMarkedText:(NSString *)text selectedRange:(NSRange)selection
{
  if (self.telling)
    return;
  [self begin];
  if (selection.location == NSNotFound || NSMaxRange (selection) > text.length)
    selection = NSMakeRange (text.length, 0);
  if (text.length > 0 || self.composed != nil)
    [self showComposed:text selected:selection];
  [self end];
}

- (void)unmarkText
{
  NSString *composed = self.composed;

  if (composed == nil)
    return;
  [self begin];
  [self showComposed:nil selected:NSMakeRange (0, 0)];
  [self commit:composed];
  [self end];
}

/* Positions */

- (UITextPosition *)beginningOfDocument
{
  return make_position ([self document].base);
}

- (UITextPosition *)endOfDocument
{
  GdkIOSDocument *document = [self document];

  return make_position (document.base + (NSInteger) document.text.length);
}

- (UITextRange *)textRangeFromPosition:(UITextPosition *)from toPosition:(UITextPosition *)to
{
  return make_range (offset_of (from), offset_of (to));
}

- (UITextPosition *)positionFromPosition:(UITextPosition *)position offset:(NSInteger)offset
{
  GdkIOSDocument *document = [self document];
  NSInteger place = offset_of (position) + offset;

  if (document == nil || place < document.base || place > document.base + (NSInteger) document.text.length)
    return nil;
  return make_position (place);
}

- (UITextPosition *)positionFromPosition:(UITextPosition *)position
                             inDirection:(UITextLayoutDirection)direction
                                  offset:(NSInteger)offset
{
  if (direction == UITextLayoutDirectionUp || direction == UITextLayoutDirectionDown)
    {
      CGRect caret = [self caretRectForPosition:position];
      CGFloat step = CGRectGetHeight (caret) * (CGFloat) offset;

      return [self closestPositionToPoint:CGPointMake (CGRectGetMidX (caret),
                                                       CGRectGetMidY (caret) +
                                                       (direction == UITextLayoutDirectionUp ? -step : step))];
    }
  return [self positionFromPosition:position
                             offset:direction == UITextLayoutDirectionLeft ? -offset : offset];
}

- (NSComparisonResult)comparePosition:(UITextPosition *)a toPosition:(UITextPosition *)b
{
  NSInteger x = offset_of (a), y = offset_of (b);

  return x < y ? NSOrderedAscending : x > y ? NSOrderedDescending : NSOrderedSame;
}

- (NSInteger)offsetFromPosition:(UITextPosition *)from toPosition:(UITextPosition *)to
{
  return offset_of (to) - offset_of (from);
}

- (UITextPosition *)positionWithinRange:(UITextRange *)range
                    farthestInDirection:(UITextLayoutDirection)direction
{
  return direction == UITextLayoutDirectionLeft || direction == UITextLayoutDirectionUp ? range.start : range.end;
}

- (UITextRange *)characterRangeByExtendingPosition:(UITextPosition *)position
                                       inDirection:(UITextLayoutDirection)direction
{
  NSInteger offset = offset_of (position);

  return direction == UITextLayoutDirectionLeft || direction == UITextLayoutDirectionUp
             ? make_range ([self document].base, offset)
             : make_range (offset, offset_of (self.endOfDocument));
}

- (NSWritingDirection)baseWritingDirectionForPosition:(UITextPosition *)position
                                          inDirection:(UITextStorageDirection)direction
{
  return NSWritingDirectionNatural;
}

- (void)setBaseWritingDirection:(NSWritingDirection)direction forRange:(UITextRange *)range
{
}

/* Places on the screen */

- (CGRect)caretAt:(NSInteger)offset in:(GdkIOSDocument *)document
{
  GdkRectangle caret = { 0, 0, 0, 0 };
  GdkSurface *surface = NULL;
  UIView *view;

  if (self.client != NULL && document != nil)
    surface = self.client->get_caret (self.client_data, [self characterAt:offset in:document], &caret);
  if (surface == NULL || !GDK_IS_IOS_SURFACE (surface))
    return CGRectZero;
  view = (__bridge UIView *) GDK_IOS_SURFACE (surface)->view;
  return [self convertRect:CGRectMake (caret.x, caret.y, MAX (caret.width, 2), caret.height) fromView:view];
}

- (CGRect)caretRectForPosition:(UITextPosition *)position
{
  GdkIOSDocument *document = [self document];

  return document == nil ? CGRectZero : [self caretAt:[self clamp:position in:document] in:document];
}

- (CGRect)firstRectForRange:(UITextRange *)range
{
  CGRect a = [self caretRectForPosition:range.start];
  CGRect b = [self caretRectForPosition:range.end];

  /* of more than one line, the first */
  return CGRectGetMinY (b) < CGRectGetMaxY (a) ? CGRectUnion (a, b) : a;
}

- (NSArray<UITextSelectionRect *> *)selectionRectsForRange:(UITextRange *)range
{
  return @[]; /* GTK draws the selection */
}

- (UITextPosition *)closestPositionToPoint:(CGPoint)point
{
  GdkIOSDocument *document = [self document];
  NSInteger best = document.cursor;
  CGFloat distance = CGFLOAT_MAX;

  for (NSInteger i = 0; i <= (NSInteger) document.text.length; i++)
    {
      CGRect caret;
      CGFloat dx, dy;

      if (i > 0 && i < (NSInteger) document.text.length &&
          [document.text rangeOfComposedCharacterSequenceAtIndex:i].location != (NSUInteger) i)
        continue;
      caret = [self caretAt:i in:document];
      dx = fabs (CGRectGetMidX (caret) - point.x);
      dy = MAX (MAX (CGRectGetMinY (caret) - point.y, point.y - CGRectGetMaxY (caret)), 0);
      if (dx + dy * 1000 < distance) /* the line first */
        {
          distance = dx + dy * 1000;
          best = i;
        }
    }
  return make_position (document.base + best);
}

- (UITextPosition *)closestPositionToPoint:(CGPoint)point withinRange:(UITextRange *)range
{
  NSInteger offset = offset_of ([self closestPositionToPoint:point]);

  return make_position (CLAMP (offset, offset_of (range.start), offset_of (range.end)));
}

- (UITextRange *)characterRangeAtPoint:(CGPoint)point
{
  NSInteger offset = offset_of ([self closestPositionToPoint:point]);

  return make_range (offset, MIN (offset + 1, offset_of (self.endOfDocument)));
}

- (id<UITextInputTokenizer>)tokenizer
{
  if (_tokenizer == nil)
    _tokenizer = [[UITextInputStringTokenizer alloc] initWithTextInput:self];
  return _tokenizer;
}

/* The kind of text */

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

- (UITextAutocorrectionType)autocorrectionType
{
  return self.traits.correct ? UITextAutocorrectionTypeDefault : UITextAutocorrectionTypeNo;
}

- (UITextSpellCheckingType)spellCheckingType
{
  return self.traits.correct ? UITextSpellCheckingTypeDefault : UITextSpellCheckingTypeNo;
}

/* a program gets the quotes and dashes that were typed */
- (UITextSmartQuotesType)smartQuotesType
{
  return UITextSmartQuotesTypeNo;
}

- (UITextSmartDashesType)smartDashesType
{
  return UITextSmartDashesTypeNo;
}

- (UITextSmartInsertDeleteType)smartInsertDeleteType
{
  return UITextSmartInsertDeleteTypeNo;
}

/* The menu. iOS asks the first responder for cut, copy and paste, and lets
 * a paste from there pass without a question. */

static NSString *
standard_action (SEL action)
{
  if (action == @selector (cut:))
    return @"clipboard.cut";
  if (action == @selector (copy:))
    return @"clipboard.copy";
  if (action == @selector (paste:))
    return @"clipboard.paste";
  if (action == @selector (selectAll:))
    return @"selection.select-all";
  return nil;
}

- (BOOL)canPerformAction:(SEL)action withSender:(id)sender
{
  NSString *name = standard_action (action);

  /* without a menu, the keys of a keyboard go to GTK */
  if (name != nil && self.menu_items != nil)
    return self.menu_items[name] != nil;
  /* the keyboard offers a photo that was just copied */
  if (action == @selector (paste:))
    return paste_func != NULL && self.client != NULL && ![sender isKindOfClass:[UIKeyCommand class]];
  if (name != nil)
    return NO;
  return [super canPerformAction:action withSender:sender];
}

- (void)activate:(NSString *)name
{
  if (self.menu_callback != NULL && self.menu_owner != NULL)
    self.menu_callback (self.menu_owner, name.UTF8String);
}

- (void)cut:(id)sender
{
  [self activate:@"clipboard.cut"];
}

- (void)copy:(id)sender
{
  [self activate:@"clipboard.copy"];
}

- (void)paste:(id)sender
{
  if (self.menu_items != nil)
    [self activate:@"clipboard.paste"];
  else if (paste_func != NULL)
    paste_func ();
}

- (BOOL)canPasteItemProviders:(NSArray<NSItemProvider *> *)providers
{
  return paste_func != NULL && self.client != NULL;
}

/* what they hold is on the clipboard too */
- (void)pasteItemProviders:(NSArray<NSItemProvider *> *)providers
{
  [self paste:nil];
}

- (void)selectAll:(id)sender
{
  [self activate:@"selection.select-all"];
}

- (UIMenu *)editMenuInteraction:(UIEditMenuInteraction *)interaction
           menuForConfiguration:(UIEditMenuConfiguration *)configuration
               suggestedActions:(NSArray<UIMenuElement *> *)suggested
{
  NSMutableArray<UIMenuElement *> *elements = [NSMutableArray new];
  NSArray *standard = @[@"clipboard.cut", @"clipboard.copy", @"clipboard.paste", @"selection.select-all"];

  if (self.isFirstResponder)
    [elements addObjectsFromArray:suggested];
  for (NSString *name in self.menu_order)
    {
      /* a text that cannot be edited has no keyboard, and iOS does not ask */
      if (self.isFirstResponder && [standard containsObject:name])
        continue;
      [elements addObject:[UIAction actionWithTitle:self.menu_items[name] image:nil identifier:nil
                                            handler:^(UIAction *action) { [self activate:name]; }]];
    }
  return [UIMenu menuWithChildren:elements];
}

- (CGRect)editMenuInteraction:(UIEditMenuInteraction *)interaction
   targetRectForConfiguration:(UIEditMenuConfiguration *)configuration
{
  return [self convertRect:self.menu_area fromView:(__bridge UIView *) _gdk_ios_root_get_root_view ()];
}

- (void)editMenuInteraction:(UIEditMenuInteraction *)interaction
willDismissMenuForConfiguration:(UIEditMenuConfiguration *)configuration
                   animator:(id<UIEditMenuInteractionAnimating>)animator
{
  int serial = self.menu_serial;

  self.menu_closed = CACurrentMediaTime ();
  /* the action that was chosen may come after this */
  [animator addCompletion:^{
    if (self.menu_serial == serial)
      self.menu_items = nil;
  }];
}

/* The widget changed: by a tap, a key or the program itself.
 *
 * UIKit wants to know before the change, and finishes the last word then. But
 * GTK has moved the selection already, and the word would replace what is
 * selected now. So UIKit can change nothing until it knows the new state. */
- (void)compare
{
  GdkIOSDocument *now = [self document], *seen = self.seen;
  BOOL text, selection;

  if (now == nil && seen == nil)
    return;
  text = now == nil || seen == nil || now.base != seen.base || ![now.text isEqualToString:seen.text];
  selection = text || now.cursor != seen.cursor || now.anchor != seen.anchor;
  self.telling = YES;
  if (text)
    [self.inputDelegate textWillChange:self];
  if (selection)
    [self.inputDelegate selectionWillChange:self];
  self.seen = now;
  if (selection)
    [self.inputDelegate selectionDidChange:self];
  if (text)
    [self.inputDelegate textDidChange:self];
  self.telling = NO;
}

@end

static gboolean
compare_when_idle (gpointer unused)
{
  text_input.check = 0;
  if (text_input.client != NULL)
    [text_input compare];

  return G_SOURCE_REMOVE;
}

void
_gdk_ios_text_input_changed (gpointer data)
{
  if (text_input != nil && text_input.client_data == data &&
      text_input.working == 0 && text_input.check == 0)
    text_input.check = g_idle_add (compare_when_idle, NULL);
}

void
_gdk_ios_text_input_finish (gpointer data)
{
  if (text_input != nil && text_input.client_data == data && text_input.working == 0)
    [text_input unmarkText];
}

/* into the window that is in use */
static void
move_text_input (void)
{
  UIView *root = (__bridge UIView *) _gdk_ios_root_get_root_view ();

  if (text_input.superview != root)
    [root addSubview:text_input];
}

static void
ensure_text_input (void)
{
  if (text_input != nil)
    return;

  text_input = [[GdkIOSTextInput alloc] initWithFrame:CGRectZero];
  text_input.menu = [[UIEditMenuInteraction alloc] initWithDelegate:text_input];
  [text_input addInteraction:text_input.menu];
  [(__bridge UIView *) _gdk_ios_root_get_root_view () addSubview:text_input];
}

/* in the root view, as the view of the text input moves with its widget */
static CGRect
get_menu_area (GdkSurface         *surface,
               const GdkRectangle *area)
{
  int x, y;

  gdk_surface_get_origin (surface, &x, &y);

  return CGRectMake (x - _gdk_ios_root_get_offset (surface) + area->x, y + area->y, area->width, area->height);
}

void
_gdk_ios_text_menu_show (GdkSurface           *surface,
                         const GdkRectangle   *area,
                         const GdkIOSMenuItem *items,
                         int                   n_items,
                         GdkIOSMenuCallback    callback,
                         gpointer              owner)
{
  NSMutableDictionary *labels = [NSMutableDictionary new];
  NSMutableArray *order = [NSMutableArray new];
  CGRect target;

  ensure_text_input ();
  move_text_input ();
  for (int i = 0; i < n_items; i++)
    {
      NSString *name = @(items[i].action);

      labels[name] = @(items[i].label);
      [order addObject:name];
    }
  [text_input.menu dismissMenu];
  text_input.menu_serial++;
  text_input.menu_items = labels;
  text_input.menu_order = order;
  text_input.menu_callback = callback;
  text_input.menu_owner = owner;
  text_input.menu_closed = 0;
  text_input.menu_area = get_menu_area (surface, area);
  target = [text_input convertRect:text_input.menu_area fromView:(__bridge UIView *) _gdk_ios_root_get_root_view ()];
  [text_input.menu presentEditMenuWithConfiguration:
    [UIEditMenuConfiguration configurationWithIdentifier:nil
                                             sourcePoint:CGPointMake (CGRectGetMidX (target),
                                                                      CGRectGetMinY (target))]];
}

/* The text moved under its menu, as when the keyboard comes or goes */
void
_gdk_ios_text_menu_move (GdkSurface         *surface,
                         const GdkRectangle *area,
                         gpointer            owner)
{
  CGRect moved = get_menu_area (surface, area);

  if (text_input == nil || text_input.menu_owner != owner || text_input.menu_closed != 0 ||
      CGRectEqualToRect (moved, text_input.menu_area))
    return;

  text_input.menu_area = moved;
  [text_input.menu updateVisibleMenuPositionAnimated:NO];
}

void
_gdk_ios_text_menu_hide (gpointer owner)
{
  if (text_input == nil || text_input.menu_owner != owner || text_input.menu_items == nil)
    return;

  if (text_input.menu_closed == 0)
    [text_input.menu dismissMenu];
}

gboolean
_gdk_ios_text_menu_is_open (gpointer owner)
{
  if (text_input == nil || text_input.menu_owner != owner)
    return FALSE;

  return text_input.menu_closed == 0 ? text_input.menu_items != nil :
         CACurrentMediaTime () - text_input.menu_closed < 0.4;
}

void
_gdk_ios_text_input_start (const GdkIOSTextTraits *traits,
                           const GdkIOSTextClient *client,
                           gpointer                data)
{
  GdkIOSTextTraits old;
  gboolean changed;

  ensure_text_input ();

  move_text_input ();

  old = text_input.traits;
  changed = old.keyboard != traits->keyboard || old.capitals != traits->capitals ||
            old.secret != traits->secret || old.correct != traits->correct;
  if (text_input.client_data != data)
    [text_input unmarkText];
  text_input.traits = *traits;
  text_input.client = client;
  text_input.client_data = data;
  if (!text_input.isFirstResponder)
    {
      text_input.seen = [text_input document];
      [text_input becomeFirstResponder];
    }
  else
    {
      if (changed)
        [text_input reloadInputViews];
      _gdk_ios_text_input_changed (data);
    }
}

/* A keyboard that is shown stays light or dark by itself */
void
_gdk_ios_text_input_restyle (void)
{
  if (_gdk_ios_text_input_is_active ())
    [text_input reloadInputViews];
}

/* The keyboard goes, and the text keeps the focus: a touch brings it back */
void
_gdk_ios_text_input_hide_keyboard (void)
{
  if (_gdk_ios_text_input_is_active ())
    [(__bridge UIView *) _gdk_ios_root_get_root_view () becomeFirstResponder];
}

void
_gdk_ios_text_input_set_paste_func (void (*func) (void))
{
  paste_func = func;
}

static guint hide_source;

/* When the focus goes from one text widget to the next, the next one starts
 * before the main loop is idle, and the keyboard stays.  A button takes the
 * focus when it is pressed: without the keyboard the window is taller and the
 * button may be elsewhere, so the keyboard stays until it is let go. */
static gboolean
hide_when_unused (gpointer unused)
{
  if (text_input.client == NULL && text_input.isFirstResponder)
    {
      if (_gdk_ios_events_is_pressed ())
        {
          hide_source = g_timeout_add_full (G_PRIORITY_DEFAULT_IDLE, 30, hide_when_unused, NULL, NULL);
          return G_SOURCE_REMOVE;
        }
      [(__bridge UIView *) _gdk_ios_root_get_root_view () becomeFirstResponder];
    }

  hide_source = 0;
  return G_SOURCE_REMOVE;
}

void
_gdk_ios_text_input_stop (gpointer data)
{
  if (text_input == nil || text_input.client_data != data)
    return;

  text_input.client = NULL;
  text_input.client_data = NULL;
  text_input.composed = nil;
  text_input.seen = nil;
  if (hide_source == 0)
    hide_source = g_idle_add (hide_when_unused, NULL);
}

gpointer
_gdk_ios_text_input_get_client (void)
{
  return text_input != nil ? text_input.client_data : NULL;
}

/* The view goes where the text widget is, as VoiceOver looks there */
gpointer
_gdk_ios_text_input_set_adapter (gpointer            adapter,
                                 GdkSurface         *surface,
                                 const GdkRectangle *area)
{
  UIView *view;

  if (text_input == nil)
    return NULL;

  text_input.adapter = adapter;
  view = (__bridge UIView *) GDK_IOS_SURFACE (surface)->view;
  if (text_input.superview != view)
    {
      BOOL typing = text_input.isFirstResponder;

      [view addSubview:text_input];
      if (typing && !text_input.isFirstResponder)
        [text_input becomeFirstResponder];
    }
  text_input.frame = CGRectMake (area->x, area->y, MAX (area->width, 1), MAX (area->height, 1));

  return (__bridge gpointer) text_input;
}

void
_gdk_ios_text_input_clear_adapter (gpointer adapter)
{
  /* the text of another window may have it by now */
  if (text_input != nil && text_input.adapter == adapter)
    text_input.adapter = NULL;
}

gboolean
_gdk_ios_text_input_is_active (void)
{
  return text_input != nil && text_input.isFirstResponder;
}
