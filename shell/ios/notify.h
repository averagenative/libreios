/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* notify.h - what the person does with the program's notifications */

#ifndef LI_NOTIFY_H
#define LI_NOTIFY_H

#import <UIKit/UIKit.h>

/* Call it before the app has finished launching: iOS tells then which
 * notification started the app. */
void li_notify_install(void);

/* @library, from li_program_open(), gets the notifications that were touched,
 * once its application runs. */
void li_notify_set_library(void *library);

/* What iOS tells the app delegate about push: the token or why there is none,
 * and a message that may come in the background. */
void li_notify_token(NSData *token, NSError *error);
void li_notify_message(NSDictionary *info, void (^done)(UIBackgroundFetchResult));

#endif /* LI_NOTIFY_H */
