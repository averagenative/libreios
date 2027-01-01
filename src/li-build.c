/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* li-build.c - make the .app of a libreios.yaml
 *
 * The program becomes Frameworks/Program.framework: a Mach-O library with
 * an exported main(), which the shell opens. All libraries of the toolchain
 * are static, so the program has everything inside. No Xcode project.
 */

#include "li-build.h"

#include <glib/gstdio.h>
#include <string.h>

#define MIN_IOS "16.0"

typedef struct {
	const gchar *target;
	const gchar *sdk;
	const gchar *triple;
	const gchar *platform;
	const gchar *cargo;
} Target;

static const Target targets[] = {
	{ "iphoneos-arm64", "iphoneos", "arm64-apple-ios" MIN_IOS, "iPhoneOS", "aarch64-apple-ios" },
	{ "iphonesimulator-x86_64", "iphonesimulator", "x86_64-apple-ios" MIN_IOS "-simulator",
	  "iPhoneSimulator", "x86_64-apple-ios" },
	{ "iphonesimulator-arm64", "iphonesimulator", "arm64-apple-ios" MIN_IOS "-simulator",
	  "iPhoneSimulator", "aarch64-apple-ios-sim" }
};

static const Target *
find_target(const gchar *name)
{
	guint i;

	for (i = 0; i < G_N_ELEMENTS(targets); i++)
		if (g_str_equal(targets[i].target, name))
			return &targets[i];
	return NULL;
}

const gchar *
li_target_sdk(const gchar *target)
{
	const Target *found = find_target(target);

	return found != NULL ? found->sdk : NULL;
}

const gchar *
li_target_triple(const gchar *target)
{
	const Target *found = find_target(target);

	return found != NULL ? found->triple : NULL;
}

static gboolean
run_argv(
	const gchar	*dir,
	gchar		**env,
	gchar		**argv,
	gchar		**output,
	GError		**error
)
{
	gint status;

	if (!g_spawn_sync(dir, argv, env, G_SPAWN_SEARCH_PATH, NULL, NULL, output, NULL, &status, error))
		return FALSE;
	if (!g_spawn_check_wait_status(status, error)) {
		g_prefix_error(error, "%s: ", argv[0]);
		return FALSE;
	}
	return TRUE;
}

gboolean
li_run(
	const gchar	*dir,
	gchar		**env,
	GError		**error,
	const gchar	*program,
	...
)
{
	GPtrArray *argv = g_ptr_array_new();
	const gchar *arg;
	va_list args;
	gboolean ok;

	g_ptr_array_add(argv, (gpointer)program);
	va_start(args, program);
	while ((arg = va_arg(args, const gchar *)) != NULL)
		g_ptr_array_add(argv, (gpointer)arg);
	va_end(args);
	g_ptr_array_add(argv, NULL);
	ok = run_argv(dir, env, (gchar **)argv->pdata, NULL, error);
	g_ptr_array_unref(argv);
	return ok;
}

static void
plist_string(
	GString		*text,
	const gchar	*key,
	const gchar	*value
)
{
	gchar *line = g_markup_printf_escaped("\t<key>%s</key><string>%s</string>\n", key, value);

	g_string_append(text, line);
	g_free(line);
}

static GString *
plist_new(void)
{
	return g_string_new("<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
		"<!DOCTYPE plist PUBLIC \"-//Apple//DTD PLIST 1.0//EN\" "
		"\"http://www.apple.com/DTDs/PropertyList-1.0.dtd\">\n<plist version=\"1.0\"><dict>\n");
}

static gchar *
plist_end(GString *text)
{
	g_string_append(text, "</dict></plist>\n");
	return g_string_free(text, FALSE);
}

/* the App Store refuses a program for arm64 alone that does not say so */
static void
add_capabilities(
	GString		*plist,
	const Target	*target
)
{
	if (g_str_equal(target->platform, "iPhoneOS"))
		g_string_append(plist, "\t<key>UIRequiredDeviceCapabilities</key><array><string>arm64</string></array>\n");
}

gchar *
li_info_plist(
	const LiConfig	*config,
	const gchar	*target
)
{
	const Target *found = find_target(target);
	GString *text = plist_new();
	guint i;

	plist_string(text, "CFBundleDevelopmentRegion", "en");
	plist_string(text, "CFBundleDisplayName", config->name);
	plist_string(text, "CFBundleExecutable", "App");
	plist_string(text, "CFBundleIdentifier", config->id);
	plist_string(text, "CFBundleInfoDictionaryVersion", "6.0");
	plist_string(text, "CFBundleName", config->name);
	plist_string(text, "CFBundlePackageType", "APPL");
	plist_string(text, "CFBundleShortVersionString", config->version);
	plist_string(text, "CFBundleVersion", config->build_number != NULL ? config->build_number : config->version);
	plist_string(text, "MinimumOSVersion", MIN_IOS);
	g_string_append_printf(text, "\t<key>CFBundleSupportedPlatforms</key><array><string>%s</string></array>\n",
		found->platform);
	add_capabilities(text, found);
	g_string_append(text,
		"\t<key>LSRequiresIPhoneOS</key><true/>\n"
		"\t<key>UIDeviceFamily</key><array><integer>1</integer><integer>2</integer></array>\n"
		"\t<key>UILaunchScreen</key><dict/>\n"
		/* or an iPhone with a screen of 120 Hz shows 60 pictures */
		"\t<key>CADisableMinimumFrameDurationOnPhone</key><true/>\n"
		"\t<key>UISupportedInterfaceOrientations</key><array>");
	if (g_strcmp0(config->orientation, "landscape") != 0)
		g_string_append(text, "<string>UIInterfaceOrientationPortrait</string>"
			"<string>UIInterfaceOrientationPortraitUpsideDown</string>");
	if (g_strcmp0(config->orientation, "portrait") != 0)
		g_string_append(text, "<string>UIInterfaceOrientationLandscapeLeft</string>"
			"<string>UIInterfaceOrientationLandscapeRight</string>");
	g_string_append(text, "</array>\n");
	/* an iPad app beside others must take every direction */
	if (config->orientation != NULL)
		g_string_append(text, "\t<key>UIRequiresFullScreen</key><true/>\n");
	/* also for what iOS shows, as the buttons of the file picker */
	if (config->languages->len > 0) {
		g_string_append(text, "\t<key>CFBundleLocalizations</key><array><string>en</string>");
		for (i = 0; i < config->languages->len; i++) {
			const gchar *language = g_ptr_array_index(config->languages, i);
			gchar *tag = g_str_equal(language, "zh_CN") ? g_strdup("zh-Hans") :
				g_str_equal(language, "zh_TW") ? g_strdup("zh-Hant") :
				g_strdelimit(g_strndup(language, strcspn(language, "@")), "_", '-');

			g_string_append_printf(text, "<string>%s</string>", tag);
			g_free(tag);
		}
		g_string_append(text, "</array>\n");
	}
	/* a mouse is a mouse, not a finger */
	if (config->kind == LI_KIND_GTK)
		g_string_append(text, "\t<key>UIApplicationSupportsIndirectInputEvents</key><true/>\n");
	if (config->kind == LI_KIND_GTK)
		g_string_append_printf(text, "\t<key>UIApplicationSceneManifest</key><dict>"
			"<key>UIApplicationSupportsMultipleScenes</key><%s/></dict>\n",
			g_strcmp0(config->windows, "several") == 0 ? "true" : "false");
	if (config->group != NULL)
		plist_string(text, "LibreiosGroup", config->group);
	if (config->push != NULL)
		g_string_append(text, "\t<key>UIBackgroundModes</key><array><string>remote-notification</string></array>\n");
	/* iOS ends a program that asks for one of these without it */
	if (config->camera != NULL)
		plist_string(text, "NSCameraUsageDescription", config->camera);
	if (config->microphone != NULL)
		plist_string(text, "NSMicrophoneUsageDescription", config->microphone);
	if (config->face_id != NULL)
		plist_string(text, "NSFaceIDUsageDescription", config->face_id);
	/* without it App Store Connect asks for every upload, and holds it back */
	if (config->encryption != NULL) {
		gboolean exempt = strcmp(config->encryption, "exempt") == 0;

		g_string_append_printf(text, "\t<key>ITSAppUsesNonExemptEncryption</key><%s/>\n", exempt ? "false" : "true");
		if (!exempt)
			plist_string(text, "ITSEncryptionExportComplianceCode", config->encryption);
	}
	/* plain http only to this device, and only when the program is in the app */
	if (config->kind == LI_KIND_WEB && config->mode == LI_MODE_LOCAL)
		g_string_append(text, "\t<key>NSAppTransportSecurity</key><dict>"
			"<key>NSAllowsLocalNetworking</key><true/>"
			"<key>NSExceptionDomains</key><dict><key>localhost</key><dict>"
			"<key>NSIncludesSubdomains</key><true/>"
			"<key>NSExceptionAllowsInsecureHTTPLoads</key><true/></dict></dict></dict>\n");
	return plist_end(text);
}

