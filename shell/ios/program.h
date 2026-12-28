/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* program.h - the program in the app: its directories and its main() */

#ifndef LI_PROGRAM_H
#define LI_PROGRAM_H

#import <UIKit/UIKit.h>

typedef int (*LiMainFunc)(int argc, char **argv);

/* Make the program's directories and name them in its environment.
 * Returns: the directory that holds data, config and state */
NSString *li_program_set_directories(void);

/* Open Frameworks/Program.framework. @handle, which can be NULL, gets the
 * library for dlsym(). Returns: its main(), or NULL with a line in the log */
LiMainFunc li_program_open(void **handle);

/* The colour "#RRGGBB", or that of the system. */
UIColor *li_color_from_hex(NSString *text);

#endif /* LI_PROGRAM_H */
