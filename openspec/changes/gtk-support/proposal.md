# Proposal

## Why

LibreiOS can only pack programs that serve a web page. Most C programs with a
window use GTK, and LibreDroid already packs those for Android. GTK has no iOS
backend, so today every such program needs a second, web, interface first.

## What Changes

- The toolchain builds GTK 4, libadwaita and what they need, for the simulator
  and for iPhones.
- `libreios.yaml` gets `kind: gtk`, as in LibreDroid. `kind: web` is the
  default, so no existing project changes.
- GTK gets an iOS backend: windows, drawing, touch, the on-screen keyboard, the
  clipboard, and the iPhone's settings such as dark mode.
- GTK's file dialogs, links and notifications use those of iOS.
- VoiceOver can read and use a GTK app.
- A GTK demo app, and tests that touch the real app in the simulator.

- Later groups add video and audio, drag and drop between apps, several windows
  on an iPad, printing and push notifications.

Out of scope: web views inside GTK, since WebKitGTK does not run on iOS, and
moving any existing app to GTK.

## Capabilities

### New Capabilities

- `gtk-toolchain`: which libraries a GTK app can link, and how they are built
- `gtk-apps`: the project file, the program's contract, packing, start, data
  directories, background and end
- `gtk-display`: windows, drawing, sharpness, screen edges, rotation, settings
- `gtk-touch`: fingers, scrolling, long press, mouse and trackpad
- `gtk-text-input`: the on-screen keyboard, autocorrect, other languages,
  hardware keyboards
- `gtk-platform`: clipboard, drag and drop, files, photos, links, printing,
  local and push notifications, TLS
- `gtk-accessibility`: VoiceOver and larger text
- `gtk-media`: video and sound, recording

### Modified Capabilities

None. The project has no specs yet, and web apps keep their behaviour.

## Impact

- `toolchain/`: new pinned libraries, patches, and the backend's source. The
  first build takes longer and uses more disk space.
- `shell/ios/`: a second shell, for GTK apps. `src/`: the new key, and packing
  of schemas and icons.
- New tools on the Mac for the later phases: `glslc`, and Rust for VoiceOver.
- New licences: GTK and most of its libraries are LGPL. An app that links them
  has to offer its source, or what is needed to link it again.
