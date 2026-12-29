# Tasks

Each group ends with something that runs. Groups 1 to 4 make the first usable
version. "Sim" is the simulator; "phone" is a real iPhone.

## 1. Libraries

- [x] 1.1 Patch GTK's check for macOS, and add a disabled iOS backend option to its build; check that GTK gets past that step for a sim target
- [x] 1.2 Patch Cairo to use CoreGraphics and CoreText on iOS; check with a C program in the sim that writes a PNG with text
- [x] 1.3 Patch Pango to use CoreText on iOS; check that a PNG shows Latin, Arabic, Chinese and an emoji. If the patch is not small, write down why and use fontconfig with bundled fonts
- [x] 1.4 Build all of GTK for both sims and for `iphoneos-arm64`, with an empty iOS backend; check that a program that links `gtk4` builds for each
- [x] 1.5 Leave GTK out of web apps; check that `examples/hello` has no GTK symbol and its size has not changed by more than 1%
- [x] 1.6 Write `toolchain/LIBRARIES.md` with version, licence and origin of each library; check it against the wraps

## 2. Start and main loop: go or no-go

- [x] 2.1 Add `kind: gtk` to `libreios.yaml`, refusing keys that do not fit; check with new cases in `make test`
- [x] 2.2 Write the GTK shell: `UIApplicationMain()`, then `main()` from a run loop timer, with the poll function that runs the CFRunLoop; check in the sim that a GLib program without a window gets timers and sockets
- [x] 2.3 Set the data, configuration and cache directories; check that data survives an update of the app
- [ ] 2.4 Try the loop with a system sheet, rotation, the app switcher, background and return, and 10 minutes of idling, in the sim and on the phone; record the results in design.md
- [x] 2.5 Decide: keep the shared main thread, or give GTK its own; write the decision into design.md before group 3

## 3. A window

- [x] 3.1 Set up `tests/ios/` with an XCUITest that starts an app, taps and takes a picture; check it on `examples/hello`
- [x] 3.2 Write the display, monitor, toplevel and popup of the backend, drawing with Cairo (contexts from gtk!10910, with credit); check with a picture of a window with a label and a button
- [x] 3.3 Frame timing with the display link, stopped while nothing changes; check that the idle app uses less than 1% of a core
- [x] 3.4 Full pixel scale, safe area, status bar, and rotation; check with pictures in both directions on a sim with a Dynamic Island
- [x] 3.5 Pack schemas, icons and translations; check with an app that uses GSettings and a symbolic icon

## 4. Touch and a first keyboard

- [x] 4.1 Write touch sequences and their cancelling; check tap, flick, drag from a button, and long press with XCUITest
- [x] 4.2 Write the seat, mouse, trackpad and hardware keys (key tables from gtk!10910); check a shortcut in the sim, and a trackpad on an iPad sim
- [x] 4.3 Write the input method with `UIKeyInput`, and end the window above the keyboard; check typing, delete, and a field at the bottom of a page
- [x] 4.4 Write `examples/gtk-demo`: button, entry, long list, menu, dialog, drawing area; check that its XCUITest passes in the sim and that it is used by hand on the phone
- [x] 4.5 Document GTK apps in the README, with limits and credit; check by following it in a fresh checkout
- [ ] 4.6 Ask the owner whether to write to GTK's developers and to the author of gtk!10910 (merging `feat/gtk` was approved and done)

## 5. Full text input

- [x] 5.1 Implement `UITextInput` over GTK's surrounding text; check corrections and typing in the middle of a text
- [x] 5.2 Composed text; check with the Japanese and Chinese keyboards, and dictation on the phone
- [x] 5.3 Purposes and hints, with no learning of passwords; check each purpose with a picture
- [x] 5.4 Text handles and the edit menu by touch; check select, copy, cut and paste

## 6. Life on a phone

- [ ] 6.1 Background: stop drawing, set `suspended`, give the program time to save; check on the phone, also with a locked screen
- [x] 6.2 End and failed start; check `g_application_quit()` and a `main()` that returns 1
- [x] 6.3 Dark mode, reduced motion and language direction; check each change while the demo runs
- [x] 6.4 Lock the direction in `libreios.yaml`; check with a case in `make test` and in the sim

## 7. The iPhone's services, and libadwaita

