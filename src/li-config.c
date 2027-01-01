/* libreios - C programs on GLib as iOS apps
 * Copyright (C) 2026 Ben Doty
 * SPDX-License-Identifier: AGPL-3.0-or-later
 */

/* li-config.c - read libreios.yaml. An unknown key is an error, so that a
 * misspelled one is never ignored. */

#include "li-config.h"

#include <string.h>
#include <yaml.h>

G_DEFINE_QUARK(li-config-error-quark, li_config_error)

typedef struct {
	const gchar *key;	/* "section.key", or "key" */
	gsize offset;
	gboolean is_list;
	gboolean is_path;
} Field;

static const Field fields[] = {
	{ "app.name", G_STRUCT_OFFSET(LiConfig, name), FALSE, FALSE },
	{ "app.id", G_STRUCT_OFFSET(LiConfig, id), FALSE, FALSE },
	{ "app.version", G_STRUCT_OFFSET(LiConfig, version), FALSE, FALSE },
	{ "app.icon", G_STRUCT_OFFSET(LiConfig, icon), FALSE, TRUE },
	{ "app.background", G_STRUCT_OFFSET(LiConfig, background), FALSE, FALSE },
	{ "app.languages", G_STRUCT_OFFSET(LiConfig, languages), TRUE, FALSE },
	{ "app.orientation", G_STRUCT_OFFSET(LiConfig, orientation), FALSE, FALSE },
	{ "app.windows", G_STRUCT_OFFSET(LiConfig, windows), FALSE, FALSE },
	{ "app.push", G_STRUCT_OFFSET(LiConfig, push), FALSE, FALSE },
	{ "app.group", G_STRUCT_OFFSET(LiConfig, group), FALSE, FALSE },
	{ "app.push_helper", G_STRUCT_OFFSET(LiConfig, push_helper), FALSE, FALSE },
	{ "app.camera", G_STRUCT_OFFSET(LiConfig, camera), FALSE, FALSE },
	{ "app.microphone", G_STRUCT_OFFSET(LiConfig, microphone), FALSE, FALSE },
	{ "app.face_id", G_STRUCT_OFFSET(LiConfig, face_id), FALSE, FALSE },
	{ "build.system", G_STRUCT_OFFSET(LiConfig, system), FALSE, FALSE },
	{ "build.target", G_STRUCT_OFFSET(LiConfig, target), FALSE, FALSE },
	{ "build.options", G_STRUCT_OFFSET(LiConfig, options), TRUE, FALSE },
	{ "assets", G_STRUCT_OFFSET(LiConfig, assets), TRUE, TRUE },
	{ "web.args", G_STRUCT_OFFSET(LiConfig, args), TRUE, FALSE },
	{ "web.path", G_STRUCT_OFFSET(LiConfig, path), FALSE, FALSE },
	{ "server.address", G_STRUCT_OFFSET(LiConfig, address), FALSE, FALSE },
	{ "server.prompt", G_STRUCT_OFFSET(LiConfig, prompt), FALSE, FALSE },
	{ "signing.identity", G_STRUCT_OFFSET(LiConfig, identity), FALSE, FALSE },
	{ "signing.profile", G_STRUCT_OFFSET(LiConfig, profile), FALSE, TRUE },
	{ "signing.push_helper_profile", G_STRUCT_OFFSET(LiConfig, push_helper_profile), FALSE, TRUE },
	{ "release.identity", G_STRUCT_OFFSET(LiConfig, release_identity), FALSE, FALSE },
	{ "release.profile", G_STRUCT_OFFSET(LiConfig, release_profile), FALSE, TRUE },
	{ "release.push_helper_profile", G_STRUCT_OFFSET(LiConfig, release_push_helper_profile), FALSE, TRUE },
	{ "app.privacy", G_STRUCT_OFFSET(LiConfig, privacy), FALSE, TRUE },
	{ "app.encryption", G_STRUCT_OFFSET(LiConfig, encryption), FALSE, FALSE },
	{ "app.build", G_STRUCT_OFFSET(LiConfig, build_number), FALSE, FALSE }
};

static gboolean
fail(
	GError		**error,
	const gchar	*format,
	...
) G_GNUC_PRINTF(2, 3);

static gboolean
fail(
	GError		**error,
	const gchar	*format,
	...
)
{
	va_list args;
	gchar *text;

	va_start(args, format);
	text = g_strdup_vprintf(format, args);
	va_end(args);
	g_set_error_literal(error, LI_CONFIG_ERROR, LI_CONFIG_ERROR_INVALID, text);
	g_free(text);
	return FALSE;
}