/* What Apple wants to know of every app: here only why the libraries and the
 * shell call some functions. What a program collects, its author must say. */
gchar *
li_privacy_manifest(void)
{
	static const gchar *const reasons[][2] = {
		/* files of the app, and those that the person picked */
		{ "FileTimestamp", "<string>C617.1</string><string>3B52.1</string>" },
		/* timers, and the time between two events */
		{ "SystemBootTime", "<string>35F9.1</string>" },
		/* settings of the app itself */
		{ "UserDefaults", "<string>CA92.1</string>" }
	};
	GString *text = plist_new();
	guint i;

	g_string_append(text, "\t<key>NSPrivacyTracking</key><false/>\n"
		"\t<key>NSPrivacyTrackingDomains</key><array/>\n"
		"\t<key>NSPrivacyCollectedDataTypes</key><array/>\n"
		"\t<key>NSPrivacyAccessedAPITypes</key><array>\n");
	for (i = 0; i < G_N_ELEMENTS(reasons); i++)
		g_string_append_printf(text, "\t\t<dict><key>NSPrivacyAccessedAPIType</key>"
			"<string>NSPrivacyAccessedAPICategory%s</string>"
			"<key>NSPrivacyAccessedAPITypeReasons</key><array>%s</array></dict>\n", reasons[i][0], reasons[i][1]);
	g_string_append(text, "\t</array>\n");
	return plist_end(text);
}

gchar *
li_settings_plist(const LiConfig *config)
{
	GString *text = plist_new();
	guint i;

	plist_string(text, "name", config->name);
	if (config->background != NULL)
		plist_string(text, "background", config->background);
	if (config->kind == LI_KIND_GTK) {
		gchar *program = g_path_get_basename(config->target);

		plist_string(text, "program", program);
		g_free(program);
		return plist_end(text);
	}
	plist_string(text, "mode", config->mode == LI_MODE_SERVER ? "server" : "local");
	plist_string(text, "path", config->path);
	if (config->address != NULL)
		plist_string(text, "address", config->address);
	if (config->prompt != NULL)
		plist_string(text, "prompt", config->prompt);
	if (config->open_printed)
		plist_string(text, "open", "printed");
	if (config->mode == LI_MODE_LOCAL) {
		g_string_append_printf(text, "\t<key>port</key><integer>%u</integer>\n\t<key>args</key><array>", config->port);
		for (i = 0; i < config->args->len; i++) {
			gchar *item = g_markup_printf_escaped("<string>%s</string>",
				(const gchar *)g_ptr_array_index(config->args, i));
			g_string_append(text, item);
			g_free(item);
		}
		g_string_append(text, "</array>\n");
	}
	return plist_end(text);
}

static gboolean
write_file(
	const gchar	*dir,
	const gchar	*name,
	gchar		*text,
	GError		**error
)
{
	gchar *path = g_build_filename(dir, name, NULL);
	gboolean ok = g_file_set_contents(path, text, -1, error);

	g_free(path);
	g_free(text);
	return ok;
}

/* The files that git tracks, submodules too: a build of the same tree for
 * this Mac never mixes its objects with those for iOS. */
static gboolean
copy_source(
	const LiPaths	*paths,
	const gchar	*copy,
	GError		**error
)
{
	const gchar *script =
		"set -e; list=$(mktemp); trap 'rm -f \"$list\"' EXIT\n"
		"git ls-files -z --recurse-submodules >\"$list\"\n"
		"test -s \"$list\" || { echo 'libreios: git tracks no file here' >&2; exit 1; }\n"
		"rsync -a --from0 --files-from=\"$list\" ./ \"$1/\"";

	g_mkdir_with_parents(copy, 0755);
	return li_run(paths->source, NULL, error, "/bin/bash", "-c", script, "copy", copy, NULL);
}

/* The compiler of a project, @clang with an SDK: it links each program as a
 * library. */
static gboolean
write_compiler(
	const LiPaths	*paths,
	const gchar	*path,
	const gchar	*clang,
	const Target	*target,
	GError		**error
)
{
	/* functions that iOS refuses, for programs that use them */
	gchar *compat = g_build_filename(paths->shell, "c", "compat", NULL);
	gchar *quoted = g_shell_quote(compat);
	/* What a library does before main() runs in the order of linking, and it
	 * can need GLib, which starts there too. */
	gchar *prefix = g_build_filename(paths->home, "prefix", target->target, NULL);
	gchar *libraries = g_shell_quote(prefix);
	/* __FILE__ is in the app, and would show the folders of this Mac */
	gchar *map = g_strdup_printf("-ffile-prefix-map=%s=.", paths->source);
	gchar *short_paths = g_shell_quote(map);
	gchar *text = g_strdup_printf(
		"#!/bin/bash\n"
		"# written by libreios build\n"
		"link=1 shared=0\n"
		"for arg in \"$@\"; do\n"
		"\tcase $arg in\n"
		"\t-shared|-dynamiclib|-bundle) shared=1 ;;\n"
		"\t-c|-S|-E|-M|-MM|-fsyntax-only|--version|-v|-print-*) link=0 ;;\n"
		"\tesac\n"
		"done\n"
		"extra=()\n"
		"((link && !shared)) && extra=(-dynamiclib -install_name @rpath/Program.framework/Program)\n"
		"first=()\n"
		"for lib in glib gobject; do\n"
		"\t((link)) && [ -f %s/lib/lib$lib-2.0.a ] && first+=(%s/lib/lib$lib-2.0.a)\n"
		"done\n"
		"exec /usr/bin/xcrun --sdk %s %s -target %s %s -isystem %s ${first[@]+\"${first[@]}\"} \"$@\" ${extra[@]+\"${extra[@]}\"}\n",
		libraries, libraries, target->sdk, clang, target->triple, short_paths, quoted);
	gboolean ok = g_file_set_contents(path, text, -1, error) && g_chmod(path, 0755) == 0;

	g_free(short_paths);
	g_free(map);
	g_free(libraries);
	g_free(prefix);
	g_free(quoted);
	g_free(compat);
	g_free(text);
	return ok;
}

