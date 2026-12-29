/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* li-build.h - make the .app of a libreios.yaml */

#ifndef LI_BUILD_H
#define LI_BUILD_H

#include "li-config.h"

G_BEGIN_DECLS

/**
 * LiPaths:
 * @source: the directory of the app's project
 * @work: where the build writes
 * @home: the libreios home, with prefix/TARGET
 * @shell: libreios's shell directory
 * @target: such as "iphonesimulator-x86_64"
 */
typedef struct {
	const gchar *source;
	const gchar *work;
	const gchar *home;
	const gchar *shell;
	const gchar *target;
} LiPaths;

const gchar *li_target_sdk(const gchar *target);

const gchar *li_target_triple(const gchar *target);

gchar *li_info_plist(
	const LiConfig	*config,
	const gchar	*target
);

gchar *li_privacy_manifest(void);

gchar *li_settings_plist(const LiConfig *config);

gchar *li_build(
	const LiConfig	*config,
	const LiPaths	*paths,
	GError		**error
);

gchar *li_release(
	LiConfig	*config,
	const LiPaths	*paths,
	GError		**error
);

gboolean li_run(
	const gchar		*dir,
	gchar			**env,
	GError			**error,
	const gchar		*program,
	...
) G_GNUC_NULL_TERMINATED;

G_END_DECLS

#endif /* LI_BUILD_H */
