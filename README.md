# LibreiOS

LibreiOS makes an iOS app from a C program on GLib and GObject.

It is an early version, and there is no release. Web apps run in the iOS
simulator and on an iPhone. GTK apps are new: they are tested in the simulator,
and the demo starts on an iPhone.

## Credit

**LibreiOS exists because of [LibreDroid](https://git.mcgoaty.com/ben/libredroid)
by Ben Doty**, which does the same job for Android. LibreDroid is our guide:
its principles, its design and parts of its code are the base of this project.

From LibreDroid come:

- the idea: one command and one small YAML file turn an ordinary C program
  into an app, with a small shell that every app shares;
- the web app model: the program serves its page on 127.0.0.1, and the shell
  shows it;
- the toolchain: a Meson superproject of pinned libraries, with most of its
  wraps, build definitions and patches;
- the approach to TLS in a static build.

The code that comes from LibreDroid is Copyright (C) 2026 Ben Doty and stays
under its licence, the AGPL-3.0-or-later. LibreiOS is a separate project:
please report its bugs here, not to LibreDroid.

## What it does

- **Local apps** (`mode: local`). The program is an ordinary C program with a
  `main()` that serves a web page on 127.0.0.1. LibreiOS links it into the
  app; the shell starts it and shows its page.
- **Server apps** (`mode: server`). The app shows a server that the person
  runs, over https. There is no program in it.

- **GTK apps** (`kind: gtk`). An ordinary GTK 4 program, drawn by GTK itself.
  See [GTK apps](#gtk-apps).

There is no Xcode project to maintain.

## Install

You need a Mac with Xcode 26 and an iOS simulator, and from Homebrew:

```sh
brew install make pkgconf
```

Then build the libraries (this takes a while the first time) and the command:

```sh
toolchain/build.sh
make
make test
```

The libraries go to `~/.local/share/libreios`; set `LIBREIOS_HOME` to change it.

## Try it

Start a simulator, then:

```sh
build/libreios run examples/hello
```

`examples/hello` is a C program of one file. Its `libreios.yaml`:

```yaml
app:
  name: Hello C
  id: org.libreios.hello
  version: 0.1.0
mode: local
build:
  system: make
  target: build/hello
web:
  port: 8471
  args: ['{port}']
```

`examples/axis-portal` is a server app: the request portal of
[Axis](https://github.com/averagenative/axis).

## Port a program

- A make build gets `CC`, `AR` and `IOS=1`, and a `pkg-config` that knows only
  the libraries for iOS. The build runs in a copy of the files that git tracks.
- The program must listen on 127.0.0.1, and it cannot start other programs:
  iOS has no `fork()` for apps.
- For TLS in GIO or libsoup, link `libreios-tls` (pkg-config) and call
  `libreios_tls_init()` from `<libreios-tls.h>` first in `main()`.
- When the program prints its address, with a login token for example, set
  `web.open: printed`. The shell opens that address and keeps it out of the log.
- GTK's own texts are in English unless `app.languages` lists more languages, as
  `[de, pt_BR, zh_CN]`. Those that the program's
  Meson build makes with `i18n.gettext()` come along; that needs `msgfmt`.
- An app turns with the phone. To keep one direction, set `app.orientation` to
  `portrait` or `landscape`.
- On an iPad, `app.windows: several` gives each main window of a GTK program an
  iPad window of its own. Without it they lie over each other, as on a phone.
- A program of a Linux desktop often needs no change in its C code. GNOME Text
  Editor needed two lines in its build files, and its libraries in
  `subprojects/`. What the project installs in `share/`, its settings for
  example, goes into the app.
- A GTK program can open the files that somebody picked again after a new start,
  by their path. GTK keeps the access to the last 100.
- To ask for the camera or the microphone, link `libreios` (pkg-config), see
  `<libreios.h>`, and say what for in `app.camera` or `app.microphone`, one
  sentence. The functions are those of LibreDroid's `libredroid.h`.
- To record sound, link `libreios-record` (pkg-config), see
  `<libreios-record.h>`, and say what for in `app.microphone`, one sentence.
- To play Matroska, WebM, AVI, Ogg and other files that iOS cannot, link
  `libreios-media` (pkg-config): in Meson `dependency('libreios-media', required:
  false)`. `GtkVideo` and `GtkMediaFile` then play them, and the program stays as
  it is. A program without GTK calls `<libreios-media.h>`. It adds about 8 MB, with
  FFmpeg (LGPL-2.1-or-later) and dav1d, plays files and not addresses, and shows no
  subtitles.
- To get messages of a server, link `libreios-push` (pkg-config), see
  `<libreios-push.h>`, and set `app.push` to `development` or `production`. The
  App ID and the provisioning profile need push as well. `examples/push-demo` has
  a script, `send`, that sends one through Apple.
- To write the text of a message on the phone, so that neither the server nor
  Apple reads it, define `libreios_push_helper()` of `<libreios-push.h>`. Set
  `app.push_helper` to the id of the helper (that of the app and one more word)
  and `app.group` to an App Group. Both App IDs need the group, and the helper a
  provisioning profile of its own: `signing.push_helper_profile`, and
  `release.push_helper_profile` for a release. iOS starts a helper only for a
  message from Apple with `"mutable-content": 1`, not for `simctl push`.
- To keep a secret that only Face ID, Touch ID or the passcode opens, link
  `libreios-device-key` (pkg-config), see `<libreios-device-key.h>`, and say
  what for in `app.face_id`, one sentence. The functions are those of
  LibreDroid's `libredroid-device-key.h`.
- iOS stops an app in the background, and its program with it.

## A release

`libreios release` makes an `.ipa` for TestFlight and the App Store:

```yaml
app:
  build: 7              # optional; each upload of one version needs another
release:
  identity: "Apple Distribution"
  profile: App.mobileprovision
```

Both come from the developer site of Apple. The private key stays in the
keychain of the Mac: `identity` is only the name of the certificate. The command
refuses a development profile, which would let a debugger into the app, and one
that has expired. Keep a file with your names and profiles out of a public
repository, and choose it with `-c FILE`.

Send the `.ipa` with Apple's app Transporter, after you made the app in App
Store Connect. TestFlight then gives it to testers.

**Privacy.** Apple wants a [reason](https://developer.apple.com/documentation/bundleresources/describing-use-of-required-reason-api)
for some functions. LibreiOS writes a `PrivacyInfo.xcprivacy` with those of its
libraries and shell: dates of files, timers, and settings. It says that the app
collects nothing. When yours does, or when `libreios release` tells you that the
program can ask for the free space of the disk, copy the file out of the app, add
what is true for your program, and name it in `app.privacy`.

**Encryption.** App Store Connect asks about it after each upload, and testers do
not get the build before you answer. Once you know the answer, put it in the file
with `app.encryption`. `exempt` says that Apple wants no documents from you; that
can depend on the countries where you offer the app, France above all. If Apple
did check documents, write the code that it gave you. You make this statement,
not LibreiOS: read [what Apple says](https://developer.apple.com/documentation/security/complying-with-encryption-export-regulations)
first.

**Licences.** This is no legal advice.

- LibreiOS is under the AGPL, and its shell is a part of each app. The AGPL
  allows no further restrictions, and the terms of the App Store have some: see
  what the FSF said [about GNU Go](https://www.fsf.org/news/2010-05-app-store-compliance).
  Ask every copyright holder for a written permission, an "additional
  permission" of section 7 of the licence, before you publish: those of your
  program, of LibreiOS and of LibreDroid.
- GTK, GLib and others are under the LGPL and linked into the app. Offer the
  source, and what somebody needs to link the program with a changed library.
- To run a program only on your own phone is no distribution.

## GTK apps

GTK has no backend for iOS, so LibreiOS brings one, for GTK 4.24. The program
stays as it is, with its own `main()` and Meson build:

```yaml
app:
  name: GTK demo
  id: org.libreios.gtkdemo
  version: 0.1.0
kind: gtk
build:
  system: meson
  target: gtk-demo
```

```sh
build/libreios run examples/gtk-demo
```

What works, tested in the simulator:

- taps, drags and flicks; menus and dialogs
- the on-screen keyboard, with autocorrect, and Japanese and Chinese typing
- the field with the cursor stays above the keyboard
- `GtkFileDialog` with the file picker of iOS, for opening, saving and folders;
  a dialog with a filter for images only shows the photos, with no question for
  permission
- dark mode, more contrast, text size, reduced motion, and right-to-left layout
  for languages that need it, as they are set on the phone
- links, and `GtkFileLauncher`, which shows the file with a button to share it
- selecting with two taps or by holding, and cut, copy and paste from the menu of
  iOS, also of pictures and files, to and from other apps
- `GtkPrintOperation` and `GtkPrintDialog`, with the print dialog of iOS
- gestures with several fingers, as `GtkGestureZoom` for a pinch
- drag and drop, in a program and to and from other apps: hold a `GtkDragSource`
  until it lifts
- `GtkVideo` and `GtkMediaFile`, for what iOS can play, as MP4 with H.264. Link
  `libreios-media` for the rest, as Matroska, WebM, AVI and Ogg
- `GNotification`, with its buttons; a touch also starts an app that has ended.
  iOS asks for the permission at the first one
- TLS in GIO: add `dependency('libreios-tls', required: false)` to the program's
  Meson build; its C code stays as it is
- a hardware keyboard, with the shortcuts of GTK and of the program, and on an
  iPad a mouse or trackpad
- turning the phone, the safe area, going to the background and back
- Arabic, Chinese and emoji, in the fonts of iOS
- several windows on an iPad, side by side, with `app.windows: several`
- libadwaita 1.10, with the look of the phone (dark, more contrast), and its
  layouts for narrow and wide screens: `examples/adw-demo`
- drawing with the GPU, through Vulkan on Metal (MoltenVK); GTK falls back to
  Cairo

On an iPhone 12 Pro Max and a 16 Pro Max, the demo's taps, typing, scrolling and
dialog work too, and its long list scrolls at a steady 60 frames a second. On the
12, so do copy and paste of text, the pickers for files, folders and photos,
links, notifications, and messages of a server.

What does not, or is not tested yet:

- copying pictures and files on a real iPhone, and windows on a real iPad
- dictation
- the pickers with iCloud Drive
- VoiceOver by ear: the names, kinds, places and texts of the controls reach iOS,
  but nobody has listened to it yet
- video and recording during a phone call, and with the silent switch

VoiceOver needs AccessKit, which is written in Rust: install rustup and the target
that `toolchain/build.sh` names, before the first build. Without it, GTK apps work
but are silent.

iOS asks before the app gets what another app copied, except for a paste from the
menu of a text.

GTK and iOS share the main thread. A program that blocks it, or runs a private
`GMainContext` on it, freezes the app.

The plan is in `openspec/changes/gtk-support`. Part of the backend comes from
[gtk!10910](https://gitlab.gnome.org/GNOME/gtk/-/merge_requests/10910) by
taozuhong; the files say which.

## Tests

`make test` checks the command. `make ui-test SIMULATOR=<udid>` touches apps in
a simulator; `tests/ios/README.md` has the details, and `tests/ios/gtk` the
steps for the GTK demo.

## Licence

AGPL-3.0-or-later; see `LICENSE`. The GTK backend is
LGPL-2.1-or-later, as GTK is. Each library that the toolchain builds has
its own licence. The AGPL is widely held to conflict with the terms of the App
Store: to publish there, get written permission from every copyright holder
first, LibreDroid's author included.
