# libreios - C programs on GLib as iOS apps
# Copyright (C) 2026 Ben Doty
# SPDX-License-Identifier: AGPL-3.0-or-later

"""Copies what a Meson project installs in share/ into an app.

usage: install-data.py BUILD ASSETS

"meson install" would build everything first, also what an app has no use for:
libraries, tests, manuals. This builds only the files that it copies.
"""

import json
import os
import shutil
import subprocess
import sys

# for a desktop or for developers; translations are for app.languages
UNUSED = ('applications', 'appdata', 'metainfo', 'dbus-1', 'help', 'man', 'doc', 'gtk-doc', 'devhelp', 'locale',
          'pkgconfig', 'gir-1.0', 'vala', 'aclocal', 'bash-completion', 'zsh', 'fish', 'thumbnailers',
          'gnome-shell', 'installed-tests')


def main():
    build, assets = sys.argv[1:]
    with open(os.path.join(build, 'meson-info', 'intro-install_plan.json'), encoding='utf-8') as f:
        plan = json.load(f)
    with open(os.path.join(build, 'meson-info', 'intro-buildoptions.json'), encoding='utf-8') as f:
        options = {o['name']: o['value'] for o in json.load(f)}
    share = os.path.join(options['prefix'], options['datadir'])
    copies = []
    for kind, files in plan.items():
        if kind in ('headers', 'man'):
            continue
        for source, entry in files.items():
            to = entry['destination'].replace('{datadir}', share).replace('{prefix}', options['prefix'])
            place = os.path.relpath(to, share)
            if '{' in to or place.startswith('..') or place.split(os.sep)[0] in UNUSED:
                continue
            copies.append((source, os.path.join(assets, 'share', place), entry))
    build = os.path.realpath(build)
    made = [os.path.relpath(os.path.realpath(s), build) for s, _, _ in copies
            if os.path.realpath(s).startswith(build + os.sep) and not os.path.isfile(s + '.in')]
    listed = subprocess.run(['ninja', '-C', build, '-t', 'targets', 'all'],
                            check=True, capture_output=True, text=True).stdout
    known = {line.rsplit(': ', 1)[0] for line in listed.splitlines()}
    made = [m for m in made if m in known]
    if made:
        subprocess.run(['ninja', '-C', build] + made, check=True)
    for source, to, entry in copies:
        os.makedirs(os.path.dirname(to), exist_ok=True)
        if os.path.isdir(source):
            skip = {os.path.normpath(os.path.join(source, p))
                    for p in entry.get('exclude_files', []) + entry.get('exclude_dirs', [])}
            shutil.copytree(source, to, dirs_exist_ok=True, ignore=lambda folder, names: [
                n for n in names if os.path.normpath(os.path.join(folder, n)) in skip])
        else:
            shutil.copyfile(source, to)


main()
