#!/usr/bin/env bash
# libredroid - GLib, GObject and GTK programs as Android apps
# Copyright (C) 2026 Ben Doty
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# amalgamation.sh SOURCE OUTPUT WORK: make sqlite3.c, sqlite3.h and
# sqlite3ext.h of the SQLCipher in SOURCE, in OUTPUT. WORK is a scratch
# directory. All the programs that this compiles run on this PC, so it
# uses the compiler of the PC, never the NDK.

set -euo pipefail

if (($# != 3)); then
	printf 'usage: %s SOURCE OUTPUT WORK\n' "$(basename "$0")" >&2
	exit 2
fi
source=$(cd "$1" && pwd)
output=$(cd "$2" && pwd)
work=$3

rm -rf "$work"
mkdir -p "$work"
cd "$work"
# ninja may run inside a make: its flags and variables are not ours
unset MAKEFLAGS MFLAGS MAKELEVEL CFLAGS CPPFLAGS LDFLAGS AR RANLIB
export CC=cc
"$source/configure" --with-tempstore=yes --disable-tcl --enable-fts5 \
	CFLAGS="-DSQLITE_HAS_CODEC -DSQLITE_EXTRA_INIT=sqlcipher_extra_init -DSQLITE_EXTRA_SHUTDOWN=sqlcipher_extra_shutdown" \
	>configure.log 2>&1 || {
	cat configure.log >&2
	exit 1
}
make sqlite3.c >make.log 2>&1 || {
	cat make.log >&2
	exit 1
}
cp sqlite3.c sqlite3.h "$source/src/sqlite3ext.h" "$output/"
