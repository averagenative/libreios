# libreios - C programs on GLib as iOS apps
# Copyright (C) 2026 Ben Doty
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# The symbolic icons of the Adwaita icon theme, which GTK and libadwaita
# apps use by name. The theme's own meson.build also installs cursors and
# full-colour icons (15 MB), and runs a GTK program of the build machine.

project('adwaita-icon-theme', version: '51.0', license: 'LGPL-3.0-only OR CC-BY-SA-3.0', meson_version: '>= 1.1')

theme_dir = get_option('datadir') / 'icons' / 'Adwaita'
install_data('index.theme', install_dir: theme_dir)
install_subdir('Adwaita/symbolic', install_dir: theme_dir)
install_data('COPYING', 'COPYING_CCBYSA3', 'COPYING_LGPL', install_dir: theme_dir)
