/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

#include <glib/gstdio.h>
#include "li-build.h"

#include <string.h>

#define APP "app: {name: 'A & B', id: org.example.app, version: 1.2.3}\n"
#define LOCAL APP "mode: local\nbuild: {system: make, target: out/app}\nweb: {port: 8470, args: ['{port}', '<x>']}\n"
#define GTK APP "kind: gtk\nbuild: {system: make, target: out/app}\n"

static LiConfig *
load(
	const gchar	*text,
	GError		**error
)
{
	return li_config_load_from_data(text, strlen(text), "/base", error);
}

static void
test_local(void)
{
	GError *error = NULL;
	LiConfig *config = load(LOCAL "assets: [data]\n", &error);

	g_assert_no_error(error);
	g_assert_cmpuint(config->port, ==, 8470);
	g_assert_cmpstr(config->target, ==, "out/app");
	g_assert_cmpstr(g_ptr_array_index(config->assets, 0), ==, "/base/data");
	g_assert_cmpstr(config->path, ==, "/");
	li_config_free(config);
}

/* a file named without its folder, as in "-c other.yaml" */
static void
test_plain_name(void)
{
	GError *error = NULL;
	LiConfig *config;
	gchar *folder = g_dir_make_tmp("libreios-XXXXXX", &error);
	gchar *before = g_get_current_dir();
	gchar *here;
	gchar *data;

	g_assert_no_error(error);
	g_assert_cmpint(g_chdir(folder), ==, 0);
	here = g_get_current_dir();
	data = g_build_filename(here, "data", NULL);
	g_assert_true(g_file_set_contents("other.yaml", LOCAL "assets: [data]\n", -1, &error));
	config = li_config_load("other.yaml", &error);
	g_assert_no_error(error);
	g_assert_cmpstr(g_ptr_array_index(config->assets, 0), ==, data);
	li_config_free(config);
	g_remove("other.yaml");
	g_assert_cmpint(g_chdir(before), ==, 0);
	g_rmdir(folder);
	g_free(data);
	g_free(here);
	g_free(before);
	g_free(folder);
}

static void
test_kind(void)
{
	GError *error = NULL;
	LiConfig *config = load(LOCAL, &error);
	gchar *text;

	g_assert_no_error(error);
	g_assert_cmpint(config->kind, ==, LI_KIND_WEB);
	li_config_free(config);
	config = load("kind: web\n" LOCAL, &error);
	g_assert_no_error(error);
	g_assert_cmpint(config->kind, ==, LI_KIND_WEB);
	li_config_free(config);
	config = load(GTK "mode: local\n", &error);
	g_assert_no_error(error);
	g_assert_cmpint(config->kind, ==, LI_KIND_GTK);
	/* a GTK app loads no page */
	text = li_info_plist(config, "iphonesimulator-x86_64");
	g_assert_null(strstr(text, "NSAppTransportSecurity"));
	g_free(text);
	text = li_settings_plist(config);
	g_assert_nonnull(strstr(text, "<key>program</key><string>app</string>"));
	g_assert_null(strstr(text, "port"));
	g_free(text);
	li_config_free(config);
}

static void
test_orientation(void)
{
	GError *error = NULL;
	LiConfig *config = load(GTK, &error);
	gchar *text;

	g_assert_no_error(error);
	text = li_info_plist(config, "iphonesimulator-x86_64");
	g_assert_nonnull(strstr(text, "OrientationPortrait<"));
	g_assert_nonnull(strstr(text, "OrientationLandscapeLeft<"));
	g_assert_null(strstr(text, "UIRequiresFullScreen"));
	g_free(text);
	li_config_free(config);
	config = load("app: {name: A, id: org.example.app, version: 1.2.3, orientation: portrait, languages: [de, zh_CN, pt_BR]}\n"
		"kind: gtk\nbuild: {system: make, target: out/app}\n", &error);
	g_assert_no_error(error);
	text = li_info_plist(config, "iphonesimulator-x86_64");
	g_assert_nonnull(strstr(text, "OrientationPortrait<"));
	g_assert_null(strstr(text, "OrientationLandscape"));
	g_assert_nonnull(strstr(text, "UIRequiresFullScreen"));
	g_assert_nonnull(strstr(text, "<string>en</string><string>de</string><string>zh-Hans</string><string>pt-BR</string>"));
	g_free(text);
	li_config_free(config);
}

