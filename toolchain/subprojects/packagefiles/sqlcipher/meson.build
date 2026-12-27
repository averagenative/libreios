# libredroid - GLib, GObject and GTK programs as Android apps
# Copyright (C) 2026 Ben Doty
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# SQLCipher ships no amalgamation. amalgamation.sh makes sqlite3.c with
# SQLCipher's own configure and make, for this PC; the NDK then compiles
# it. The library has its own name and header directory, as in the Linux
# distributions, so it can be next to the plain SQLite.

project('sqlcipher', 'c', version: '4.22.0', license: 'BSD-3-Clause', meson_version: '>= 1.1')

amalgamation = custom_target('amalgamation',
  output: ['sqlite3.c', 'sqlite3.h', 'sqlite3ext.h'],
  command: [
    find_program('amalgamation.sh'),
    meson.current_source_dir(), '@OUTDIR@', '@PRIVATE_DIR@',
  ],
  install: true,
  install_dir: [
    false,
    get_option('includedir') / 'sqlcipher',
    get_option('includedir') / 'sqlcipher',
  ],
)

cc = meson.get_compiler('c')
crypto_dep = dependency('libcrypto')
libsqlcipher = library('sqlcipher',
  amalgamation[0], amalgamation[1],
  c_args: [
    '-DSQLITE_HAS_CODEC',
    '-DSQLITE_EXTRA_INIT=sqlcipher_extra_init',
    '-DSQLITE_EXTRA_SHUTDOWN=sqlcipher_extra_shutdown',
    '-DSQLITE_TEMP_STORE=2',
    '-DSQLITE_THREADSAFE=1',
    '-DSQLITE_ENABLE_FTS3',
    '-DSQLITE_ENABLE_FTS4',
    '-DSQLITE_ENABLE_FTS5',
    '-DSQLITE_ENABLE_RTREE',
    '-DSQLITE_ENABLE_COLUMN_METADATA',
    '-DSQLITE_ENABLE_UNLOCK_NOTIFY',
    '-DHAVE_USLEEP=1',
  ],
  # log: on Android, SQLCipher's messages go to the Android log
  dependencies: [
    crypto_dep, cc.find_library('m', required: false), dependency('threads'), dependency('dl'),
    cc.find_library('log', required: host_machine.system() == 'android'),
  ],
  install: true,
)
import('pkgconfig').generate(libsqlcipher,
  name: 'SQLCipher',
  filebase: 'sqlcipher',
  description: 'SQL database engine with encryption',
  subdirs: 'sqlcipher',
  # sqlite3.h declares sqlite3_key() only with it
  extra_cflags: '-DSQLITE_HAS_CODEC',
)
sqlcipher_dep = declare_dependency(
  link_with: libsqlcipher,
  sources: amalgamation[1],
)