static gchar *
resolve(
	const gchar	*base_dir,
	const gchar	*path
)
{
	if (g_str_has_prefix(path, "~/"))
		return g_build_filename(g_get_home_dir(), path + 2, NULL);
	return g_canonicalize_filename(path, base_dir);
}

static gboolean
set_scalar(
	LiConfig	*config,
	const gchar	*key,
	const gchar	*value,
	const gchar	*base_dir,
	GError		**error
)
{
	guint i;
	guint64 port;

	if (g_str_equal(key, "kind")) {
		if (g_str_equal(value, "web"))
			config->kind = LI_KIND_WEB;
		else if (g_str_equal(value, "gtk"))
			config->kind = LI_KIND_GTK;
		else
			return fail(error, "kind is \"%s\": use web or gtk", value);
		return TRUE;
	}
	if (g_str_equal(key, "mode")) {
		if (g_str_equal(value, "local"))
			config->mode = LI_MODE_LOCAL;
		else if (g_str_equal(value, "server"))
			config->mode = LI_MODE_SERVER;
		else
			return fail(error, "mode is \"%s\": use local or server", value);
		return TRUE;
	}
	if (g_str_equal(key, "web.open")) {
		if (!g_str_equal(value, "path") && !g_str_equal(value, "printed"))
			return fail(error, "web.open is \"%s\": use path or printed", value);
		config->open_printed = g_str_equal(value, "printed");
		return TRUE;
	}
	if (g_str_equal(key, "web.port")) {
		if (!g_ascii_string_to_unsigned(value, 10, 1024, 65535, &port, NULL))
			return fail(error, "web.port is \"%s\": use 1024 to 65535", value);
		config->port = (guint)port;
		return TRUE;
	}
	for (i = 0; i < G_N_ELEMENTS(fields); i++) {
		if (!g_str_equal(key, fields[i].key))
			continue;
		if (fields[i].is_list)
			return fail(error, "%s must be a list", key);
		if (*value == '\0')
			return fail(error, "%s is empty", key);
		g_free(G_STRUCT_MEMBER(gchar *, config, fields[i].offset));
		G_STRUCT_MEMBER(gchar *, config, fields[i].offset) =
			fields[i].is_path ? resolve(base_dir, value) : g_strdup(value);
		return TRUE;
	}
	return fail(error, "unknown key: %s", key);
}

static gboolean
set_list(
	LiConfig	*config,
	yaml_document_t	*document,
	const gchar	*key,
	yaml_node_t	*node,
	const gchar	*base_dir,
	GError		**error
)
{
	guint i;
	yaml_node_item_t *item;

	for (i = 0; i < G_N_ELEMENTS(fields); i++) {
		if (!g_str_equal(key, fields[i].key))
			continue;
		if (!fields[i].is_list)
			return fail(error, "%s must be one value", key);
		for (item = node->data.sequence.items.start; item < node->data.sequence.items.top; item++) {
			yaml_node_t *child = yaml_document_get_node(document, *item);
			const gchar *value;

			if (child->type != YAML_SCALAR_NODE)
				return fail(error, "%s must be a list of values", key);
			value = (const gchar *)child->data.scalar.value;
			g_ptr_array_add(G_STRUCT_MEMBER(GPtrArray *, config, fields[i].offset),
				fields[i].is_path ? resolve(base_dir, value) : g_strdup(value));
		}
		return TRUE;
	}
	return fail(error, "unknown key: %s", key);
}

static gboolean
read_mapping(
	LiConfig	*config,
	yaml_document_t	*document,
	yaml_node_t	*node,
	const gchar	*section,
	const gchar	*base_dir,
	GError		**error
)
{
	yaml_node_pair_t *pair;

	for (pair = node->data.mapping.pairs.start; pair < node->data.mapping.pairs.top; pair++) {
		yaml_node_t *name = yaml_document_get_node(document, pair->key);
		yaml_node_t *value = yaml_document_get_node(document, pair->value);
		gchar *key;
		gboolean ok;

		if (name->type != YAML_SCALAR_NODE)
			return fail(error, "a key must be a name");
		key = section == NULL ? g_strdup((const gchar *)name->data.scalar.value) :
			g_strdup_printf("%s.%s", section, (const gchar *)name->data.scalar.value);
		/* kind can come later in the file: check() looks at this */
		if (g_str_equal(key, "web"))
			config->has_web = TRUE;
		if (value->type == YAML_SCALAR_NODE)
			ok = set_scalar(config, key, (const gchar *)value->data.scalar.value, base_dir, error);
		else if (value->type == YAML_SEQUENCE_NODE)
			ok = set_list(config, document, key, value, base_dir, error);
		else if (section == NULL)
			ok = read_mapping(config, document, value, key, base_dir, error);
		else
			ok = fail(error, "%s must not be a section", key);
		g_free(key);
		if (!ok)
			return FALSE;
	}
	return TRUE;
}

