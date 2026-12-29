# The iOS backend of LibreiOS; see the notes in each file.
gdk_ios_sources = files([
  'gdkioscairocontext.c',
  'gdkiosclipboard.c',
  'gdkiosdevice.c',
  'gdkiosdisplay.c',
  'gdkiosdnd.c',
  'gdkiosevents.c',
  'gdkioskeymap.c',
  'gdkioskeysyms.c',
  'gdkiosmonitor.c',
  'gdkiospopup.c',
  'gdkiosroot.c',
  'gdkiosseat.c',
  'gdkiossettings.c',
  'gdkiossurface.c',
  'gdkiostextinput.c',
  'gdkiostoplevel.c',
  'gdkiosutils.c',
  'gdkiosview.c',
  'gdkiosvulkancontext.c',
])

gdk_ios_public_headers = files([
  'gdkios.h',
  'gdkiosdevice.h',
  'gdkiosdisplay.h',
  'gdkiosmonitor.h',
  'gdkiosseat.h',
  'gdkiossurface.h',
])

install_headers(gdk_ios_public_headers, subdir: 'gtk-4.0/gdk/ios/')

gdk_ios_deps = [
  dependency('appleframeworks', modules: ['UIKit', 'QuartzCore', 'CoreGraphics', 'Foundation', 'Metal', 'UniformTypeIdentifiers']),
]

libgdk_ios = static_library('gdk-ios',
  sources: [ gdk_ios_sources, gdk_gen_headers ],
  include_directories: [ confinc, gdkinc, ],
  c_args: [ libgdk_c_args, common_cflags, '-xobjective-c', '-fobjc-arc', ],
  dependencies: [ gdk_deps, gdk_ios_deps, accesskit_dep, ],
  gnu_symbol_visibility: symbol_visibility,
)
