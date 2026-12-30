# libreios - C programs on GLib as iOS apps
# Copyright (C) 2026 Ben Doty
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# The toolchain superproject, from libredroid's. Each library is built from
# its pinned wrap, as a static library: an iOS app then has one program
# and no library to embed and sign.

project('libreios-toolchain', 'c',
  version: '0.1.0',
  license: 'AGPL-3.0-or-later',
  meson_version: '>= 1.9',
  default_options: [
    'default_library=static',
    'buildtype=release',
  ],
)

toolchain_deps = ['glib-2.0', 'gio-2.0', 'gio-unix-2.0', 'gmodule-2.0', 'yaml-0.1', 'json-glib-1.0']
if meson.is_cross_build()
  # GTK first: its own wraps (cairo, harfbuzz, ...) become the ones in use
  toolchain_deps = ['gtk4'] + toolchain_deps
  toolchain_deps += [
    'libadwaita-1',
    'openssl',
    'sqlite3',
    'libxml-2.0',
    'libsoup-3.0',
    'gioopenssl',
    'sqlcipher',
    'libcmark',
    'libqrencode',
    'libsecret-1',
  ]
endif

foreach name : toolchain_deps
  dependency(name)
endforeach

if meson.is_cross_build()
  # data only: the icons that GTK and libadwaita apps name
  subproject('adwaita-icon-theme')

  import('pkgconfig').generate(
    name: 'gioopenssl',
    description: 'The TLS backend of GIO, as a static library',
    version: dependency('gioopenssl').version(),
    requires: ['gio-2.0', 'libssl', 'libcrypto'],
    libraries: ['-L${libdir}/gio/modules', '-lgioopenssl'],
  )
  # what a C program includes to use it
  install_headers('../shell/c/libreios-tls.h', subdir: 'libreios')
  import('pkgconfig').generate(
    name: 'libreios-tls',
    description: 'TLS for GIO in an iOS app',
    version: meson.project_version(),
    subdirs: 'libreios',
    # also for a program that does not call it: the shell of GTK apps does
    libraries: ['-Wl,-u,_g_io_openssl_load'],
    requires: ['gioopenssl'],
  )

  add_languages('objc', native: false)
  record = static_library('libreios-record', '../shell/c/libreios-record.m',
    objc_args: '-fobjc-arc', dependencies: dependency('gio-2.0'), install: true)
  install_headers('../shell/c/libreios-record.h', subdir: 'libreios')
  import('pkgconfig').generate(record,
    name: 'libreios-record',
    description: 'Sound from the microphone in an iOS app',
    subdirs: 'libreios',
    requires: ['gio-2.0'],
    libraries: ['-framework', 'AVFAudio', '-framework', 'UIKit', '-framework', 'Foundation'],
  )

  # FFmpeg, from build.sh: only a program that asks for this library gets it
  codecs = ['libavformat', 'libavcodec', 'libswscale', 'libswresample', 'libavutil']
  codec_deps = []
  foreach name : codecs
    codec_deps += dependency(name)
  endforeach
  media = static_library('libreios-media', '../shell/c/libreios-media.m',
    objc_args: '-fobjc-arc', dependencies: [dependency('glib-2.0')] + codec_deps, install: true)
  install_headers('../shell/c/libreios-media.h', subdir: 'libreios')
  frameworks = []
  foreach name : ['AVFoundation', 'CoreMedia', 'CoreVideo', 'VideoToolbox', 'QuartzCore', 'UIKit', 'Foundation']
    frameworks += ['-framework', name]
  endforeach
  import('pkgconfig').generate(
    name: 'libreios-media',
    description: 'Films and sounds that iOS cannot play, as Matroska and Ogg',
    version: meson.project_version(),
    subdirs: 'libreios',
    requires: ['glib-2.0'] + codecs,
    # also for a program that does not call it: GTK does
    libraries: ['-L${libdir}', '-Wl,-u,_libreios_media_new', '-llibreios-media'] + frameworks,
  )

  permissions = static_library('libreios', '../shell/c/libreios.m',
    objc_args: '-fobjc-arc', dependencies: dependency('gio-2.0'), install: true)
  install_headers('../shell/c/libreios.h', subdir: 'libreios')
  import('pkgconfig').generate(permissions,
    name: 'libreios',
    description: 'The permissions of an iOS app',
    subdirs: 'libreios',
    requires: ['gio-2.0'],
    libraries: ['-framework', 'AVFoundation', '-framework', 'Foundation'],
  )

  device_key = static_library('libreios-device-key', '../shell/c/libreios-device-key.m',
    objc_args: '-fobjc-arc', dependencies: dependency('gio-2.0'), install: true)
  install_headers('../shell/c/libreios-device-key.h', subdir: 'libreios')
  import('pkgconfig').generate(device_key,
    name: 'libreios-device-key',
    description: 'A secret behind Face ID in an iOS app',
    subdirs: 'libreios',
    requires: ['gio-2.0'],
    libraries: ['-framework', 'LocalAuthentication', '-framework', 'Security', '-framework', 'UIKit',
      '-framework', 'Foundation'],
  )

  # what GNOME programs expect of a desktop
  install_data('schemas/org.gnome.desktop.privacy.gschema.xml',
    install_dir: get_option('datadir') / 'glib-2.0' / 'schemas')

  push = static_library('libreios-push', '../shell/c/libreios-push.m',
    objc_args: '-fobjc-arc', dependencies: dependency('gio-2.0'), install: true)
  install_headers('../shell/c/libreios-push.h', subdir: 'libreios')
  import('pkgconfig').generate(push,
    name: 'libreios-push',
    description: 'Messages of a server for an iOS app',
    subdirs: 'libreios',
    requires: ['gio-2.0'],
    libraries: ['-framework', 'UserNotifications', '-framework', 'UIKit', '-framework', 'Foundation'],
  )
endif
