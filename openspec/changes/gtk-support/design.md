# Design

## Context

See proposal.md for the motivation. What was found out on 2026-12-27:

- GTK 4.24.1 has backends for Android, Broadway, macOS, Wayland, Windows and
  X11. Its `meson.build` takes every Apple system for macOS and stops with
  "macOS SDK 10.15 or newer is required".
- Pango 1.58.2 uses CoreText on macOS only. Cairo 1.18.2 asks for
  `ApplicationServices`, a framework that iOS does not have.
  With only the GTK check patched, a build for the simulator configures up to
  Pango, which then stops with "No Cairo font backends found". Nothing of GTK has
  been compiled for iOS yet.
- **An iOS backend exists outside GTK.** Merge request
  [gtk!10910](https://gitlab.gnome.org/GNOME/gtk/-/merge_requests/10910) by
  taozuhong (about 8,900 added lines, LGPL-2.1-or-later, against GTK main) was
  opened and closed on 2026-12-27. A GTK maintainer objected that GTK has no iOS
  backend and that commits were signed "GTK iOS Maintainer". We have read it,
  not run it:

  | Part | State in gtk!10910 |
  |---|---|
  | Cairo drawing, Vulkan and Metal through MoltenVK | there, with fixes in GSK |
  | Clipboard, drag and drop, hardware keys | there |
  | On-screen keyboard | missing: no `UIKeyInput` or `UITextInput` |
  | Touch | one finger acts as a mouse button |
  | Safe area, keyboard height, background, VoiceOver | missing |
  | Main loop | one GLib iteration for each screen refresh |
  | Program | must call `gdk_ios_main()`, not `g_application_run()` |
  | Data | under Caches, which iOS may delete |
  | Fonts | fontconfig with bundled fonts |

- GTK scrolls with a flick only for events from a touchscreen
  (`gtkscrolledwindow.c`), so a finger that acts as a mouse cannot scroll a list.
- accesskit-c has iOS adapters since 0.22.0 (May 2026). GTK 4.24 asks for 0.18.
- MoltenVK 1.4.2 needs iOS 15. Its iOS download is for iPhones only (arm64), not
  for the simulator.
- LibreiOS supports iOS 16 and later, and links every library into the program.

## Goals / Non-Goals

**Goals:**

- A desktop GTK program with an ordinary `main()` starts without iOS code.
- A backend that GTK could take: its style, its licence, small patches.
- Each phase ends with something that runs.

**Non-Goals:**

- To equal the look of UIKit. GTK apps look like GTK apps.
- Faster drawing before correct input: Cairo is enough for the first phases.

## Decisions

### 1. Our own backend, with parts of gtk!10910

We write the main loop, the start, touch, text and life cycle, and take the
drawing contexts, the GSK fixes, the clipboard and the key tables from
gtk!10910, with its author's copyright and a note of the origin in each file.

*Instead of taking all of it:* the parts it lacks are the ones that a phone app
needs first, and the loop and the start would both have to be replaced.
*Instead of writing all of it:* its Vulkan fixes for MoltenVK are hard to find
again.

**Licence.** LibreiOS stays AGPL-3.0-or-later. The parts we take are
LGPL-2.1-or-later, which may be used in a work under version 3 of the GNU
licences, and the AGPL allows that combination. Those files, and our own files
inside GTK, stay LGPL-2.1-or-later: they are not relicensed, keep their notices,
and say where they came from and that we changed them. The shell and the command
hold none of that code. The origin is recorded as commit fde28f5b.

### 2. GTK 4.24.1, the backend as an overlay

The source lives in `toolchain/subprojects/packagefiles/gtk/gdk/ios/`, which
Meson copies over GTK's tarball, plus small diffs for GTK's own files.
LibreDroid pins the same GTK. gtk!10910 uses the drawing API of GTK main, so
its contexts are adapted back; we move to 4.26 once it is released.

*Instead of a fork of GTK:* a fork hides what we changed.

### 3. UIKit and GTK share the main thread; the program's main() blocks

The shell calls `UIApplicationMain()`. When the app is up, a run loop timer
calls the program's `main()`, which runs until `g_application_run()` returns.
GLib's poll function runs the CFRunLoop while it waits, so UIKit gets its
events inside it. SDL starts iOS games in this way.

A timer, not `dispatch_async()`: a block on the main queue that does not return
stops every later block of that queue.

*Instead of GTK on its own thread, as on Android:* the keyboard and VoiceOver
ask questions that need an answer at once, and each would have to wait for the
other thread. *Instead of the once-a-frame loop of gtk!10910:* it delays each
source by up to a frame, wakes an idle app 60 times a second, and changes the
program's contract.

The cost: a program that blocks its main thread blocks the app, and iOS ends an
app that does so for too long. The same is true of any iOS app. **Task group 2
proves this decision before anything is built on it.** If it fails, GTK gets
its own thread.

### 4. Real touch events

Each finger is a GDK touch sequence from a touchscreen device. GTK's own
gestures then give flick scrolling, long press, pinch and text handles. Mouse
and trackpad stay pointer events.

### 5. The keyboard: a UITextInput view and a GtkIMContext

A `GtkIMContext` for iOS talks to one invisible view that is the first
responder while a text field has the focus. The first step is `UIKeyInput`
(letters and delete), then `UITextInput` over GTK's surrounding text, which
autocorrect, dictation, and Chinese or Japanese input need.

*Instead of a hidden UITextField:* two copies of the text drift apart.

The window ends above the keyboard, so a focused field stays in sight.

### 6. CoreText for text

Pango and Cairo are patched to use CoreText and CoreGraphics on iOS. Apps then
have the iPhone's fonts, emoji and every script, with nothing to ship. If a
patch would be large, the fallback is fontconfig with bundled fonts, as in
gtk!10910; the specs hold in both cases except that apps get bigger.

CoreText it is. `tests/ios/gtk/fonts.steps` draws Latin, Arabic, Chinese and an
emoji into a PNG, with no character missing.

### 7. Cairo first, then Vulkan through MoltenVK

GTK draws with Cairo in the first phases. Then its Vulkan renderer runs on
MoltenVK, with Cairo as the fallback when Vulkan does not start.

*Instead of OpenGL ES:* Apple has deprecated it, and libepoxy does not know it
on iOS. *Instead of a Metal renderer for GSK:* far more code for the same
result.

### 8. Files are opened in place, with permission kept

`GtkFileDialog` uses the document picker. "Open" gives a file that the program
reads through GIO. "Save" asks for the name and a folder, and the program
writes there. Access lasts until the app ends. Photos come from the photo
picker, which needs no permission.

As built:

- iOS has no dialog that only asks for a name. "Save" exports an empty file, and
  the program then writes to it. If the program does not write, the empty file
  stays.
- The program may write to that file only, not next to it. GIO's
  `g_file_replace()` copes with that; `g_file_set_contents()` does not.
- iOS has no choice between filters. All of a dialog's filters count together,
  and a pattern that iOS cannot express allows every file.
- A dialog with only image or video filters shows the photos, and never the
  Files app. Photos are copied to the app's temporary folder. iOS is asked for
  the most compatible form, which is JPEG instead of HEIC.

### 9. AccessKit for VoiceOver

GTK has an AccessKit backend. We move it to the accesskit-c release that has
iOS adapters. It is built from Rust; an app without it still works.

### 10. Tests that touch the app

A small XCUITest project in `tests/ios/` taps, types, turns the phone and reads
the accessibility tree of the demo app. `simctl` can do none of this. Until
group 9 the tests tap at coordinates and read a state file that the demo writes.

### 11. Video and sound through AVFoundation

A `GtkMediaStream` on AVFoundation plays what the iPhone plays, with its
hardware decoders. *Instead of GStreamer:* many more libraries, with licences to
check one by one, for formats that few apps on a phone need.

### 12. Push: the app's half only

LibreiOS asks iOS for the device token, gives it to the program, and hands it
each message. The server and Apple's key belong to the app's owner; no key ever
goes into an app.

### 13. Upstream, early and in person

After task group 4 we open an issue on GTK's tracker with a working demo and
ask what they would accept, before we offer any code, under real names, and
open about the use of AI tools. We write to the author of gtk!10910 as well.
Whether to do so, and when, is the project owner's choice each time.

## Risks / Trade-offs

- [The nested run loop fails in some UIKit state] → group 2 tests it alone, with
  sheets, rotation and background; the other design is known.
- [GTK changes its private API with each release] → GTK stays pinned; the diffs
  are few; upstream is the aim.
- [Vulkan behaves differently in the simulator] → the simulator may stay on
  Cairo; Vulkan has to pass on a real iPhone.
- [`UITextInput` is large and strict] → `UIKeyInput` first, so apps are usable
  before it is done.
- [Desktop layouts do not fit a phone] → libadwaita's adaptive widgets, and a
  section in the README. LibreiOS does not change a program's layout.
- [Big apps: every library is linked in] → strip and drop unused code, and
  record the demo's size in each phase.
- [Licences and the App Store] → GTK's LGPL needs source or relinkable objects;
  the shell's AGPL needs written permission of its holders, as the README says.

## Migration Plan

Work happens on `feat/gtk`, with its own `LIBREIOS_HOME`, so the libraries of
web apps stay as they are. It is merged after group 4, when the demo works by
touch and keyboard. Web apps do not link GTK, so to undo it is to revert.

## Open Questions

- Does MoltenVK's full download contain a simulator library, or do we build it?
  Group 8 finds out; the simulator can stay on Cairo.

## Results: one main thread

Kept. Measured in the iOS 18.3 simulator, on a busy Mac:

| Test | Result |
|---|---|
| Idle for 120 s | 0.0007% of a core, 7 wake-ups |
| From a ready socket to its callback | median 0.12 ms, longest 10.8 ms |
| A system sheet | a 10 ms timer is never more than 12 ms late |
| Rotation | one pause of up to 362 ms |
| Background and return | goes on after the return |
| Scrolling | as smooth as UIKit alone |

- `main()` must start from a timer. Started with `dispatch_async()`, it stops
  the main queue.
- `CFFileDescriptor` loses wake-ups when its kqueue changes; a thread that
  waits for the kqueue replaces it.
- If UIKit runs its own loop inside of a callback, GLib waits until that ends.
- Apple does not promise that the outermost run loop can be replaced. So run
  `tests/loop` on each new iOS.

On an iPhone 16 Pro Max, with no failure (`basic` was cut off after 24 s, just
before its last line):

| Test | Result |
|---|---|
| Idle for 40 s | 0.0039% of a core, 7 wake-ups |
| From a ready socket to its callback | median 0.10 ms, longest 0.24 ms |
| A system sheet | longest gap of a 10 ms timer 12 ms |
| Rotation | longest gap 25 ms |

`examples/gtk-demo` starts there and shows its window.

On an iPhone 12 Pro Max `basic` ran to its end, and `screens` had no gap over 40
ms. GTK demo, idle for 10 minutes in the simulator while the Mac was busy, took
0.06 s of a core, and went on after another app had been in front.

## Results: Vulkan

- MoltenVK 1.4.2's full download has a library for the simulator too, so both
  draw in the same way. It is used as its developers built it.
- `glslc` comes from glslang, built into the toolchain's own tools directory:
  one small source tree, and nothing of Homebrew.
- In the simulator, Metal aborts on a linear texture in memory that the CPU can
  write. GSK's direct upload is off there, and only there.
- The layer is transparent: a black one gives menus black corners.
- Each frame repaints the whole window. GDK remembers what is in each image of
  the swapchain and repaints only the rest, but in MoltenVK an image is whatever
  drawable Metal has next. With partial frames, half of the pictures lost all but
  the blinking cursor. The step `still` of the tests looks for this.
- When Vulkan does not start, the Metal view is removed, and Cairo draws.
  Checked with `GDK_DISABLE=vulkan`.
- Touches carry the time of the finger, not of their handling. Otherwise a slow
  first frame turns a flick into a jump to the end of a list.
- Emoji need CoreText's word for it that they are in color: HarfBuzz does not
  know Apple's format, and GSK draws them black.
- Pictures against Cairo's, pixel by pixel: only the smoothing at the edges of
  letters differs, and the system's own home bar.

## Results: speed on a phone

An iPhone 16 Pro Max scrolls the demo's list of 1000 rows by itself for 15
seconds (`GTK_DEMO_SCROLL=15`). "In time" is within 17.2 ms of the last frame;
half a millisecond is left for the jitter of the clock.

| pace | renderer | in time | 95% of the gaps | work per frame, median |
| --- | --- | --- | --- | --- |
| GDK's timer | Cairo | 88%, 89% | 17.5 ms | 7 ms |
| GDK's timer | Vulkan | 73%, 88% | 17.8, 17.6 ms | 5.4, 12.1 ms |
| display link | Cairo | 99.9% | 16.7 ms | 6.4 ms |
| display link | Vulkan | 100%, 99.9% | 16.8 ms | 4.3, 5.2 ms |

- The timer was the problem, not the renderer. After each frame a surface now
  waits for the display link, as on macOS. The link stops when none waits: the
  idle demo used 0.01 s of CPU in 20 s in the simulator.
- The work is the CPU's time between the start and the end of a frame, waiting
  included. The GPU's own time and the battery were not measured.
- The first run with Vulkan had one frame of 345 ms, while the shaders were
  compiled. GTK keeps them in the app's cache directory after that.
- These runs repainted only what had changed. With whole frames: 100% in time,
  95% of the gaps 16.8 ms, and 6.0 ms of work.
- 60 frames a second. A screen of 120 Hz needs a key in `Info.plist`, and more
  work each second; that is a decision for later.

## Results: settings and links

- The settings of iOS come through `GtkSettings`. The view that listens for them
  has a window of its own: the app's window has its style overridden, so that
  the clock is black on light and white on dark.
- Text follows the size on the phone up to twice the usual size. The largest
  sizes for weak eyes are three times; most GTK windows would then be wider than
  the screen.
- The shell sets `LANG` and `LANGUAGE` from the languages of the phone. A program
  is mirrored for Arabic or Hebrew also when it has no translation, as on Linux.
- An address goes to iOS. A program learns when no app opens it. A mail link was
  not tried: the simulator has no mail app.

## Results: libadwaita and the clipboard

- libadwaita needed one patch: it takes the dark mode and the contrast from GDK
  instead of AppKit. A static program also has to name its resources, or the
  linker leaves them out, and five functions that it copied from GTK get other
  names.
- `examples/adw-demo` shows a page in place of the list on an iPhone SE and an
  iPhone 16 Pro, and beside it on an iPad.
- An app packs GTK's schemas and the symbolic icons, 2.6 MB.
- iOS shows no question at the start: the clipboard is only asked which kinds it
  has. At a paste from another app iOS asks, once in each run. Refused, the
  program gets an error.
- Files on the clipboard are copied into the app's temporary directory. They
  were tried with the Files app, both ways, not yet on a phone.

## Results: notifications and TLS

All in the simulator; the phone is still to do.

- GLib gets a notification backend for iOS, in `packagefiles/glib/ios.patch`.
  The shell takes the touches, because iOS reports the one that started the app
  before `main()` has run. It waits up to 60 seconds for the application.
- Tested: allowed, refused, a touch on the banner, a button, and a touch that
  starts the ended app (sent with `simctl push`).
- A button always opens the app: GTK draws with the GPU, and iOS allows that
  only in front.
- iOS asks for the permission once. Refused, the program runs on and the log
  has a line for each notification.
- The shell of a GTK app registers the TLS backend when the program is linked
  with `libreios-tls`. A public server was accepted, and a server with its own
  certificate refused ("Unacceptable TLS certificate").

## Results: hardware keyboard and pointer

- Tested in the simulator only: typing, arrows, selecting with Shift, Command+A
  and Command+X, a shortcut of the program with Control and with Command; on an
  iPad a click, a right click and scrolling. XCTest sends no delete key.
- A held key repeats: UIKit reports it once. Not tested, for the same reason.
- A shortcut is the letter that the layout has on the key.
- GTK took a letter with Command for text while the keyboard was up. The input
  method now leaves those to the shortcuts.

## Results: an iPhone 12 Pro Max

- iOS 26.6.2. The scroll test with Vulkan: 99.1% of 875 frames in time, median
  16.7 ms, 6.2 ms of work. One frame of 380 ms, at the first start.
- A real iPhone has no locale files, unlike the simulator, so `LANG` cannot be
  set there. Pango then took "UTF-8" for the language; it now asks iOS.
- By hand: a notification, copying and pasting text, a link into another
  browser, choosing a folder, a photo and a recent file. All worked.

## Results: translations

- iOS has no libintl, and proxy-libintl only gives the English text back. It now
  has a reader of `.mo` files, `catalog.c`. It gave the same as Python's gettext
  for all 280706 texts and plurals of the libraries, in 126 languages.
- All languages would be 25 MB, so the project file lists the ones to pack; four
  are 1.1 MB.

## Results: composed text

`japanese.steps` (Romaji) and `chinese.steps` (Pinyin) type, choose a candidate
and get the right text in the simulator. On a busy Mac the first keys after a
start of the simulator were lost once. Dictation needs a phone.

## Results: the menu of a text

- GTK's own bubble is replaced by the menu of iOS (`UIEditMenuInteraction`), with
  the items that GTK has enabled. iOS sends cut, copy and paste to the view that
  has the keyboard, so a paste from there asks no question.
- It opens by holding, by two taps on a word, by a tap on the cursor and by a tap
  on the selection, in `tests/ios/gtk/menu.steps`.
- A plain cursor has no handle. It took the touches at the end of a text, so that
  holding there often did nothing; other apps have none either.
- The theme's handles were nearly invisible on dark. Cursor, selection and handles
  are now blue in both; a program can change them in its CSS.

## Results: video

- `GtkIOSMediaFile` plays with `AVPlayer`. Tested in the simulator: playing,
  stopping, the slider, the end, repeating, a film that was filmed upright, and a
  file that is no film. On the 12 it has sound, music of another app pauses while
  it plays, and goes on after it.
- The speaker mutes and unmutes, as in the players of iOS; GTK has a slider there.
  The buttons of the phone set the volume.
- Each picture is copied once into a texture, at most 1920 pixels wide or high.
- A stopped player ends a seek only when its video output is asked for a picture.
- Resources and streams are copied into a temporary file; iOS plays only files
  and addresses.

### Films that iOS cannot play

People send Matroska and WebM, and voice messages in Ogg; `AVPlayer` opens none of
them. `GtkIOSMediaFile` still asks iOS first. If it refuses the file, or knows only
its sound or only its pictures, `libreios-media` takes over, if the program is linked
with it. That library knows nothing of GTK: other programs call it from C, and
`GtkIOSDecoder` looks for its functions when it needs them. An app without it does
not get larger.

- FFmpeg reads and decodes on a thread. H.264, HEVC and AV1 go to VideoToolbox;
  dav1d decodes AV1 on phones without it. All else is decoded in software.
- `AVSampleBufferRenderSynchronizer` plays the sound and is the clock for the
  pictures. A phone that is too slow leaves out pictures; the sound goes on.
- *Instead of GStreamer:* some twenty libraries more, for the same formats.
- *Instead of rewriting the file as MP4:* that needs the space twice, and VP9 would
  have to be decoded and encoded before the first picture.
- FFmpeg is built without any protocol but files, and without the formats that are
  lists of addresses: a film that somebody sent cannot make the app ask a server.

## Results: VoiceOver

- accesskit-c 0.24.0 with its iOS adapter, one for the view of each GTK window.
  GTK 4.24 asks for 0.18: three calls had to change.
- `tests/ios/gtk/names.steps` finds and presses a button, a menu and its entry by
  name. Not yet heard with VoiceOver itself.
- GTK tells of a new name only for a widget that can have one. A label in a button
  cannot, and a tooltip is not told of, so a button kept its first name, as "Play"
  after it became "Stop". Both are told of on iOS now.
- A widget that changes its role, as a check button that joins a group, gets a new
  element, and GTK did not tell its parent. AccessKit ends the program over an
  element without a parent. `tests/ios/gtk/group.steps` did that every time; now
  the parent is told.
- The view with the keyboard is tied to the element of the text widget, so iOS
  sees which field is typed into. Its positions are those of AccessKit.
- The hint of an entry names it, and is no longer a part of its text.
- iOS sees an element with actions as one, without what is in it. GTK lists its
  internal actions, as `window.close`, on windows; they are left out on iOS.
- A list row is named after the labels in it, and a label always has its text:
  that of a menu entry had none.
- A list of 1000 rows took iOS seconds to walk through, and meanwhile it lost keys
  of a hardware keyboard: 15 of 180, against 0 of 144 without accessibility. Three
  changes brought that to 0 of 144 and to the same speed: GTK tells which part of
  a list is seen; rows more than a page away are in a hidden group; and AccessKit
  is built for speed, not for size.
- With VoiceOver off it costs no time at the start: in the simulator 1.16 s, and
  1.18 s with `GTK_A11Y=none` (medians of 12 starts each, in turns).
- Rust is optional. Homebrew's cannot build for iOS, so rustup's comes first.

## Results: the microphone

- GTK has no recording, so `libreios-record` is a small library beside it: one
  recording, AAC in an m4a file. It ends at a phone call and when the app leaves
  the screen, with a complete file.
- iOS ends an app that asks without a reason. Without `app.microphone` the
  program gets an error instead.
- `record-refused.steps` checks the refusal. Allowing it is for a phone: a
  simulator listens to the Mac. On the 12 it asked, recorded and played.

## Results: drag and drop

- On a desktop GTK begins a drag when the pointer has moved far enough. iOS
  decides itself: it waits for a finger that rests, asks what is there, and moves
  the picture. So iOS asks the `GtkDragSource` under the finger ("prepare"), and
  a quick move stays a scroll. `gdk_drag_begin()` at another time gives a drag
  that is cancelled at once, because labels, text and notebooks do not expect
  to get none.
- All drops come from iOS, also those that began in the same program. Those get
  the program's own values; other apps get text, HTML, a PNG or files.
- From another app come files (copied, as from the clipboard), pictures, HTML,
  text and links. A link is a file with a web address, as on the desktop.
- The items that iOS shows while the finger moves have only types. They must be
  taken again at the drop, or they never load.
- Checked with a second app beside the demo on an iPad: a file, text, a link and
  a picture in, text out, and a file into Files.
- Not done: dragging selected text, as a hold opens the menu there; tabs of a
  notebook into another window; the drag icon that a program makes out of
  widgets (iOS shows the paintable of the source, or the widget itself).

## Results: printing

- The dialog of iOS wants finished pages, and asks for the printer, the copies
  and the pages itself. So GTK draws all pages into a PDF first and asks nothing
  before; a `begin-print` handler sees the default paper, not the choice of the
  user. iOS fits the pages to the paper that is chosen.
- `gtk_print_dialog_setup()` returns the default settings without a question.
- The default paper is Letter or A4, as the region of the phone says. The locale
  of the C library does not tell it.
- Printing without a dialog shows the dialog too: iOS has no other way without a
  printer that was chosen before.
- Saving the PDF with the share button counts as printed.
- UIKit calls back from within the poll of GLib's loop. Code that waits with
  `g_main_context_iteration()` has to be woken with `g_main_context_wakeup()`.
- Checked by saving two pages as a PDF. Not tried with a printer.

## Results: windows of an iPad

- Every GTK app has a scene manifest, and its window comes from a scene delegate;
  `app.windows: several` allows more than one. Without it, and on every phone,
  there is one window, and toplevels lie over each other.
- For GDK each iPad window is a monitor. They lie side by side in one space, far
  apart, so a place alone says which window it is in. Menus, dialogs, touches
  and drags needed no code for several windows.
- A toplevel without a parent opens a window of iOS; its dialogs stay in it. It
  draws before iOS has made the window.
- A window that the user closes is a delete event, which a program can refuse:
  then the window comes back. The last window does not end the program.
- The button of iPadOS for a new window activates the `GApplication`. A program
  that opens nothing then loses the empty window after two seconds.
- At the start iOS brings back earlier windows in any order. The program takes
  one that is seen; another that is seen counts as a new window.
- Changes of dark mode or text size are watched in the first window; not checked
  when the user has closed that one.

## Results: push

- `libreios-push` gives the program the token and the messages. The shell hears
  them from iOS and finds the library in the program by its two functions.
- The simulator gives a token, and `simctl push` sends a message: it arrives in
  front, and a touched one starts the ended app and arrives there.
- Through Apple to an iPhone 12 Pro Max, with `examples/push-demo/send`: a
  message arrives in front, one with only `content-available` as well, and a
  touched one starts the ended app and arrives there. The simulator does not
  hand over those with only `content-available`.
- An app without `app.push` loses the right to push even if its profile has it;
  one with `app.push` is not signed when the profile lacks it.

## Results: the end of a program

- The backend tells the app around it when the first window is shown. `main()`
  that returns before that leaves its status on the screen; after that, the app
  closes.

## Results: a program that was not written for this

GNOME Text Editor 51.0 with GtkSourceView 5.22.1 and libspelling 0.4.11, some
33,000 lines of C and its libraries, without a change in the C code. In the
simulator it types, finds, saves, prints, restores its drafts and shows its
settings.

Changed in its build files: no `help` folder, which needs itstool, and the
static library of libspelling, which else makes a shared one. The libraries lie
in its `subprojects/`, and `build.options` turns off their tests and manuals.

What LibreiOS lacked:

- Behind the dialog of iOS, GTK has one of its own that nobody sees. It tried to
  read the folder of a file from iCloud Drive, which iOS refuses, and showed that
  as an error. A chooser that is not seen says nothing now.
- `wordexp()`, which iOS refuses: `shell/c/compat/wordexp.h` has it, for every
  program.
- The setting `org.gnome.desktop.privacy`. Without it Text Editor forgets its
  recent files each time it saves. It is packed now, and only it: libadwaita
  would take the others for the look of the phone.
- Libraries that register types before `main()` ran before GLib had started.
  GLib is linked first now.
- The program is found where Meson built it, and not only in the top folder.
- What the project installs in `share/` goes into the app: settings, icons,
  data.
- A finger could not scroll a menu that is longer than the screen, and a menu
  button with a text had no name for VoiceOver. Both are faults of GTK 4.24.

What does not fit a phone: shortcuts such as Ctrl+S in the menus, "Fullscreen",
and the whole path of a file under its name. Spelling has no dictionary.

## Results: the packed app

Apps had some 80 paths of the Mac that built them, and with them the name of
its user: `__FILE__` in C and Rust, and the prefix that GLib, Pango and GTK
keep. Libraries for iOS are now configured for `/libreios`, installed into the
prefix of their target with DESTDIR, and found by relocatable pkg-config files.
`tests/ios/check-app.sh APP` looks for such paths in every file of an app, and
for the right to be debugged where the profile is for distribution. The rights
come from the profile, but no app was signed for distribution yet.

The GTK demo, just started in the simulator, had no open port and wrote only in
its own storage.

## Results: the time zone

GLib took UTC for the local time on an iPhone: an app may not read
`/etc/localtime`. It may read `/var/db/timezone/localtime`, to which that leads,
and GLib does so now. A simulator has the files of the Mac, so it never showed the
fault. On the 12 the zone and the offset are right. Named zones worked before.

## Results: checked by hand on the 12

Dictation in the GTK demo, sound with the silent switch and a call, the demo after
two minutes behind the locked screen, Face ID and then the passcode, and recent
files of iCloud Drive in GNOME Text Editor.
Text both ways and pictures between the demo and Notes.

VoiceOver is only minimally tested by hand.

## Results: a release

`examples/push-demo` with a certificate and a profile for the App Store: the
signature is valid, a debugger may not enter, the app has only its own Keychain
group, and no folder of the Mac is in it. The running GTK demo has no open port.
It was not sent to Apple, who would also want an icon.

## Results: handles and VoiceOver at the edges

A selection handle near the side of the screen could not reach the first letter:
the finger had no way left. Within 10 points of the side its way now counts more.

VoiceOver goes through the elements in the order of GTK's children, and there a
title bar comes after the content of its window. Now a child comes before all that
is entirely below it.

## Results: files after a new start

iOS lets an app into a picked file only until the app ends. GNOME Text Editor
leaves out recent files that it cannot see, and deletes them from its list, so the
list was empty after each start. GTK now keeps a bookmark of each file and folder
that the person picks, the last 100, in `gtk-4.0/ios-files.plist` of the data
directory, and opens them before the program looks for its files. A program that
clears its own list does not clear these. A file that was moved has another path
then, and the program does not find it.

## Results: a secret behind Face ID

`libreios-device-key` has the functions, answers and errors of LibreDroid's. A key
in the Secure Enclave seals with ECIES and AES-GCM of the Security framework, so
there is no cipher of our own. A phone without a passcode gets a second key that
asks for nobody; "outdated" tells the program when to seal again. Sealing asks for
nobody, as it needs only the public key; LibreDroid asks there too.

A simulator has no passcode and maybe no Secure Enclave, so its key is an ordinary
one of the Keychain, and Face ID only comes before it. That the key itself refuses
without the person is to be seen on a phone (13.3).

## Results: the simulator of an Apple-chip Mac

GTK, libadwaita and both demos build for `iphonesimulator-arm64`, on an Intel Mac
in 16 minutes, and `check-app.sh` accepts the apps. They have not run yet: that
needs a Mac with an Apple chip.

## Results: other versions of iOS

The tests are written for iOS 18.3 on an iPhone 16 Pro. Of the 21 for a phone:

- iOS 26.5, iPhone 17 Pro: all pass, some only when repeated on a Mac with less
  to do.
  Dark mode did not arrive in two new simulators, not in the Settings app
  either, until they were restarted.
- iOS 16.4, iPhone 14 Pro: 13 pass. In `keys`, `names` and `video` the
  simulator is at fault: an app of UIKit alone gets no key of a hardware
  keyboard and no film either. `clipboard` ends the app, as the graphics driver
  of this simulator has no texture swizzle, which GTK uses for some pictures.
  `life`, `files`, `photos` and `print` stopped at places of the screen or at
  dialogs of iOS that differ. Not tried: a phone with iOS 16.
