# gtk-toolchain

## ADDED Requirements

### Requirement: Libraries for GTK apps

The toolchain SHALL build GTK 4, libadwaita and all that they need for each iOS target, from sources with a pinned version and checksum or commit.

#### Scenario: Build for an iPhone

- **WHEN** the toolchain is built for `iphoneos-arm64`
- **THEN** a program for that target can find and link `gtk4` and `libadwaita-1` with pkg-config

#### Scenario: Nothing from the Mac

- **WHEN** Homebrew has its own GTK
- **THEN** the build does not use it

### Requirement: Oldest iOS

The libraries SHALL run on iOS 16.0 and later, and SHALL NOT call a function that iOS 16 lacks without a check.

#### Scenario: A newer call

- **WHEN** a library calls a function that came after iOS 16 without a check
- **THEN** the build stops with an error

### Requirement: Web apps stay independent

A web app SHALL NOT need or contain GTK.

#### Scenario: Web app without GTK

- **WHEN** a web app is built after GTK support is added
- **THEN** its program contains no GTK code and its tests pass as before

### Requirement: Origin and licence

Each added library and each file taken from another project SHALL have its version, licence and origin on record.

#### Scenario: Look up a library

- **WHEN** a person reads the toolchain's list of libraries
- **THEN** they find the version, licence and source of each one

#### Scenario: Reused file

- **WHEN** a person opens a file that was taken from another project
- **THEN** it has its original licence and notices, its origin, and a note that it was changed
