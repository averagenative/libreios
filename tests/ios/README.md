# Tests that touch the app

`simctl` cannot tap, type or turn the phone. This drives installed apps in a
simulator with XCUITest. Each test is a text file of steps; there is no Xcode
project.

```sh
make ui-test SIMULATOR=<udid>                                 # everything here
make ui-test-gtk SIMULATOR=<udid>                             # GTK, on an iPhone
make ui-test-ipad SIMULATOR=<udid>                            # GTK, on an iPad
tests/ios/run -s <udid> tests/ios/touch.steps my.steps        # only these files
```

`xcrun simctl list devices` shows the UDIDs. `run` starts the simulator if
needed, builds the runner once, and needs the apps to be installed. The status
is not 0 when a step fails or a file did not run, and the output names the step:

    FAIL state.steps:6: expect state.touches = 2: failed - it is "1", not = "2"

Pictures, trees and the log go to `build/ios-tests/out`, with a picture,
the state file and the accessibility tree of a failure. Set `UI_BUILD` for another folder. One `run` at a time for
each folder and simulator.

## Steps

One step on a line, words separated by one space; `#` starts a comment line.
Coordinates are points from the upper left corner of the window.

| Step | |
|---|---|
| `app ID` | the app to test; must come first. `com.apple.springboard` is iOS itself |
| `state-file PATH` | in the app's data container; default `Library/Application Support/data/ui-state` |
| `env NAME=VALUE` | a variable of the program, from the next `launch` on |
| `touch-to-end LABEL` | touches it, and the program ends by itself |
| `launch`, `launch de`, `end` | in the language of the phone, or another; `launch` removes an old state file, and ends an app that runs |
| `background`, `return` | home button, and back to the app |
| `tap X Y`, `double-tap X Y`, `long-press X Y SECONDS` | |
| `drag X Y X2 Y2` | slow, and still before the finger is lifted |
| `flick X Y X2 Y2` | fast, lifted while moving |
| `wobble X Y X2 Y2` | holds, while the finger drifts to X2 Y2 |
| `pinch SCALE` | two fingers, over the whole window; below 1 is closer; the scale is rough |
| `keys TEXT`, `delete` | taps the keys of the English on-screen keyboard |
| `rotate portrait`, `landscape-left`, `landscape-right` | direction of the device |
| `appearance dark`, `light` | |
| `still X Y WIDTH HEIGHT SECONDS` | that part of the screen must not change, not even for a moment |
| `key command shift a` | a key of a hardware keyboard; also `left`, `tab`, `return`, `escape` and others |
| `click X Y`, `right-click X Y`, `scroll X Y DX DY` | a mouse or trackpad, on an iPad only |
| `screenshot NAME`, `tree NAME` | the screen, and the accessibility tree |
| `lift X Y X2 Y2` | drags what iOS lifts after a hold, for drag and drop |
| `beside ICON` | opens the app with that icon at the right of this one, on an iPad with iPadOS 18 |
| `lift-to APP X Y X2 Y2` | `lift` from this app into another beside it; places on the screen |
| `value NAME = TEXT` | what VoiceOver reads after the name of a control |
| `order LABEL, LABEL` | the order in which VoiceOver goes through them |
| `see LABEL`, `touch LABEL` | waits for it in the accessibility tree, and touches it |
| `menu LABEL` | chooses from the menu over a text |
| `answer LABEL` | touches a button in a question of iOS, for a permission |
| `face known`, `face seen`, `face other` | a simulator only: sets up Face ID, shows it the face or another one |
| `expect VALUE = VALUE` | also `!=`, `<`, `>`; tries for 5 seconds |
| `from-ios 26 STEP`, `before-ios 26 STEP` | a step for these versions only, as the dialogs of iOS differ |
| `wait SECONDS` | only to check that something does *not* happen |

`expect` knows `window.width`, `window.height`, `keyboard.shown` (0 or 1),
`keyboard.top`, and `state.KEY`. Numbers are equal within half a point.