static void
test_refused(void)
{
	static const struct {
		const gchar *text;
		const gchar *message;
	} cases[] = {
		{ APP "mode: local\n", "build needs" },
		{ "app: {name: A, id: org.example.app, version: 1.2.3, orientation: up}\n", "portrait or landscape" },
		{ "app: {name: A, id: org.example.app, version: 1.2.3, languages: [German]}\n", "like de" },
		{ LOCAL "colour: red\n", "unknown key: colour" },
		{ LOCAL "server: {address: 'https://x.org'}\n", "only for mode: server" },
		{ APP "mode: server\nserver: {address: 'http://x.org'}\n", "https://" },
		{ APP "mode: server\nweb: {port: 8000}\n", "has no program" },
		{ APP "mode: other\n", "local or server" },
		{ APP "mode: local\nbuild: {system: make, target: ../x}\nweb: {port: 8000}\n", "path in the build" },
		{ APP "mode: local\nbuild: {system: make, target: x}\nweb: {port: 80}\n", "1024" },
		{ APP "mode: server\nsigning: {identity: me}\n", "identity and profile" },
		{ APP "mode: server\nrelease: {identity: me}\n", "release needs identity and profile" },
		{ "app: {name: B, id: org.x.b, version: 1.0.0, build: one}\nmode: server\n", "app.build" },
		{ "app: {name: B, id: org.x.b, version: 1.0.0, encryption: none}\nmode: server\n", "app.encryption" },
		{ "app: {name: A, id: 'a b.c', version: 1.0.0}\nmode: server\n", "app.id" },
		{ "app: {name: A, id: a.b, version: '1'}\nmode: server\n", "app.version" },
		{ APP "kind: qt\n", "web or gtk" },
		{ GTK "web: {port: 8000}\n", "web is only for kind: web" },
		{ "web: {path: /x}\n" GTK, "web is only for kind: web" },
		{ GTK "web: {}\n", "web is only for kind: web" },
		{ GTK "mode: server\n", "mode: server is only for kind: web" },
		{ GTK "server: {prompt: Where}\n", "only for mode: server" },
		{ APP "kind: gtk\n", "build needs" },
		{ "app: {name: A, id: a.b, version: 1.0.0, group: a.b}\nkind: gtk\nbuild: {system: make, target: x}\n", "group.org" },
		{ "app: {name: A, id: a.b, version: 1.0.0, push: development, group: group.a, push_helper: a.c}\nkind: gtk\nbuild: {system: make, target: x}\n", "a.b.notify" },
		{ "app: {name: A, id: a.b, version: 1.0.0, push: development, push_helper: a.b.n}\nkind: gtk\nbuild: {system: make, target: x}\n", "app.group" },
		{ "app: {name: A, id: a.b, version: 1.0.0, push: development, group: group.a, push_helper: a.b.n}\n"
			"signing: {identity: me, profile: p}\nkind: gtk\nbuild: {system: make, target: x}\n", "signing.push_helper_profile" },
		{ "", "no keys" }
	};
	guint i;

	for (i = 0; i < G_N_ELEMENTS(cases); i++) {
		GError *error = NULL;

		g_assert_null(load(cases[i].text, &error));
		g_assert_error(error, LI_CONFIG_ERROR, LI_CONFIG_ERROR_INVALID);
		if (strstr(error->message, cases[i].message) == NULL)
			g_error("case %u: \"%s\" has no \"%s\"", i, error->message, cases[i].message);
		g_error_free(error);
	}
}

