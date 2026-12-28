/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* notify.h - what the person does with the program's notifications */

#ifndef LI_NOTIFY_H
#define LI_NOTIFY_H

/* Call it before the app has finished launching: iOS tells then which
 * notification started the app. */
void li_notify_install(void);

/* @library, from li_program_open(), gets the notifications that were touched,
 * once its application runs. */
void li_notify_set_library(void *library);

#endif /* LI_NOTIFY_H */
