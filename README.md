# LibreiOS

LibreiOS makes an iOS app from a C program on GLib and GObject.

It is an early version. It runs in the iOS simulator; nothing has been
tested on a real iPhone yet, and there is no release.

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

There is no Xcode project to maintain. GTK is not supported.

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
- Before a program uses Face ID, say what for in `app.face_id`, one sentence.
- iOS stops an app in the background, and its program with it.

## Planned: GTK apps

LibreDroid packs GTK apps because GTK has an Android backend. It has none for
iOS, so that part has to be written first. A small test decides whether it goes
on: one GTK window with a button and a text box, in the simulator. After that
come drawing with Metal, touch, the keyboard with autocorrect, the clipboard,
file and photo pickers, and VoiceOver, best done in GTK itself.

## Licence

AGPL-3.0-or-later; see `LICENSE`. Each library that the toolchain builds has
its own licence. The AGPL is widely held to conflict with the terms of the App
Store: to publish there, get written permission from every copyright holder
first, LibreDroid's author included.