static void
test_plists(void)
{
	LiConfig *local = load(LOCAL, NULL);
	LiConfig *face = load("app: {name: F, id: org.x.f, version: 1.0.0, encryption: exempt, face_id: 'Open <it>', microphone: Notes, camera: Codes}\n"
		"mode: server\n", NULL);
	LiConfig *windows = load("app: {name: W, id: org.x.w, version: 1.0.0, windows: several, push: development, encryption: 1a2b3c4d-0000}\n"
		"kind: gtk\nbuild: {system: meson, target: w}\n", NULL);
	LiConfig *server = load(APP "mode: server\nserver: {address: 'https://x.org'}\n", NULL);
	gchar *text = li_info_plist(local, "iphonesimulator-x86_64");

	g_assert_nonnull(strstr(text, "A &amp; B"));
	g_assert_nonnull(strstr(text, "NSAllowsLocalNetworking"));
	g_assert_nonnull(strstr(text, "iPhoneSimulator"));
	g_assert_null(strstr(text, "NSFaceIDUsageDescription"));
	g_assert_null(strstr(text, "ITS"));
	g_assert_null(strstr(text, "NSMicrophoneUsageDescription"));
	g_assert_null(strstr(text, "NSCameraUsageDescription"));
	g_free(text);
	text = li_settings_plist(local);
	g_assert_nonnull(strstr(text, "<string>&lt;x&gt;</string>"));
	g_free(text);
	/* an app of a server never allows plain http */
	text = li_info_plist(server, "iphoneos-arm64");
	g_assert_null(strstr(text, "NSAppTransportSecurity"));
	g_free(text);
	text = li_settings_plist(server);
	g_assert_nonnull(strstr(text, "https://x.org"));
	g_assert_null(strstr(text, "port"));
	g_free(text);
	text = li_info_plist(face, "iphoneos-arm64");
	g_assert_nonnull(strstr(text, "<key>NSFaceIDUsageDescription</key><string>Open &lt;it&gt;</string>"));
	g_assert_nonnull(strstr(text, "<key>NSMicrophoneUsageDescription</key><string>Notes</string>"));
	g_assert_nonnull(strstr(text, "<key>ITSAppUsesNonExemptEncryption</key><false/>"));
	g_assert_null(strstr(text, "ITSEncryptionExportComplianceCode"));
	g_assert_nonnull(strstr(text, "<key>NSCameraUsageDescription</key><string>Codes</string>"));
	g_free(text);
	g_assert_null(strstr(text = li_info_plist(local, "iphoneos-arm64"), "UIApplicationSceneManifest"));
	g_free(text);
	g_assert_nonnull(strstr(text = li_info_plist(windows, "iphoneos-arm64"), "MultipleScenes</key><true/>"));
	g_free(text);
	g_assert_nonnull(strstr(text = li_info_plist(windows, "iphoneos-arm64"), "remote-notification"));
	g_assert_nonnull(strstr(text, "<key>ITSAppUsesNonExemptEncryption</key><true/>"));
	g_assert_nonnull(strstr(text, "<key>ITSEncryptionExportComplianceCode</key><string>1a2b3c4d-0000</string>"));
	g_free(text);
	g_assert_null(strstr(text = li_info_plist(face, "iphoneos-arm64"), "remote-notification"));
	g_free(text);
	li_config_free(windows);
	li_config_free(face);
	li_config_free(server);
	li_config_free(local);
}

int
main(
	int	argc,
	char	**argv
)
{
	g_test_init(&argc, &argv, NULL);
	g_test_add_func("/config/local", test_local);
	g_test_add_func("/config/kind", test_kind);
	g_test_add_func("/config/orientation", test_orientation);
	g_test_add_func("/config/refused", test_refused);
	g_test_add_func("/config/plain-name", test_plain_name);
	g_test_add_func("/plists", test_plists);
	return g_test_run();
}