- [x] 7.1 Build libadwaita, and give the demo an adaptive page; check on the smallest and the largest iPhone sim
- [x] 7.2 Clipboard for text, images and files, read only on paste; check copy and paste with Notes, and that a start shows no paste message
- [x] 7.3 File dialogs: open, several, save, folder, cancel; check with the Files app
- [x] 7.4 Photo picker; check that no permission question appears
- [x] 7.5 Links; check a web link, a mail link and an unknown kind
- [ ] 7.6 Local notifications with actions; check allow, refuse and tap on the phone
- [x] 7.7 TLS with `libreios-tls`; check a good and a wrong certificate

## 8. GPU drawing

- [x] 8.1 Add MoltenVK and `glslc` to the toolchain; find out whether the sim can have MoltenVK and record it in design.md
- [x] 8.2 Bring over the Vulkan context and the GSK fixes of gtk!10910, with credit; check that pictures of the demo match those of Cairo
- [x] 8.3 Fall back to Cairo with a line in the log; check by turning Vulkan off
- [x] 8.4 Measure the long list on the phone, before and after; check for 95% of the frames within 16.7 ms

## 9. VoiceOver

- [x] 9.1 Build accesskit-c with iOS adapters, and move GTK's AccessKit code to that release; check that the demo builds with and without it
- [x] 9.2 Connect the adapter to the window; check names, roles, values and order in the accessibility tree with XCUITest, and change the older tests to find controls by name
- [ ] 9.3 Text entry, switches and lists; check by hand with VoiceOver on the phone (minimally tested by hand: names are read, but it jumps from the title and the menu button in an odd order)
- [x] 9.4 Follow the iPhone's text size; check at the largest standard size
- [x] 9.5 Measure the start with VoiceOver off; check that it is at most 5% slower

## 10. Video, sound, drag and drop

- [x] 10.1 Write the `GtkMediaStream` on AVFoundation; check that a `GtkVideo` in the demo plays, stops, seeks and has sound
- [x] 10.2 Sound beside other apps, the silent switch and a phone call; check on the phone
- [ ] 10.3 Recording from the microphone, after asking; check allow and refuse on the phone
- [x] 10.4 Drag and drop inside an app and between apps (from gtk!10910, with credit); check text and a file with another app on an iPad sim, and a file into the Files app (out of Files fails for every app in a simulator: check on the phone)

## 11. iPad windows, printing, push

- [x] 11.1 Show each GTK toplevel in its own iPad window when the project file allows it; check two windows side by side, and closing one
- [x] 11.2 Print through the iOS print dialog; check by saving a page as a PDF
- [x] 11.3 Push: the entitlement, the device token, and messages for the program; check on the phone with a test message, and that a build without the key in the project file asks for nothing

## 12. Whole system

- [ ] 12.1 Run all tests of groups 3 to 11 on the oldest iOS sim that Xcode offers and on the newest iPhone at hand, and record both
- [x] 12.2 Build an existing GTK program that was not written for LibreiOS, without changes to its C code; record what does not fit a phone
- [x] 12.3 Check the packed app: no debug entitlement in a release build, no file outside its own storage, no open port

## 13. What LibreDroid has and LibreiOS lacks

- [x] 13.1 Time zone: check in the sim and on the phone that GLib's local time is that of the phone, also after a change of the zone; if not, set the zone before `main()`
- [x] 13.2 A key behind Face ID, `libreios-device-key`, with the functions, answers and errors of `libredroid-device-key.h`, so that one program needs little `#ifdef`; use the Keychain and the Secure Enclave, no cipher of our own; check in the sim sealing, opening, a refused face, a closed question, damaged bytes and a lost key
- [ ] 13.3 Try 13.2 on the phone: Face ID, the passcode instead, and a phone where the passcode was removed
- [x] 13.4 `libreios_request_permission_async()`, as in LibreDroid, for the camera and the microphone; its sentence for iOS, `app.camera` or `app.microphone`, is what declares one, so there is no list `permissions`; check allow, refuse, and a name that the file does not have
- [x] 13.5 `libreios release` and a `release` section: an `.ipa` signed for distribution, without debug entitlements; passwords and keys stay out of the project file and the log (needs the owner's distribution certificate)
- [x] 13.6 A documented way to publish: App Store Connect or TestFlight, with the privacy manifest that Apple asks for, and what the licences of the app and its libraries (AGPL, LGPL) mean for the App Store
- [ ] 13.7 GStreamer, libdex and libpq: add each one when a program needs it, not before