static gboolean
check(
	const LiConfig	*config,
	GError		**error
)
{
	guint i;

	if (config->name == NULL || config->id == NULL || config->version == NULL)
		return fail(error, "app needs name, id and version");
	if (!g_regex_match_simple("^[A-Za-z][A-Za-z0-9-]*(\\.[A-Za-z0-9-]+)+$", config->id, G_REGEX_DOLLAR_ENDONLY, 0))
		return fail(error, "app.id is \"%s\": use a name like org.example.app", config->id);
	if (!g_regex_match_simple("^[0-9]+\\.[0-9]+\\.[0-9]+$", config->version, G_REGEX_DOLLAR_ENDONLY, 0))
		return fail(error, "app.version is \"%s\": use MAJOR.MINOR.PATCH", config->version);
	if (config->background != NULL &&
	    !g_regex_match_simple("^#[0-9A-Fa-f]{6}$", config->background, G_REGEX_DOLLAR_ENDONLY, 0))
		return fail(error, "app.background is \"%s\": use \"#RRGGBB\"", config->background);
	if (config->orientation != NULL && !g_str_equal(config->orientation, "portrait") &&
	    !g_str_equal(config->orientation, "landscape"))
		return fail(error, "app.orientation is \"%s\": use portrait or landscape", config->orientation);
	if (config->push != NULL && !g_str_equal(config->push, "development") &&
	    !g_str_equal(config->push, "production"))
		return fail(error, "app.push is \"%s\": use development or production", config->push);
	if (config->push != NULL && config->kind != LI_KIND_GTK)
		return fail(error, "app.push is only for kind: gtk");
	if (config->windows != NULL && !g_str_equal(config->windows, "one") && !g_str_equal(config->windows, "several"))
		return fail(error, "app.windows is \"%s\": use one or several", config->windows);
	if (g_strcmp0(config->windows, "several") == 0 && config->kind != LI_KIND_GTK)
		return fail(error, "app.windows: several is only for kind: gtk");
	if (g_strcmp0(config->windows, "several") == 0 && config->orientation != NULL)
		return fail(error, "app.windows: several needs every direction: remove app.orientation");
	for (i = 0; i < config->languages->len; i++)
		if (!g_regex_match_simple("^[a-z]{2,3}(_[A-Z]{2})?(@[a-z]+)?$", g_ptr_array_index(config->languages, i),
			G_REGEX_DOLLAR_ENDONLY, 0))
			return fail(error, "app.languages has \"%s\": use a name like de or pt_BR",
				(const gchar *)g_ptr_array_index(config->languages, i));
	if (config->path[0] != '/')
		return fail(error, "web.path must start with /");
	if ((config->identity == NULL) != (config->profile == NULL))
		return fail(error, "signing needs identity and profile");
	if ((config->release_identity == NULL) != (config->release_profile == NULL))
		return fail(error, "release needs identity and profile");
	if (config->group != NULL &&
	    !g_regex_match_simple("^group(\\.[A-Za-z0-9-]+)+$", config->group, G_REGEX_DOLLAR_ENDONLY, 0))
		return fail(error, "app.group is \"%s\": use a name like group.org.example.app", config->group);
	if (config->push_helper != NULL) {
		gsize length = strlen(config->id);

		/* iOS starts no helper with another name */
		if (!g_str_has_prefix(config->push_helper, config->id) ||
		    !g_regex_match_simple("^\\.[A-Za-z0-9-]+$", config->push_helper + length, G_REGEX_DOLLAR_ENDONLY, 0))
			return fail(error, "app.push_helper is \"%s\": use a name like %s.notify",
				config->push_helper, config->id);
		if (config->push == NULL || config->group == NULL)
			return fail(error, "app.push_helper needs app.push and app.group");
	}
	if ((config->push_helper != NULL && config->identity != NULL) != (config->push_helper_profile != NULL))
		return fail(error, "signing.push_helper_profile belongs to app.push_helper and signing.identity");
	if ((config->push_helper != NULL && config->release_identity != NULL) !=
	    (config->release_push_helper_profile != NULL))
		return fail(error, "release.push_helper_profile belongs to app.push_helper and release.identity");
	/* "yes" or "none" would reach Apple as a code that it never gave */
	if (config->encryption != NULL && strcmp(config->encryption, "exempt") != 0 &&
	    !g_regex_match_simple("^(?=.*[0-9])[A-Za-z0-9-]{8,}$", config->encryption, G_REGEX_DOLLAR_ENDONLY, 0))
		return fail(error, "app.encryption is \"%s\": use \"exempt\", or the code that Apple gave you", config->encryption);
	if (config->build_number != NULL &&
	    !g_regex_match_simple("^[0-9]+(\\.[0-9]+){0,2}$", config->build_number, G_REGEX_DOLLAR_ENDONLY, 0))
		return fail(error, "app.build is \"%s\": use a number", config->build_number);
	if (config->kind == LI_KIND_GTK) {
		if (config->has_web)
			return fail(error, "web is only for kind: web");
		if (config->mode == LI_MODE_SERVER)
			return fail(error, "mode: server is only for kind: web");
	}
	if (config->mode == LI_MODE_SERVER) {
		if (config->target != NULL || config->system != NULL || config->port != 0 || config->args->len > 0)
			return fail(error, "mode: server has no program: remove build, web.port and web.args");
		if (config->address != NULL && !g_str_has_prefix(config->address, "https://"))
			return fail(error, "server.address must start with https://");
		return TRUE;
	}
	if (config->address != NULL || config->prompt != NULL)
		return fail(error, "server is only for mode: server");
	if (config->system == NULL || config->target == NULL)
		return fail(error, "build needs system and target");
	if (!g_str_equal(config->system, "make") && !g_str_equal(config->system, "meson"))
		return fail(error, "build.system is \"%s\": use make or meson", config->system);
	if (g_path_is_absolute(config->target) || strstr(config->target, "..") != NULL)
		return fail(error, "build.target must be a path in the build");
	if (config->kind == LI_KIND_WEB && config->port == 0)
		return fail(error, "web.port is not set");
	return TRUE;
}

