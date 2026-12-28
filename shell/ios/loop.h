/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* loop.h - one thread for the main loop of GLib and that of UIKit */

#ifndef LI_LOOP_H
#define LI_LOOP_H

#include <stdbool.h>

/* Make GLib's default main context run the CFRunLoop of this thread, the
 * main one, while it waits. @program is the library that has GLib inside,
 * from dlopen(). Call it before the program's main().
 * Returns: false when @program does not export GLib */
bool li_loop_install(void *program);

#endif /* LI_LOOP_H */
