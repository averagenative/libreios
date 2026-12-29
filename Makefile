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

build/test-wordexp: tests/test-wordexp.c shell/c/compat/wordexp.h Makefile
	@mkdir -p build
	$(CC) $(CFLAGS) -o $@ tests/test-wordexp.c $(LIBS)

test: build/test-libreios build/test-wordexp
	build/test-libreios
	build/test-wordexp

# tests that touch apps in a simulator, see tests/ios/README.md
ui-test: build/libreios
	@test -n "$(SIMULATOR)" || { echo "usage: make ui-test SIMULATOR=<udid>" >&2; exit 2; }
	xcrun simctl bootstatus $(SIMULATOR) -b >/dev/null
	build/libreios run -s $(SIMULATOR) examples/hello
	tests/ios/run -s $(SIMULATOR) tests/ios/*.steps
	@echo "this one must fail:"
	! tests/ios/run -s $(SIMULATOR) tests/ios/broken/state.steps >build/broken.out
	grep '^FAIL state.steps:6: expect state.touches = 2' build/broken.out

clean:
	rm -rf build

.PHONY: all test ui-test clean
