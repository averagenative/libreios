# gtk-apps

## ADDED Requirements

### Requirement: Project file

`kind: gtk` in `libreios.yaml` SHALL make a GTK app. Without `kind`, the app SHALL be a web app.

#### Scenario: Existing project

- **WHEN** a project file has no `kind`
- **THEN** it builds the same web app as before

#### Scenario: Keys that do not fit

- **WHEN** a file with `kind: gtk` also has a `web` section or `mode: server`
- **THEN** the command stops and names the key

### Requirement: Ordinary program

A GTK program with an exported `main()` that calls `g_application_run()` SHALL start without code for iOS.

#### Scenario: Start

- **WHEN** the person opens the app
- **THEN** `main()` runs once and its first window fills the screen

#### Scenario: No main

- **WHEN** the program has no exported `main()`
- **THEN** the build stops and says so

### Requirement: Quiet when idle

The app SHALL handle GLib sources as soon as they are ready, and SHALL NOT wake up when there is nothing to do.

#### Scenario: Idle app

- **WHEN** an app shows a window that does not change for 10 seconds
- **THEN** it uses less than 1% of one processor core

#### Scenario: Source of the program

- **WHEN** a socket or timer of the program becomes ready while the screen is still
- **THEN** its callback runs without waiting for the next touch or frame

### Requirement: What the app contains

The build SHALL add the GSettings schemas, icons, translations and GResources that the program and its libraries need.

#### Scenario: Settings and icons

- **WHEN** a program uses GSettings and a symbolic icon of the Adwaita theme
- **THEN** both work in the app with no extra configuration

### Requirement: Private, lasting data

The user data and configuration directories SHALL be inside the app's own storage, in a place that iOS does not empty. The cache directory SHALL be one that iOS may empty.

#### Scenario: Data after an update

- **WHEN** the app writes a file in its data directory and is then updated
- **THEN** the file is still there

#### Scenario: Low storage

- **WHEN** iOS frees storage
- **THEN** only the cache can be lost

### Requirement: Background

The app SHALL stop drawing before it goes to the background, and SHALL tell the program through the window's `suspended` property.

#### Scenario: Away and back

- **WHEN** the person leaves the app and comes back
- **THEN** the app was not ended for drawing, the window is drawn anew, and its state is unchanged

#### Scenario: Save in time

- **WHEN** a program saves its state when `suspended` becomes true
- **THEN** iOS lets it finish within the time that it gives apps

### Requirement: End

When `main()` returns, the app SHALL end with its exit status in the log. A failed start SHALL show a message and not an empty screen.

#### Scenario: Quit

- **WHEN** the program calls `g_application_quit()`
- **THEN** the app closes and iOS reports no crash

#### Scenario: Failed start

- **WHEN** `main()` returns before a window was shown
- **THEN** the screen says that the program ended and with which status

### Requirement: Real iPhones

A GTK app SHALL be signed and installed in the same way as a web app.

#### Scenario: Install

- **WHEN** a GTK app is built for `iphoneos-arm64` with `signing`
- **THEN** it installs and starts on a registered iPhone

### Requirement: Release build

A release build SHALL be signed for distribution, and SHALL NOT have the entitlement for debugging.

#### Scenario: Secrets

- **WHEN** a release build is made
- **THEN** no password or key is in the app, in the project file or in the log