/* The libraries are static: a program needs the libraries of each one too. */
static gboolean
write_pkg_config(
	const gchar	*dir,
	GError		**error
)
{
	gchar *real = g_find_program_in_path("pkg-config");
	gchar *path = g_build_filename(dir, "pkg-config", NULL);
	gchar *text = g_strdup_printf("#!/bin/sh\nexec '%s' --static \"$@\"\n",
		real != NULL ? real : "/usr/local/bin/pkg-config");
	gboolean ok;

	g_mkdir_with_parents(dir, 0755);
	ok = g_file_set_contents(path, text, -1, error) && g_chmod(path, 0755) == 0;
	g_free(text);
	g_free(path);
	g_free(real);
	return ok;
}

static gboolean
is_newer(
	const gchar	*file,
	const gchar	*than
)
{
	GStatBuf a, b;

	return g_stat(file, &a) == 0 && g_stat(than, &b) == 0 && a.st_mtime > b.st_mtime;
}

/* Rust writes the paths of its sources into the program, for its messages, and
 * with them the name of who built it.  Flags that are set already stay alone:
 * cargo takes one list only. */
static gchar **
hide_rust_paths(
	gchar		**env,
	const gchar	*source
)
{
	const gchar *cargo = g_environ_getenv(env, "CARGO_HOME");
	gchar *home = cargo != NULL ? g_strdup(cargo) : g_build_filename(g_get_home_dir(), ".cargo", NULL);

	if (g_environ_getenv(env, "RUSTFLAGS") == NULL && g_environ_getenv(env, "CARGO_ENCODED_RUSTFLAGS") == NULL) {
		gchar *flags = g_strdup_printf("--remap-path-prefix=%s=cargo\x1f--remap-path-prefix=%s=src", home, source);

		env = g_environ_setenv(env, "CARGO_ENCODED_RUSTFLAGS", flags, TRUE);
		g_free(flags);
	}
	g_free(home);
	return env;
}

static gchar *
build_make(
	const LiConfig	*config,
	const LiPaths	*paths,
	const Target	*target,
	GError		**error
)
{
	gchar *copy = g_build_filename(paths->work, "src", NULL);
	gchar *compiler = g_build_filename(paths->work, "libreios-cc", NULL);
	gchar *prefix = g_build_filename(paths->home, "prefix", target->target, NULL);
	gchar *libdir = g_strdup_printf("%s/lib/pkgconfig:%s/share/pkgconfig", prefix, prefix);
	gchar *host = g_build_filename(paths->home, "prefix", "host", "bin", NULL);
	gchar *tools = g_build_filename(paths->work, "bin", NULL);
	gchar *path = g_strdup_printf("%s:%s:%s/.cargo/bin:%s", tools, host, g_get_home_dir(), g_getenv("PATH"));
	gchar **env = g_get_environ();
	GPtrArray *argv = g_ptr_array_new_with_free_func(g_free);
	gchar *make = g_find_program_in_path("gmake");
	gchar *program = NULL;
	guint i;

	env = g_environ_setenv(env, "PATH", path, TRUE);
	env = g_environ_setenv(env, "PKG_CONFIG_LIBDIR", libdir, TRUE);
	env = g_environ_unsetenv(env, "PKG_CONFIG_PATH");
	env = g_environ_setenv(env, "CARGO_BUILD_TARGET", target->cargo, TRUE);
	env = hide_rust_paths(env, copy);
	env = g_environ_setenv(env, "IPHONEOS_DEPLOYMENT_TARGET", MIN_IOS, TRUE);

	g_ptr_array_add(argv, make != NULL ? make : g_strdup("make"));
	g_ptr_array_add(argv, g_strdup_printf("-j%u", g_get_num_processors()));
	g_ptr_array_add(argv, g_strdup_printf("CC=%s", compiler));
	g_ptr_array_add(argv, g_strdup("AR=ar"));
	g_ptr_array_add(argv, g_strdup("IOS=1"));
	for (i = 0; i < config->options->len; i++)
		g_ptr_array_add(argv, g_strdup(g_ptr_array_index(config->options, i)));
	g_ptr_array_add(argv, g_strdup(config->target));
	g_ptr_array_add(argv, NULL);

	if (copy_source(paths, copy, error) && write_compiler(paths, compiler, "clang", target, error) &&
	    write_pkg_config(tools, error) &&
	    run_argv(copy, env, (gchar **)argv->pdata, NULL, error))
		program = g_build_filename(copy, config->target, NULL);
	g_ptr_array_unref(argv);
	g_strfreev(env);
	g_free(path);
	g_free(tools);
	g_free(host);
	g_free(libdir);
	g_free(prefix);
	g_free(compiler);
	g_free(copy);
	return program;
}

/* Where Meson put the program: in the folder of the meson.build that has it.
 * Free it with g_free(). */
static gchar *
find_program(
	const LiConfig	 *config,
	const gchar	 *build,
	gchar		**env,
	GError		**error
)
{
	const gchar *argv[] = { "ninja", "-C", build, "-t", "targets", "all", NULL };
	/* a shared_library('NAME') is libNAME.dylib */
	gchar *library = g_strdup_printf("lib%s.dylib", config->target);
	gchar *listing = NULL;
	gchar *program = NULL;
	gchar **lines;
	guint i;

	if (run_argv(NULL, env, (gchar **)argv, &listing, error)) {
		lines = g_strsplit(listing, "\n", -1);
		for (i = 0; program == NULL && lines[i] != NULL; i++) {
			gchar *end = strstr(lines[i], ": ");
			gchar *name;

			/* not "phony", a name for another target */
			if (end == NULL || g_str_equal(end, ": phony"))
				continue;
			*end = '\0';
			name = g_path_get_basename(lines[i]);
			if (g_str_equal(name, config->target) || g_str_equal(name, library)) {
				program = g_build_filename(build, lines[i], NULL);
				if (!g_file_test(program, G_FILE_TEST_IS_REGULAR))
					g_clear_pointer(&program, g_free);
			}
			g_free(name);
		}
		g_strfreev(lines);
		if (program == NULL)
			g_set_error(error, LI_CONFIG_ERROR, LI_CONFIG_ERROR_INVALID,
				"the build made no program %s", config->target);
	}
	g_free(listing);
	g_free(library);
	return program;
}

