# libreios - C programs on GLib as iOS apps
# Copyright (C) 2026 Ben Doty
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# Run toolchain/build.sh first: it builds the GLib and libyaml that this uses.

VERSION = 0.1.0
LIBREIOS_HOME ?= $(HOME)/.local/share/libreios
PC = PKG_CONFIG_LIBDIR=$(LIBREIOS_HOME)/prefix/host/lib/pkgconfig pkg-config --static
CFLAGS = -std=gnu89 -O2 -g -Wall -Wextra -Wshadow -Wmissing-prototypes -Wstrict-prototypes \
	-DLIBREIOS_VERSION=\"$(VERSION)\" -DLIBREIOS_SHELL=\"$(CURDIR)/shell\" -DYAML_DECLARE_STATIC \
	$(shell $(PC) --cflags glib-2.0 yaml-0.1 | sed 's/-I/-isystem /g')
LIBS = $(shell $(PC) --libs glib-2.0 yaml-0.1)
LIB_SRC = src/li-config.c src/li-build.c

all: build/libreios

build/libreios: src/main.c $(LIB_SRC) $(wildcard src/*.h) Makefile
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ src/main.c $(LIB_SRC) $(LIBS)

build/test-libreios: tests/test-libreios.c $(LIB_SRC) $(wildcard src/*.h) Makefile
	@mkdir -p build
	$(CC) $(CFLAGS) -Isrc -o $@ tests/test-libreios.c $(LIB_SRC) $(LIBS)

test: build/test-libreios
	build/test-libreios

clean:
	rm -rf build

.PHONY: all test clean
