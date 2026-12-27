# libredroid - GLib, GObject and GTK programs as Android apps
# Copyright (C) 2026 Ben Doty
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# cmark builds with CMake only; this builds its library (not the program)
# with Meson, for the toolchain superproject.

project('cmark', 'c', version: '0.31.1', license: 'BSD-2-Clause', meson_version: '>= 1.1')

version = meson.project_version().split('.')
conf = configuration_data()
conf.set('PROJECT_VERSION_MAJOR', version[0])
conf.set('PROJECT_VERSION_MINOR', version[1])
conf.set('PROJECT_VERSION_PATCH', version[2])
version_h = configure_file(
  input: 'src/cmark_version.h.in',
  output: 'cmark_version.h',
  configuration: conf,
  install_dir: get_option('includedir'),
)

# what CMake's generate_export_header() writes for GCC and clang
export_h = configure_file(
  output: 'cmark_export.h',
  configuration: {
    'CMARK_EXPORT': '__attribute__((visibility("default")))',
    'CMARK_NO_EXPORT': '__attribute__((visibility("hidden")))',
  },
  macro_name: 'CMARK_EXPORT_H',
  install_dir: get_option('includedir'),
)

libcmark = library('cmark',
  'src/blocks.c', 'src/buffer.c', 'src/cmark.c', 'src/cmark_ctype.c',
  'src/commonmark.c', 'src/houdini_href_e.c', 'src/houdini_html_e.c',
  'src/houdini_html_u.c', 'src/html.c', 'src/inlines.c', 'src/iterator.c',
  'src/latex.c', 'src/man.c', 'src/node.c', 'src/references.c',
  'src/render.c', 'src/scanners.c', 'src/utf8.c', 'src/xml.c',
  include_directories: include_directories('.', 'src'),
  gnu_symbol_visibility: 'hidden',
  install: true,
)
install_headers('src/cmark.h')
import('pkgconfig').generate(libcmark,
  name: 'libcmark',
  filebase: 'libcmark',
  description: 'CommonMark parsing, rendering, and manipulation',
)
libcmark_dep = declare_dependency(
  link_with: libcmark,
  include_directories: include_directories('.', 'src'),
)