static gchar *
build_meson(
	const LiConfig	*config,
	const LiPaths	*paths,
	const Target	*target,
	GError		**error
)
{
	gchar *build = g_build_filename(paths->work, "meson", NULL);
	gchar *ninja = g_build_filename(build, "build.ninja", NULL);
	gchar *prefix = g_build_filename(paths->home, "prefix", target->target, NULL);
	gchar *cross_target = g_strdup_printf("%s/cross/%s.ini", paths->shell, target->target);
	gchar *cross_ios = g_build_filename(paths->shell, "cross", "ios.ini", NULL);
	gchar *cross_app = g_build_filename(paths->work, "app.ini", NULL);
	gchar *cc = g_build_filename(paths->work, "libreios-cc", NULL);
	gchar *cxx = g_build_filename(paths->work, "libreios-c++", NULL);
	gchar *text = g_strdup_printf("[properties]\npkg_config_libdir = ['%s/lib/pkgconfig', '%s/share/pkgconfig']\n"
		"[binaries]\nc = '%s'\nobjc = '%s'\ncpp = '%s'\nobjcpp = '%s'\n"
		"[built-in options]\nc_link_args = ['-Wl,-install_name,@rpath/Program.framework/Program']\n",
		prefix, prefix, cc, cc, cxx, cxx);
	gchar *path = g_strdup_printf("%s/tools/bin:%s/prefix/host/bin:%s", paths->home, paths->home, g_getenv("PATH"));
	gchar **env = g_environ_setenv(g_get_environ(), "PATH", path, TRUE);
	gchar *meson = g_build_filename(paths->home, "tools", "bin", "meson", NULL);
	GPtrArray *argv = g_ptr_array_new();
	gchar *program = NULL;
	gchar *built = g_build_filename(prefix, "built", NULL);
	gboolean ok = g_file_set_contents(cross_app, text, -1, error) &&
		write_compiler(paths, cc, "clang", target, error) && write_compiler(paths, cxx, "clang++", target, error);
	gboolean configured = g_file_test(ninja, G_FILE_TEST_EXISTS);
	/* Meson keeps what the libraries needed when it was set up */
	gboolean outdated = configured && is_newer(built, ninja);
	guint i;

	if (ok && (!configured || outdated)) {
		g_ptr_array_add(argv, meson);
		g_ptr_array_add(argv, (gpointer)"setup");
		if (outdated)
			g_ptr_array_add(argv, (gpointer)"--wipe");
		g_ptr_array_add(argv, build);
		g_ptr_array_add(argv, (gpointer)paths->source);
		g_ptr_array_add(argv, (gpointer)"--cross-file");
		g_ptr_array_add(argv, cross_target);
		g_ptr_array_add(argv, (gpointer)"--cross-file");
		g_ptr_array_add(argv, cross_ios);
		g_ptr_array_add(argv, (gpointer)"--cross-file");
		g_ptr_array_add(argv, cross_app);
		for (i = 0; i < config->options->len; i++)
			g_ptr_array_add(argv, g_ptr_array_index(config->options, i));
		g_ptr_array_add(argv, NULL);
		ok = run_argv(NULL, env, (gchar **)argv->pdata, NULL, error);
	}
	if (ok && li_run(NULL, env, error, meson, "compile", "-C", build, config->target, NULL)) {
		program = find_program(config, build, env, error);
	}
	g_ptr_array_unref(argv);
	g_free(meson);
	g_strfreev(env);
	g_free(path);
	g_free(text);
	g_free(cxx);
	g_free(cc);
	g_free(cross_app);
	g_free(cross_ios);
	g_free(cross_target);
	g_free(prefix);
	g_free(built);
	g_free(ninja);
	g_free(build);
	return program;
}

static gboolean
add_program(
	const LiConfig	*config,
	const LiPaths	*paths,
	const Target	*target,
	const gchar	*app,
	GError		**error
)
{
	gchar *built = g_str_equal(config->system, "make") ?
		build_make(config, paths, target, error) : build_meson(config, paths, target, error);
	gchar *framework = g_build_filename(app, "Frameworks", "Program.framework", NULL);
	gchar *program = g_build_filename(framework, "Program", NULL);
	gchar *id = g_strconcat(config->id, ".program", NULL);
	gchar *symbols = NULL;
	GString *plist = plist_new();
	gboolean ok = built != NULL;

	plist_string(plist, "CFBundleExecutable", "Program");
	plist_string(plist, "CFBundleIdentifier", id);
	plist_string(plist, "CFBundleInfoDictionaryVersion", "6.0");
	plist_string(plist, "CFBundleName", "Program");
	plist_string(plist, "CFBundlePackageType", "FMWK");
	plist_string(plist, "CFBundleShortVersionString", config->version);
	plist_string(plist, "CFBundleVersion", config->version);
	plist_string(plist, "MinimumOSVersion", MIN_IOS);
	g_string_append_printf(plist, "\t<key>CFBundleSupportedPlatforms</key><array><string>%s</string></array>\n",
		target->platform);

	if (ok) {
		gchar *nm[] = { (gchar *)"/usr/bin/xcrun", (gchar *)"nm", (gchar *)"-gUj", built, NULL };

		ok = run_argv(NULL, NULL, nm, &symbols, error);
		if (ok && strstr(symbols, "_main\n") == NULL) {
			g_set_error(error, LI_CONFIG_ERROR, LI_CONFIG_ERROR_INVALID,
				"%s has no exported main()", config->target);
			ok = FALSE;
		}
	}
	if (ok) {
		g_mkdir_with_parents(framework, 0755);
		ok = li_run(NULL, NULL, error, "/bin/cp", built, program, NULL) &&
			li_run(NULL, NULL, error, "/usr/bin/xcrun", "strip", "-x", program, NULL);
	}
	if (ok)
		ok = write_file(framework, "Info.plist", plist_end(plist), error);
	else
		g_string_free(plist, TRUE);
	g_free(symbols);
	g_free(id);
	g_free(program);
	g_free(framework);
	g_free(built);
	return ok;
}

static gboolean
add_icon(
	const LiConfig	*config,
	const LiPaths	*paths,
	const Target	*target,
	const gchar	*app,
	GError		**error
)
{
	const gchar *contents = "{\"images\":[{\"filename\":\"icon.png\",\"idiom\":\"universal\","
		"\"platform\":\"ios\",\"size\":\"1024x1024\"}],\"info\":{\"author\":\"libreios\",\"version\":1}}\n";
	gchar *catalog = g_build_filename(paths->work, "Assets.xcassets", NULL);
	gchar *set = g_build_filename(catalog, "AppIcon.appiconset", NULL);
	gchar *png = g_build_filename(set, "icon.png", NULL);
	gchar *partial = g_build_filename(paths->work, "icon.plist", NULL);
	gchar *info = g_build_filename(app, "Info.plist", NULL);
	gchar *merge = g_strdup_printf("Merge %s", partial);
	gboolean ok;

	g_mkdir_with_parents(set, 0755);
	ok = write_file(set, "Contents.json", g_strdup(contents), error) &&
		li_run(NULL, NULL, error, "/usr/bin/sips", "-s", "format", "png", "-z", "1024", "1024",
			config->icon, "--out", png, NULL) &&
		li_run(NULL, NULL, error, "/usr/bin/xcrun", "actool", catalog, "--compile", app,
			"--platform", target->sdk, "--minimum-deployment-target", MIN_IOS,
			"--app-icon", "AppIcon", "--target-device", "iphone", "--target-device", "ipad",
			"--output-partial-info-plist", partial, "--errors", NULL) &&
		li_run(NULL, NULL, error, "/usr/libexec/PlistBuddy", "-c", merge, info, NULL);
	g_free(merge);
	g_free(info);
	g_free(partial);
	g_free(png);
	g_free(set);
	g_free(catalog);
	return ok;
}

