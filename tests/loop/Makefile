# SPDX-License-Identifier: AGPL-3.0-or-later
WARN = -Wall -Wextra -Wno-unused-parameter
GLIB = $(shell pkg-config --cflags gio-2.0 gio-unix-2.0)
LIBS = $(shell pkg-config --libs gio-2.0 gio-unix-2.0) -framework Foundation -framework UIKit -framework QuartzCore

build/looptest: looptest.c ui.m ui.h
	@mkdir -p build
	$(CC) $(WARN) -std=gnu89 $(GLIB) -c -o build/looptest.o looptest.c
	$(CC) $(WARN) -fobjc-arc $(GLIB) -c -o build/ui.o ui.m
	$(CC) -fobjc-arc -o $@ build/looptest.o build/ui.o $(LIBS)
