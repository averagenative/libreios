/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* li-config.h - libreios.yaml, the description of one app */

#ifndef LI_CONFIG_H
#define LI_CONFIG_H

#include <glib.h>

G_BEGIN_DECLS

#define LI_CONFIG_ERROR (li_config_error_quark())

typedef enum {
	LI_CONFIG_ERROR_INVALID
} LiConfigError;

/**
 * LiKind:
 * @LI_KIND_WEB: the app shows web pages
 * @LI_KIND_GTK: the program draws its own windows with GTK
 */
typedef enum {
	LI_KIND_WEB,
	LI_KIND_GTK
} LiKind;

/**
 * LiMode:
 * @LI_MODE_LOCAL: the program runs in the app, on 127.0.0.1
 * @LI_MODE_SERVER: the app shows the person's own server
 */
typedef enum {
	LI_MODE_LOCAL,
	LI_MODE_SERVER
} LiMode;

/* Paths are absolute; string vectors are never NULL. */
typedef struct {
	gchar *name;
	gchar *id;
	gchar *version;
	gchar *icon;		/* nullable: a PNG */
	LiKind kind;
	LiMode mode;
	gboolean has_web;	/* the file has a web section */
	gchar *system;		/* local: "make" or "meson" */
	gchar *target;		/* local: the program */
	GPtrArray *options;	/* local: make arguments or meson options */
	GPtrArray *assets;
	GPtrArray *args;	/* local: "{port}", "{data}" and "{files}" are replaced */
	guint port;		/* local */
	gchar *path;		/* the first page, "/" by default */
	gboolean open_printed;	/* local: open the address that the program prints */
	gchar *address;		/* server, nullable: offered as the address */
	gchar *prompt;		/* server, nullable: asks for the address */
	gchar *background;	/* nullable: "#RRGGBB" */
	GPtrArray *languages;	/* of the translations in the app, as "de" or "pt_BR" */
	gchar *orientation;	/* nullable: "portrait" or "landscape", the only one */
	gchar *windows;		/* nullable: "several" on an iPad */
	gchar *push;		/* nullable: "development" or "production", messages through Apple */
	gchar *group;		/* nullable: the App Group whose files the app and its helper share */
	gchar *push_helper;	/* nullable: the id of the helper that writes the text of a message */
	gchar *camera;		/* nullable: what the program films, a sentence */
	gchar *microphone;	/* nullable: what the program records, a sentence */
	gchar *face_id;		/* nullable: what the program uses Face ID for, a sentence */
	gchar *identity;	/* nullable: signing, for a device */
	gchar *profile;		/* nullable: a .mobileprovision */
	gchar *push_helper_profile;	/* nullable: the same for the helper, which has its own id */
	gchar *release_identity;	/* nullable: the same for "libreios release" */
	gchar *release_profile;
	gchar *release_push_helper_profile;
	gchar *privacy;		/* nullable: a PrivacyInfo.xcprivacy, instead of ours */
	gchar *encryption;	/* nullable: "exempt", or the code of Apple for your documents */
	gchar *build_number;	/* nullable: tells uploads of one version apart */
} LiConfig;

GQuark li_config_error_quark(void);

LiConfig *li_config_load(
	const gchar	*path,
	GError		**error
);

LiConfig *li_config_load_from_data(
	const gchar	*data,
	gsize		 length,
	const gchar	*base_dir,
	GError		**error
);

void li_config_free(LiConfig *config);

G_DEFINE_AUTOPTR_CLEANUP_FUNC(LiConfig, li_config_free)

G_END_DECLS

#endif /* LI_CONFIG_H */