/* An app that does not use push does not get the right to it either. */
static gboolean
narrow_push(
	const gchar	*push,
	const gchar	*rights,
	GError		**error
)
{
	const gchar *argv[] = { "/usr/bin/plutil", "-extract", "aps-environment", "raw", "-o", "-", rights, NULL };
	gchar *allowed = NULL;
	gint status = -1;
	/* plutil complains when there is none, which is no problem */
	gboolean has_push = g_spawn_sync(NULL, (gchar **)argv, NULL, G_SPAWN_STDERR_TO_DEV_NULL, NULL, NULL,
		&allowed, NULL, &status, NULL) && status == 0;
	gboolean ok = TRUE;

	if (push == NULL) {
		if (has_push)
			ok = li_run(NULL, NULL, error, "/usr/bin/plutil", "-remove", "aps-environment", rights, NULL);
	} else if (!has_push || !g_str_equal(g_strstrip(allowed), push)) {
		g_set_error(error, LI_CONFIG_ERROR, LI_CONFIG_ERROR_INVALID,
			"app.push is %s, but the provisioning profile allows %s", push,
			has_push ? allowed : "no push");
		ok = FALSE;
	}
	g_free(allowed);
	return ok;
}

/* The files that the app and its helper share: only the group of the file. */
static gboolean
narrow_groups(
	const LiConfig	*config,
	const gchar	*rights,
	GError		**error
)
{
	static const gchar script[] =
		"key='com\\.apple\\.security\\.application-groups'\n"
		"found=$(plutil -extract \"$key\" json -o - \"$1\" 2>/dev/null) || found=\n"
		"if [ -z \"$2\" ]; then [ -z \"$found\" ] || plutil -remove \"$key\" \"$1\"; exit; fi\n"
		"case $found in *\"\\\"$2\\\"\"*) plutil -replace \"$key\" -json \"[\\\"$2\\\"]\" \"$1\" ;; *) echo missing ;; esac\n";
	gchar *argv[] = { (gchar *)"/bin/sh", (gchar *)"-c", (gchar *)script, (gchar *)"sh", (gchar *)rights,
		config->group != NULL ? config->group : (gchar *)"", NULL };
	gchar *problem = NULL;
	gboolean ok = run_argv(NULL, NULL, argv, &problem, error);

	if (ok && strstr(problem, "missing") != NULL) {
		g_set_error(error, LI_CONFIG_ERROR, LI_CONFIG_ERROR_INVALID,
			"app.group is %s, but a provisioning profile does not allow it", config->group);
		ok = FALSE;
	}
	g_free(problem);
	return ok;
}

/* A profile may allow every Keychain group of the team and, for some, every
 * app id; the app's signature names the one it is. */
static gboolean
narrow_rights(
	const LiConfig	*config,
	const gchar	*name,
	const gchar	*push,
	const gchar	*rights,
	GError		**error
)
{
	const gchar *argv[] = { "/usr/bin/plutil", "-extract", "com\\.apple\\.developer\\.team-identifier", "raw",
		"-o", "-", rights, NULL };
	gchar *team = NULL;
	gchar *id;
	gchar *groups;
	gboolean ok;

	if (!run_argv(NULL, NULL, (gchar **)argv, &team, error))
		return FALSE;
	id = g_strdup_printf("%s.%s", g_strstrip(team), name);
	groups = g_strdup_printf("[\"%s\"]", id);
	ok = narrow_push(push, rights, error) &&
		narrow_groups(config, rights, error) &&
		li_run(NULL, NULL, error, "/usr/bin/plutil", "-replace", "application-identifier", "-string", id,
			rights, NULL) &&
		li_run(NULL, NULL, error, "/usr/bin/plutil", "-replace", "keychain-access-groups", "-json", groups,
			rights, NULL);
	g_free(groups);
	g_free(id);
	g_free(team);
	return ok;
}

/* Signs BUNDLE, the app or its helper, with the rights that PROFILE allows. */
static gboolean
sign_with_profile(
	const LiConfig	*config,
	const LiPaths	*paths,
	const gchar	*bundle,
	const gchar	*name,
	const gchar	*push,
	const gchar	*from,
	GError		**error
)
{
	gchar *embedded = g_build_filename(bundle, "embedded.mobileprovision", NULL);
	gchar *profile = g_build_filename(paths->work, "profile.plist", NULL);
	gchar *rights = g_build_filename(paths->work, "entitlements.plist", NULL);
	gboolean ok = li_run(NULL, NULL, error, "/bin/cp", from, embedded, NULL) &&
		li_run(NULL, NULL, error, "/usr/bin/security", "cms", "-D", "-i", from, "-o", profile, NULL) &&
		li_run(NULL, NULL, error, "/usr/bin/plutil", "-extract", "Entitlements", "xml1", "-o", rights, profile,
			NULL) &&
		narrow_rights(config, name, push, rights, error) &&
		li_run(NULL, NULL, error, "/usr/bin/codesign", "--force", "--sign", config->identity,
			"--timestamp=none", "--entitlements", rights, bundle, NULL);

	g_free(rights);
	g_free(profile);
	g_free(embedded);
	return ok;
}

static gboolean
sign(
	const LiConfig	*config,
	const LiPaths	*paths,
	const Target	*target,
	const gchar	*app,
	GError		**error
)
{
	gboolean device = g_str_equal(target->sdk, "iphoneos");
	gchar *framework = g_build_filename(app, "Frameworks", "Program.framework", NULL);
	gchar *helper = g_build_filename(app, "PlugIns", "Notify.appex", NULL);
	const gchar *identity = device ? config->identity : "-";
	gboolean ok = TRUE;

	/* from the inside out: a signature covers what is in the bundle */
	if (identity != NULL) {
		if (g_file_test(framework, G_FILE_TEST_EXISTS))
			ok = li_run(NULL, NULL, error, "/usr/bin/codesign", "--force", "--sign", identity,
				"--timestamp=none", framework, NULL);
		if (ok && config->push_helper != NULL)
			ok = device ? sign_with_profile(config, paths, helper, config->push_helper, NULL,
					config->push_helper_profile, error) :
				li_run(NULL, NULL, error, "/usr/bin/codesign", "--force", "--sign", identity, helper, NULL);
		if (ok && device)
			ok = sign_with_profile(config, paths, app, config->id, config->push, config->profile, error);
		else if (ok)
			ok = li_run(NULL, NULL, error, "/usr/bin/codesign", "--force", "--sign", identity, app, NULL);
	}
	g_free(helper);
	g_free(framework);
	return ok;
}

