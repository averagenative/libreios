/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* libreios-tls.h - TLS for GIO (and so for libsoup) on iOS
 *
 * GIO finds its TLS backend in a directory of modules, and an iOS app has
 * none: the toolchain has glib-networking as a static library, and
 * libreios_tls_init() registers it. iOS gives no list of the authorities
 * that it trusts, so the app carries Mozilla's (cacert.pem), and the shell
 * names it in SSL_CERT_FILE. Use pkg-config's "gioopenssl" to link.
 */

#ifndef LIBREIOS_TLS_H
#define LIBREIOS_TLS_H

#include <gio/gio.h>

/* glib-networking's OpenSSL module; NULL: it is linked, not loaded */
extern void g_io_openssl_load(GIOModule *module);

/**
 * libreios_tls_init:
 * @error: return location for a #GError
 *
 * Call it once in main(), before the first connection. A GTK app need not:
 * it is enough to link "libreios-tls".
 *
 * Returns: %FALSE when the certificates cannot be read; each TLS
 *   connection then fails, none is unverified
 */
static gboolean G_GNUC_UNUSED
libreios_tls_init(GError **error)
{
	const gchar *path = g_getenv("SSL_CERT_FILE");
	GTlsDatabase *database;

	/* the shell of a GTK app has done it before main() */
	if (g_type_from_name("GTlsBackendOpenssl") != 0)
		return TRUE;
	g_io_openssl_load(NULL);
	if (path == NULL || *path == '\0') {
		g_set_error_literal(error, G_TLS_ERROR, G_TLS_ERROR_UNAVAILABLE, "SSL_CERT_FILE is not set");
		return FALSE;
	}
	database = g_tls_file_database_new(path, error);
	if (database == NULL)
		return FALSE;
	g_tls_backend_set_default_database(g_tls_backend_get_default(), database);
	g_object_unref(database);
	return TRUE;
}

#endif /* LIBREIOS_TLS_H */
