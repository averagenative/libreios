# libredroid - GLib, GObject and GTK programs as Android apps
# Copyright (C) 2026 Ben Doty
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# libqrencode builds with autotools or CMake; this builds its library
# (not the program) with Meson, for the toolchain superproject.

project('libqrencode', 'c', version: '4.1.1', license: 'LGPL-2.1-or-later', meson_version: '>= 1.1')

version = meson.project_version().split('.')
libqrencode = library('qrencode',
  'qrencode.c', 'qrinput.c', 'bitstream.c', 'qrspec.c', 'rsecc.c',
  'split.c', 'mask.c', 'mqrspec.c', 'mmask.c',
  c_args: [
    '-DHAVE_LIBPTHREAD=1',
    '-DHAVE_STRDUP=1',
    '-DSTATIC_IN_RELEASE=static',
    '-DMAJOR_VERSION=' + version[0],
    '-DMINOR_VERSION=' + version[1],
    '-DMICRO_VERSION=' + version[2],
    '-DVERSION="@0@"'.format(meson.project_version()),
  ],
  dependencies: dependency('threads'),
  install: true,
)
install_headers('qrencode.h')
import('pkgconfig').generate(libqrencode,
  name: 'libqrencode',
  filebase: 'libqrencode',
  description: 'A QR Code encoding library',
)
libqrencode_dep = declare_dependency(
  link_with: libqrencode,
  include_directories: include_directories('.'),
)