/* The simulator reads an app's rights from this section, not from its
 * signature; without a name in them the Keychain refuses the app. */
static gboolean
write_simulator_rights(
	const LiConfig	*config,
	const LiPaths	*paths,
	const gchar	*name,
	const gchar	*push,
	const gchar	*file,
	GError		**error
)
{
	GString *text = plist_new();
	gchar *id = g_strconcat("SIMULATOR.", name, NULL);

	plist_string(text, "application-identifier", id);
	g_string_append_printf(text, "\t<key>keychain-access-groups</key><array><string>%s</string></array>\n", id);
	g_free(id);
	if (push != NULL)
		plist_string(text, "aps-environment", push);
	if (config->group != NULL)
		g_string_append_printf(text, "\t<key>com.apple.security.application-groups</key>"
			"<array><string>%s</string></array>\n", config->group);
	return write_file(paths->work, file, plist_end(text), error);
}

/* The executable of the .app: one of the two shells. */
static gboolean
compile_shell(
	const LiConfig	*config,
	const LiPaths	*paths,
	const Target	*target,
	const gchar	*executable,
	GError		**error
)
{
	const gchar *common[] = { "/usr/bin/xcrun", "--sdk", target->sdk, "clang", "-target", target->triple, "-O2",
		"-framework", "UIKit", "-framework", "Foundation", "-framework", "CoreGraphics", "-o", executable };
	gchar *dir = g_build_filename(paths->shell, "ios", NULL);
	gchar *prefix = g_build_filename(paths->home, "prefix", target->target, NULL);
	GPtrArray *argv = g_ptr_array_new_with_free_func(g_free);
	gboolean ok;
	guint i;

	for (i = 0; i < G_N_ELEMENTS(common); i++)
		g_ptr_array_add(argv, g_strdup(common[i]));
	g_ptr_array_add(argv, g_build_filename(dir, "program.m", NULL));
	if (config->kind == LI_KIND_GTK) {
		/* GLib's headers only: the program has the library */
		g_ptr_array_add(argv, g_strdup("-isystem"));
		g_ptr_array_add(argv, g_build_filename(prefix, "include", "glib-2.0", NULL));
		g_ptr_array_add(argv, g_strdup("-isystem"));
		g_ptr_array_add(argv, g_build_filename(prefix, "lib", "glib-2.0", "include", NULL));
		g_ptr_array_add(argv, g_build_filename(dir, "gtk.m", NULL));
		g_ptr_array_add(argv, g_build_filename(dir, "loop.m", NULL));
		g_ptr_array_add(argv, g_build_filename(dir, "notify.m", NULL));
		g_ptr_array_add(argv, g_strdup("-framework"));
		g_ptr_array_add(argv, g_strdup("UserNotifications"));
	} else {
		g_ptr_array_add(argv, g_strdup("-fobjc-arc"));
		g_ptr_array_add(argv, g_strdup("-framework"));
		g_ptr_array_add(argv, g_strdup("WebKit"));
		g_ptr_array_add(argv, g_build_filename(dir, "shell.m", NULL));
	}
	if (g_str_equal(target->sdk, "iphonesimulator"))
		g_ptr_array_add(argv, g_strdup_printf("-Wl,-sectcreate,__TEXT,__entitlements,%s/simulator.plist",
			paths->work));
	g_ptr_array_add(argv, NULL);
	ok = run_argv(NULL, NULL, (gchar **)argv->pdata, NULL, error);
	g_ptr_array_unref(argv);
	g_free(prefix);
	g_free(dir);
	return ok;
}

/* What Xcode writes about itself; the App Store refuses an app without it. */
static gboolean
add_tools(
	const Target	*target,
	const gchar	*app,
	GError		**error
)
{
	static const gchar script[] =
		"set -e; sdk=$1 plist=$2\n"
		"version=$(xcrun --sdk $sdk --show-sdk-version) build=$(xcrun --sdk $sdk --show-sdk-build-version)\n"
		"xcode=$(xcodebuild -version)\n"
		"number=$(echo \"$xcode\" | awk 'NR == 1 { split($2, v, \".\"); printf \"%02d%d%d\", v[1], v[2], v[3] }')\n"
		"put() { plutil -replace $1 -string \"$2\" \"$plist\"; }\n"
		"put BuildMachineOSBuild $(sw_vers -buildVersion)\n"
		"put DTCompiler com.apple.compilers.llvm.clang.1_0\n"
		"put DTPlatformName $sdk\nput DTPlatformVersion $version\nput DTPlatformBuild $build\n"
		"put DTSDKName $sdk$version\nput DTSDKBuild $build\n"
		"put DTXcode $number\nput DTXcodeBuild $(echo \"$xcode\" | awk 'NR == 2 { print $3 }')\n";
	gchar *plist = g_build_filename(app, "Info.plist", NULL);
	gboolean ok = li_run(NULL, NULL, error, "/bin/sh", "-c", script, "sh", target->sdk, plist, NULL);

	g_free(plist);
	return ok;
}

/* The helper that iOS starts for a message, before it shows it. It has no
 * program of its own: it opens the app's. */
static gboolean
add_push_helper(
	const LiConfig	*config,
	const LiPaths	*paths,
	const Target	*target,
	const gchar	*app,
	GError		**error
)
{
	gchar *dir = g_build_filename(app, "PlugIns", "Notify.appex", NULL);
	gchar *program = g_build_filename(app, "Frameworks", "Program.framework", "Program", NULL);
	gchar *executable = g_build_filename(dir, "Notify", NULL);
	gchar *source = g_build_filename(paths->shell, "ios", "helper.m", NULL);
	gchar *section = g_strdup_printf("-Wl,-sectcreate,__TEXT,__entitlements,%s/simulator-helper.plist", paths->work);
	gchar *nm[] = { (gchar *)"/usr/bin/xcrun", (gchar *)"nm", (gchar *)"-gUj", program, NULL };
	gchar *symbols = NULL;
	GString *plist = plist_new();
	gboolean ok = run_argv(NULL, NULL, nm, &symbols, error);

	if (ok && strstr(symbols, "_libreios_push_helper\n") == NULL) {
		g_set_error(error, LI_CONFIG_ERROR, LI_CONFIG_ERROR_INVALID,
			"%s has no exported libreios_push_helper(), see <libreios-push.h>", config->target);
		ok = FALSE;
	}
	plist_string(plist, "CFBundleDevelopmentRegion", "en");
	plist_string(plist, "CFBundleDisplayName", config->name);
	plist_string(plist, "CFBundleExecutable", "Notify");
	plist_string(plist, "CFBundleIdentifier", config->push_helper);
	plist_string(plist, "CFBundleInfoDictionaryVersion", "6.0");
	plist_string(plist, "CFBundleName", "Notify");
	plist_string(plist, "CFBundlePackageType", "XPC!");
	/* the App Store wants the numbers of the app */
	plist_string(plist, "CFBundleShortVersionString", config->version);
	plist_string(plist, "CFBundleVersion", config->build_number != NULL ? config->build_number : config->version);
	plist_string(plist, "MinimumOSVersion", MIN_IOS);
	plist_string(plist, "LibreiosGroup", config->group);
	g_string_append_printf(plist, "\t<key>CFBundleSupportedPlatforms</key><array><string>%s</string></array>\n"
		"\t<key>UIDeviceFamily</key><array><integer>1</integer><integer>2</integer></array>\n"
		"\t<key>NSExtension</key><dict>"
		"<key>NSExtensionPointIdentifier</key><string>com.apple.usernotifications.service</string>"
		"<key>NSExtensionPrincipalClass</key><string>LiPushHelper</string></dict>\n", target->platform);
	add_capabilities(plist, target);
	g_mkdir_with_parents(dir, 0755);
	if (ok)
		ok = write_file(dir, "Info.plist", plist_end(plist), error);
	else
		g_string_free(plist, TRUE);
	ok = ok && write_simulator_rights(config, paths, config->push_helper, NULL, "simulator-helper.plist", error) &&
		li_run(NULL, NULL, error, "/usr/bin/xcrun", "--sdk", target->sdk, "clang", "-target", target->triple,
			"-O2", "-fobjc-arc", "-fapplication-extension", "-Wl,-e,_NSExtensionMain",
			"-framework", "Foundation", "-framework", "UserNotifications", "-o", executable, source,
			g_str_equal(target->sdk, "iphonesimulator") ? section : NULL, NULL);
	if (ok && g_str_equal(target->sdk, "iphoneos"))
		ok = add_tools(target, dir, error);
	g_free(symbols);
	g_free(section);
	g_free(source);
	g_free(executable);
	g_free(program);
	g_free(dir);
	return ok;
}

