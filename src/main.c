/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* main.c - the command line of libreios */

#include "li-build.h"

#include <sys/utsname.h>

static gchar *target;
static gchar *config_file;
static gchar *simulator;
static gboolean version;

static const GOptionEntry entries[] = {
	{ "target", 't', 0, G_OPTION_ARG_STRING, &target,
	  "iphoneos-arm64, iphonesimulator-x86_64 or iphonesimulator-arm64 (default: this Mac's simulator)", "TARGET" },
	{ "config", 'c', 0, G_OPTION_ARG_FILENAME, &config_file, "read FILE, not DIR/libreios.yaml", "FILE" },
	{ "simulator", 's', 0, G_OPTION_ARG_STRING, &simulator, "run: the simulator (default: booted)", "UDID" },
	{ "version", 0, 0, G_OPTION_ARG_NONE, &version, "print the version", NULL },
	{ NULL, 0, 0, 0, NULL, NULL, NULL }
};

static gchar *
default_target(void)
{
	struct utsname info;

	uname(&info);
	return g_strdup_printf("iphonesimulator-%s", info.machine);
}

int
main(
	int	argc,
	char	**argv
)
{
	GOptionContext *context = g_option_context_new("build|run|release [DIR]");
	GError *error = NULL;
	const gchar *home = g_getenv("LIBREIOS_HOME");
	const gchar *shell = g_getenv("LIBREIOS_SHELL");
	LiConfig *config;
	LiPaths paths;
	gchar *source;
	gchar *app;
	gboolean run, release;

	g_option_context_set_summary(context, "Make an iOS app from a C program on GLib.");
	g_option_context_add_main_entries(context, entries, NULL);
	if (!g_option_context_parse(context, &argc, &argv, &error)) {
		g_printerr("libreios: %s\n", error->message);
		return 2;
	}
	if (version) {
		g_print("libreios %s\n", LIBREIOS_VERSION);
		return 0;
	}
	run = argc >= 2 && g_str_equal(argv[1], "run");
	release = argc >= 2 && g_str_equal(argv[1], "release");
	if (argc < 2 || argc > 3 || (!run && !release && !g_str_equal(argv[1], "build"))) {
		gchar *help = g_option_context_get_help(context, TRUE, NULL);

		g_printerr("%s", help);
		g_free(help);
		return 2;
	}
	if (release && target != NULL) {
		g_printerr("libreios: release is always for iphoneos-arm64\n");
		return 2;
	}
	if (release)
		target = g_strdup("iphoneos-arm64");
	if (target == NULL)
		target = default_target();
	source = g_canonicalize_filename(argc == 3 ? argv[2] : ".", NULL);
	config = li_config_load(config_file != NULL ? config_file :
		g_build_filename(source, "libreios.yaml", NULL), &error);
	if (config == NULL) {
		g_printerr("libreios: %s\n", error->message);
		return 1;
	}
	paths.source = source;
	paths.target = target;
	paths.work = g_build_filename(source, "build", "libreios", target, NULL);
	paths.home = home != NULL ? home : g_build_filename(g_get_home_dir(), ".local", "share", "libreios", NULL);
	paths.shell = shell != NULL ? shell : LIBREIOS_SHELL;
	app = release ? li_release(config, &paths, &error) : li_build(config, &paths, &error);
	if (app == NULL) {
		g_printerr("libreios: %s\n", error->message);
		return 1;
	}
	g_print("%s\n", app);
	if (g_str_equal(target, "iphoneos-arm64") && config->identity == NULL)
		g_printerr("libreios: not signed: a device needs signing.identity and signing.profile\n");
	if (run) {
		const gchar *device = simulator != NULL ? simulator : "booted";

		if (!g_str_has_prefix(target, "iphonesimulator")) {
			g_printerr("libreios: run is for a simulator\n");
			return 1;
		}
		if (!li_run(NULL, NULL, &error, "/usr/bin/xcrun", "simctl", "install", device, app, NULL) ||
		    !li_run(NULL, NULL, &error, "/usr/bin/xcrun", "simctl", "launch", device, config->id, NULL)) {
			g_printerr("libreios: %s\n", error->message);
			return 1;
		}
	}
	return 0;
}
