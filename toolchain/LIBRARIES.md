# The libraries of the toolchain

`build.sh` builds these for each target from pinned sources: a tag, a commit or
a checksum in a file of `subprojects/`. "Patched" means that
`subprojects/packagefiles/` has a change of ours or of LibreDroid's.

## In the apps

An app contains only the libraries that its program links.

| library | version | licence | origin |
| --- | --- | --- | --- |
| accesskit-c | 0.24.0 | MIT or Apache-2.0 | github.com/AccessKit; patched |
| gsettings-desktop-schemas | 51.0 | LGPL-2.1-or-later | gnome.org; one file, in `schemas/` |
| GTK | 4.24.1 | LGPL-2.1-or-later | gnome.org; patched, with an iOS backend |
| libadwaita | 1.10.0 | LGPL-2.1-or-later | gnome.org; patched |
| ministream | 0.99.1 | LGPL-2.1-or-later | inside libadwaita |
| Adwaita icons | 51.0 | LGPL-3.0-only or CC-BY-SA-3.0 | gnome.org; the symbolic icons only |
| Pango | 1.58.2 | LGPL-2.1-or-later | gnome.org; patched |
| GLib | 2.90.1 | LGPL-2.1-or-later | gnome.org; patched |
| cairo | 1.18.2 | LGPL-2.1 or MPL-1.1 | freedesktop.org; patched |
| HarfBuzz | 14.4.0 | MIT ("Old MIT") | github.com/harfbuzz |
| FriBidi | 1.0.16 | LGPL-2.1-or-later | github.com/fribidi |
| gdk-pixbuf | 2.43.3 | LGPL-2.1-or-later | gnome.org |
| graphene | 1.11.1 | MIT | github.com/ebassi |
| libepoxy | 1.5.11 | MIT | github.com/anholt |
| MoltenVK | 1.4.2 | Apache-2.0 | github.com/KhronosGroup; its developers' own build |
| pixman | 0.43.4 | MIT | cairographics.org |
| libpng | 1.6.49 | libpng | github.com/pnggroup |
| libjpeg-turbo | 3.1.1 | BSD-3-Clause and IJG | github.com/libjpeg-turbo |
| libtiff | 4.7.0 | libtiff | osgeo.org |
| libffi | 3.5.2 | MIT | github.com/libffi |
| PCRE2 | 10.46 | BSD-3-Clause with PCRE2 exception | github.com/PCRE2Project; patched |
| proxy-libintl | 0.5 | LGPL-2.0-or-later | github.com/frida; patched, reads translations |
| json-glib | 1.10.8 | LGPL-2.1-or-later | gnome.org |
| libsoup | 3.8.1 | LGPL-2.0-or-later | gnome.org |
| glib-networking | 2.90.1 | LGPL-2.1-or-later, with an exception for OpenSSL | gnome.org |
| libpsl | 0.23.3 | MIT | github.com/rockdaboot |
| nghttp2 | 1.62.1 | MIT | github.com/nghttp2 |
| OpenSSL | 3.5.10 | Apache-2.0 | github.com/openssl; patched |
| SQLite | 3.54.1 | public domain | sqlite.org; patched |
| SQLCipher | 4.22.0 | BSD-3-Clause | github.com/sqlcipher; our Meson file |
| libsecret | 0.21.8.2 | LGPL-2.1-or-later | gnome.org; patched |
| cmark | 0.31.1 | BSD-2-Clause | github.com/commonmark; our Meson file |
| libqrencode | 4.1.1 | LGPL-2.1-or-later | github.com/fukuchi; our Meson file |
| libxml2 | 2.15.4 | MIT | gnome.org |
| libyaml | 0.2.5 | MIT | pyyaml.org |
| FFmpeg | 9.0.3 | LGPL-2.1-or-later | ffmpeg.org; only what reads and decodes, without the network and the GPL parts |
| dav1d | 1.6.0 | BSD-2-Clause | videolan.org |

zlib is the one of iOS. The backend's own files in `packagefiles/gtk-ios` are
LGPL-2.1-or-later, as GTK is; those with parts of gtk!10910 by taozuhong say so.

The libraries are static. The LGPL asks whoever gives an app to others to let
them link it again with a changed library: publish the program's source, or its
object files, and name these sources. The licences of the libraries in an app
must come with it.

## Only in the build

| tool | version | licence |
| --- | --- | --- |
| glslang | 16.7.0 | BSD-3-Clause and others, see its `LICENSE.txt` |
| gvdb | 2b42fc7 | LGPL-2.1-or-later; a part of GLib and GTK |
| sysprof | 02e50ef | not built |