/* GTK reads its settings, and those of the program, from one compiled file.
 * The program can have its own, installed by Meson or in assets/share/glib-2.0/schemas. */
static gboolean
add_schemas(
	const LiPaths	*paths,
	const Target	*target,
	const gchar	*assets,
	GError		**error
)
{
	gchar *compiler = g_build_filename(paths->home, "prefix", "host", "bin", "glib-compile-schemas", NULL);
	gchar *from = g_build_filename(paths->home, "prefix", target->target, "share", "glib-2.0", "schemas", ".", NULL);
	gchar *to = g_build_filename(assets, "share", "glib-2.0", "schemas", NULL);
	gboolean ok;

	g_mkdir_with_parents(to, 0755);
	ok = li_run(NULL, NULL, error, "/bin/cp", "-R", from, to, NULL) &&
		li_run(NULL, NULL, error, compiler, "--strict", to, NULL);
	g_free(to);
	g_free(from);
	g_free(compiler);
	return ok;
}

/* The translations of the libraries, and those that the program builds as
 * DIR/LANGUAGE/LC_MESSAGES/NAME.mo, as Meson's i18n.gettext() does. */
static gboolean
add_languages(
	const LiConfig	*config,
	const LiPaths	*paths,
	const Target	*target,
	const gchar	*assets,
	GError		**error
)
{
	gchar *build = g_build_filename(paths->work, "meson", NULL);
	gchar *ninja = g_build_filename(paths->home, "tools", "bin", "ninja", NULL);
	gchar *query[] = { ninja, "-C", build, "-t", "targets", "all", NULL };
	gchar *listing = NULL;
	gchar **lines = NULL;
	gboolean ok = TRUE;
	guint i, j;

	if (config->languages->len > 0 && g_str_equal(config->system, "meson")) {
		ok = run_argv(NULL, NULL, query, &listing, error);
		if (ok)
			lines = g_strsplit(listing, "\n", -1);
	}
	for (i = 0; ok && i < config->languages->len; i++) {
		const gchar *language = g_ptr_array_index(config->languages, i);
		gchar *from = g_build_filename(paths->home, "prefix", target->target, "share", "locale", language,
			"LC_MESSAGES", NULL);
		gchar *to = g_build_filename(assets, "share", "locale", language, "LC_MESSAGES", NULL);
		gchar *part = g_strdup_printf("/%s/LC_MESSAGES/", language);

		g_mkdir_with_parents(to, 0755);
		if (g_file_test(from, G_FILE_TEST_IS_DIR)) {
			gchar *all = g_build_filename(from, ".", NULL);

			ok = li_run(NULL, NULL, error, "/bin/cp", "-R", all, to, NULL);
			g_free(all);
		}
		for (j = 0; ok && lines != NULL && lines[j] != NULL; j++) {
			gchar *end = strstr(lines[j], ".mo: ");
			gchar *name, *file;

			if (end == NULL || strstr(lines[j], part) == NULL)
				continue;
			name = g_strndup(lines[j], end - lines[j] + 3);
			file = g_build_filename(build, name, NULL);
			ok = li_run(NULL, NULL, error, ninja, "-C", build, name, NULL) &&
				li_run(NULL, NULL, error, "/bin/cp", file, to, NULL);
			g_free(file);
			g_free(name);
		}
		g_free(part);
		g_free(to);
		g_free(from);
	}
	g_strfreev(lines);
	g_free(listing);
	g_free(ninja);
	g_free(build);
	return ok;
}

/* What the project installs for itself: settings, icons, other data. */
static gboolean
add_data(
	const LiPaths	*paths,
	const gchar	*assets,
	GError		**error
)
{
	gchar *build = g_build_filename(paths->work, "meson", NULL);
	gchar *script = g_build_filename(paths->shell, "install-data.py", NULL);
	gchar *meson = g_build_filename(paths->home, "tools", "bin", "meson", NULL);
	gchar *path = g_strdup_printf("%s/tools/bin:%s/prefix/host/bin:%s", paths->home, paths->home, g_getenv("PATH"));
	gchar **env = g_environ_setenv(g_get_environ(), "PATH", path, TRUE);
	gboolean ok = li_run(NULL, env, error, meson, "runpython", script, build, assets, NULL);

	g_strfreev(env);
	g_free(path);
	g_free(meson);
	g_free(script);
	g_free(build);
	return ok;
}

/* The symbolic icons that GTK programs name; GTK itself has only a few. */
static gboolean
add_icons(
	const LiPaths	*paths,
	const Target	*target,
	const gchar	*assets,
	GError		**error
)
{
	gchar *from = g_build_filename(paths->home, "prefix", target->target, "share", "icons", ".", NULL);
	gchar *to = g_build_filename(assets, "share", "icons", NULL);
	gboolean ok;

	g_mkdir_with_parents(to, 0755);
	ok = li_run(NULL, NULL, error, "/bin/cp", "-R", from, to, NULL);
	g_free(to);
	g_free(from);
	return ok;
}

static gboolean
copy_as(
	const gchar	*file,
	const gchar	*dir,
	const gchar	*name,
	GError		**error
)
{
	gchar *path = g_build_filename(dir, name, NULL);
	gboolean ok = li_run(NULL, NULL, error, "/bin/cp", file, path, NULL);

	g_free(path);
	return ok;
}

/* Apple refuses an app that can ask for the free space of the disk and does not
 * say why. GLib can, for a program that wants it, and only its author knows. */