## State file

An app without an accessibility tree can write what happened as lines of
`key=value`. A LibreiOS program writes it to `$HOME/ui-state`. Replace the file
in one step (`g_file_set_contents()` does), or a test can read half of it.

`expect` is satisfied by the first match. To check that a button was clicked
once and not twice, `wait 1` before `expect state.clicks = 1`.

## Files

- `run`, `runner.m`: the command, and the XCTest bundle that does the steps
- `probe.m`: an app that writes down each touch and key, to test the runner
- `hello.steps`: for `examples/hello`; the other `.steps` use the probe
- `gtk/`: for `examples/gtk-demo`, with places for an iPhone 16 Pro;
  `files.steps` and `print.steps` need an empty "On My iPhone"
- `broken/`: must fail; `make ui-test` checks that it does

## Two apps

`gtk/drag-apps.steps` drags between the demo and `gtk/other-app`, on an iPad
simulator with iPadOS 18: `tests/ios/gtk/other-app/install <udid>` first.

A file from the Files app cannot be dropped in a simulator, on any app: iOS says
that it may not be opened, and the app waits or crashes in Apple's code.

`gtk/windows.steps` and `gtk/windows-close.steps` open two windows of the demo,
on an 11 inch iPad with iPadOS 18. Run them before `gtk/pointer.steps`: after a click of a mouse iPadOS
keeps its keyboard small until the next `run`. Install the demo anew for them, as
iPadOS brings back the windows of the last time.

`gtk/ends.steps`, `gtk/purposes.steps`, `gtk/long-menu.steps`,
`gtk/closed-folder.steps`, `gtk/group.steps`, `gtk/fonts.steps`, `gtk/key.steps` and `gtk/permissions.steps`
need `gtk/test-app`, the last two freshly installed.

`gtk/push UDID` sends messages to `examples/push-demo`, in front and after its
end. A message with only `content-available` needs a phone: the simulator of iOS
18 wakes any app for it, but without the message.

`gtk/record.steps` really records with the microphone of the Mac, so no other
command runs it.

## A Japanese or Chinese keyboard

`gtk/japanese.steps` needs a Japanese one as the first keyboard. In a simulator
that is only for tests:

```sh
ja='ja_JP-Romaji@sw=QWERTY-Japanese;hw=Automatic' en='en_US@sw=QWERTY;hw=Automatic'
xcrun simctl spawn <udid> defaults write -g AppleKeyboards -array "$ja" "$en"
xcrun simctl spawn <udid> defaults write -g AppleKeyboardsExpanded -int 1
xcrun simctl spawn <udid> defaults write com.apple.keyboard.preferences KeyboardLastUsed "$ja"
xcrun simctl shutdown <udid> && xcrun simctl boot <udid>
```

`gtk/chinese.steps` needs `zh_Hans-Pinyin@sw=Pinyin-Simplified;hw=Automatic` there.
The other tests need `$en` in both places, and a restart.

## Limits

- Pinch has no place: public API pinches an element, and an app without an
  accessibility tree has only the window. The fingers start or end near its
  corners, so close the keyboard first, or one lands on a key. No other touches
  with two fingers.
- The first `key` after a touch into a field comes without its modifiers, in
  Apple's own fields too: send `key left` before a shortcut.
- A system gesture or a call that cancels a touch cannot be made.
- `run` turns off "hide the keyboard when a hardware keyboard is connected" in
  the simulator, and puts it and dark mode back at the end.
- If dark mode never arrives, look at the Settings app: once the simulator
  itself stayed light until it was restarted.
- The simulator of iOS 16.4 on macOS 26 has no hardware keyboard, no film and
  no texture swizzle, so an app can end when it shows a picture.
- Only for the simulator: the runner reads the app's files from the Mac.

## A packed app

`check-app.sh APP...` fails if an app shows folders of the Mac that built it, or
can be debugged although its profile is for distribution. Run it on what you
give to others.