LiConfig *
li_config_load_from_data(
	const gchar	*data,
	gsize		 length,
	const gchar	*base_dir,
	GError		**error
)
{
	LiConfig *config = g_new0(LiConfig, 1);
	yaml_parser_t parser;
	yaml_document_t document;
	yaml_node_t *root;
	gboolean ok = FALSE;

	config->options = g_ptr_array_new_with_free_func(g_free);
	config->assets = g_ptr_array_new_with_free_func(g_free);
	config->args = g_ptr_array_new_with_free_func(g_free);
	config->languages = g_ptr_array_new_with_free_func(g_free);
	config->path = g_strdup("/");

	yaml_parser_initialize(&parser);
	yaml_parser_set_input_string(&parser, (const unsigned char *)data, length);
	if (!yaml_parser_load(&parser, &document)) {
		fail(error, "line %u: %s", (guint)parser.problem_mark.line + 1,
			parser.problem != NULL ? parser.problem : "not YAML");
	} else {
		root = yaml_document_get_root_node(&document);
		if (root == NULL || root->type != YAML_MAPPING_NODE)
			fail(error, "the file has no keys");
		else
			ok = read_mapping(config, &document, root, NULL, base_dir, error) && check(config, error);
		yaml_document_delete(&document);
	}
	yaml_parser_delete(&parser);
	if (!ok) {
		li_config_free(config);
		return NULL;
	}
	return config;
}

LiConfig *
li_config_load(
	const gchar	*path,
	GError		**error
)
{
	gchar *data;
	gsize length;
	gchar *base_dir;
	gchar *full;
	LiConfig *config;

	if (!g_file_get_contents(path, &data, &length, error))
		return NULL;
	/* "-c other.yaml": the paths in it need the whole one */
	full = g_canonicalize_filename(path, NULL);
	base_dir = g_path_get_dirname(full);
	config = li_config_load_from_data(data, length, base_dir, error);
	if (config == NULL)
		g_prefix_error(error, "%s: ", path);
	g_free(base_dir);
	g_free(full);
	g_free(data);
	return config;
}

void
li_config_free(LiConfig *config)
{
	if (config == NULL)
		return;
	g_free(config->name);
	g_free(config->id);
	g_free(config->version);
	g_free(config->icon);
	g_free(config->system);
	g_free(config->target);
	g_ptr_array_unref(config->options);
	g_ptr_array_unref(config->assets);
	g_ptr_array_unref(config->args);
	g_ptr_array_unref(config->languages);
	g_free(config->path);
	g_free(config->address);
	g_free(config->prompt);
	g_free(config->background);
	g_free(config->orientation);
	g_free(config->windows);
	g_free(config->push);
	g_free(config->group);
	g_free(config->push_helper);
	g_free(config->push_helper_profile);
	g_free(config->release_push_helper_profile);
	g_free(config->camera);
	g_free(config->microphone);
	g_free(config->face_id);
	g_free(config->identity);
	g_free(config->profile);
	g_free(config->release_identity);
	g_free(config->release_profile);
	g_free(config->privacy);
	g_free(config->encryption);
	g_free(config->build_number);
	g_free(config);
}