static void
warn_disk_space(const gchar *app)
{
	static const gchar script[] =
		"program=$1/Frameworks/Program.framework/Program\n"
		"[ -f \"$program\" ] && xcrun nm -u \"$program\" | grep -Eq '^_f?statv?fs$' &&\n"
		"! grep -q NSPrivacyAccessedAPICategoryDiskSpace \"$1/PrivacyInfo.xcprivacy\" && echo missing || true\n";
	gchar *argv[] = { (gchar *)"/bin/sh", (gchar *)"-c", (gchar *)script, (gchar *)"sh", (gchar *)app, NULL };
	gchar *found = NULL;

	if (run_argv(NULL, NULL, argv, &found, NULL) && strstr(found, "missing") != NULL)
		g_printerr("libreios: the program can ask for the free space of the disk, and the App Store wants\n"
			"a reason: see \"A release\" in README.md about app.privacy\n");
	g_free(found);
}

/* Whether PROFILE is one for distribution that is still valid. A development
 * profile lets a debugger into the app. */
static gboolean
check_release_profile(
	const gchar	*profile,
	GError		**error
)
{
	static const gchar script[] =
		"plist=$(security cms -D -i \"$1\") || { echo unreadable; exit 0; }\n"
		"get() { echo \"$plist\" | plutil -extract \"$1\" raw -o - - 2>/dev/null; }\n"
		"[ \"$(get Entitlements.get-task-allow)\" != true ] || { echo development; exit 0; }\n"
		"[ \"$(get ExpirationDate)\" \\> \"$(date -u +%Y-%m-%dT%H:%M:%SZ)\" ] || echo expired\n";
	gchar *argv[] = { (gchar *)"/bin/sh", (gchar *)"-c", (gchar *)script, (gchar *)"sh", (gchar *)profile, NULL };
	gchar *problem = NULL;
	gboolean ok;

	if (!run_argv(NULL, NULL, argv, &problem, error))
		return FALSE;
	ok = g_strstrip(problem)[0] == '\0';
	if (!ok)
		g_set_error(error, LI_CONFIG_ERROR, LI_CONFIG_ERROR_INVALID, "release.profile is %s: %s",
			g_str_equal(problem, "development") ? "for development, not for distribution" : problem, profile);
	g_free(problem);
	return ok;
}

/* Returns: (nullable): the path of the .ipa; free it with g_free() */
gchar *
li_release(
	LiConfig	*config,
	const LiPaths	*paths,
	GError		**error
)
{
	gchar *app, *ipa, *payload;
	gboolean ok;

	if (config->release_identity == NULL) {
		g_set_error_literal(error, LI_CONFIG_ERROR, LI_CONFIG_ERROR_INVALID,
			"a release needs release.identity and release.profile");
		return NULL;
	}
	if (!check_release_profile(config->release_profile, error) ||
	    (config->push_helper != NULL && !check_release_profile(config->release_push_helper_profile, error)))
		return NULL;
	g_free(config->identity);
	g_free(config->profile);
	config->identity = g_strdup(config->release_identity);
	config->profile = g_strdup(config->release_profile);
	g_free(config->push_helper_profile);
	config->push_helper_profile = g_strdup(config->release_push_helper_profile);
	app = li_build(config, paths, error);
	if (app == NULL)
		return NULL;

	warn_disk_space(app);
	ipa = g_strdup_printf("%s/%s-%s.ipa", paths->work, config->id,
		config->build_number != NULL ? config->build_number : config->version);
	payload = g_build_filename(paths->work, "release", "Payload", NULL);
	ok = li_run(NULL, NULL, error, "/usr/bin/codesign", "--verify", "--strict", "--deep", app, NULL) &&
		li_run(NULL, NULL, error, "/bin/rm", "-rf", payload, ipa, NULL);
	g_mkdir_with_parents(payload, 0755);
	ok = ok && li_run(NULL, NULL, error, "/bin/cp", "-R", app, payload, NULL) &&
		li_run(NULL, NULL, error, "/usr/bin/ditto", "-c", "-k", "--norsrc", "--keepParent", payload, ipa, NULL);
	g_free(payload);
	g_free(app);
	if (!ok)
		g_clear_pointer(&ipa, g_free);
	return ipa;
}

/* Returns: (nullable): the path of the .app; free it with g_free() */
gchar *
li_build(
	const LiConfig	*config,
	const LiPaths	*paths,
	GError		**error
)
{
	const Target *target = find_target(paths->target);
	gchar *app;
	gchar *executable;
	gchar *assets;
	gboolean ok;
	guint i;

	if (target == NULL) {
		g_set_error(error, LI_CONFIG_ERROR, LI_CONFIG_ERROR_INVALID, "unknown target: %s", paths->target);
		return NULL;
	}
	app = g_strdup_printf("%s/%s.app", paths->work, config->id);
	executable = g_build_filename(app, "App", NULL);
	assets = g_build_filename(app, "assets", NULL);

	/* the .app is made again each time: no file of an older build stays */
	g_mkdir_with_parents(paths->work, 0755);
	ok = li_run(NULL, NULL, error, "/bin/rm", "-rf", app, NULL);
	g_mkdir_with_parents(app, 0755);
	if (ok && config->mode == LI_MODE_LOCAL)
		ok = add_program(config, paths, target, app, error);
	if (ok && config->mode == LI_MODE_LOCAL) {
		gchar *certificates = g_build_filename(paths->home, "cacert.pem", NULL);

		ok = li_run(NULL, NULL, error, "/bin/cp", certificates, app, NULL);
		g_free(certificates);
	}
	ok = ok && write_file(app, "Info.plist", li_info_plist(config, target->target), error) &&
		write_file(app, "libreios.plist", li_settings_plist(config), error) &&
		(config->privacy != NULL ?
			copy_as(config->privacy, app, "PrivacyInfo.xcprivacy", error) :
			write_file(app, "PrivacyInfo.xcprivacy", li_privacy_manifest(), error)) &&
		write_simulator_rights(config, paths, config->id, config->push, "simulator.plist", error) &&
		compile_shell(config, paths, target, executable, error);
	if (ok && config->assets->len > 0)
		g_mkdir_with_parents(assets, 0755);
	for (i = 0; ok && i < config->assets->len; i++)
		ok = li_run(NULL, NULL, error, "/bin/cp", "-RL", g_ptr_array_index(config->assets, i), assets, NULL);
	if (ok && config->kind == LI_KIND_GTK && !g_str_equal(config->system, "make"))
		ok = add_data(paths, assets, error);
	if (ok && config->kind == LI_KIND_GTK)
		ok = add_schemas(paths, target, assets, error) && add_icons(paths, target, assets, error) &&
			add_languages(config, paths, target, assets, error);
	if (ok && config->icon != NULL)
		ok = add_icon(config, paths, target, app, error);
	if (ok && g_str_equal(target->sdk, "iphoneos"))
		ok = add_tools(target, app, error);
	if (ok && config->push_helper != NULL)
		ok = add_push_helper(config, paths, target, app, error);
	ok = ok && sign(config, paths, target, app, error);
	g_free(assets);
	g_free(executable);
	if (!ok) {
		g_free(app);
		return NULL;
	}
	return app;
}
