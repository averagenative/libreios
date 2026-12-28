# libreios - C programs on GLib as iOS apps
# Copyright (C) 2026 Ben Doty
# SPDX-License-Identifier: AGPL-3.0-or-later
#
# MoltenVK, Vulkan on Apple's Metal, as its developers built it. This only
# installs the library for the target, with the headers. The version is that of
# the Vulkan headers.

project('moltenvk', 'c', version: '1.4.357', license: 'Apache-2.0', meson_version: '>= 1.1')

simulator = host_machine.subsystem() == 'ios-simulator'
slice = meson.project_source_root() / 'MoltenVK/static/MoltenVK.xcframework' / (
  simulator ? 'ios-arm64_x86_64-simulator' : 'ios-arm64')
system_libs = ['-lc++']
foreach framework : ['Metal', 'IOSurface', 'QuartzCore', 'CoreGraphics', 'Foundation', 'UIKit']
  system_libs += ['-framework', framework]
endforeach

install_data(slice / 'libMoltenVK.a', install_dir: get_option('libdir'))
install_subdir('MoltenVK/include/vulkan', install_dir: get_option('includedir'))
install_subdir('MoltenVK/include/vk_video', install_dir: get_option('includedir'))
import('pkgconfig').generate(
  name: 'vulkan',
  description: 'Vulkan on Metal, by MoltenVK',
  version: meson.project_version(),
  libraries: ['-L${libdir}', '-lMoltenVK'] + system_libs,
)
# GTK is a static library too: only the program links, with vulkan.pc
vulkan_dep = declare_dependency(
  include_directories: include_directories('MoltenVK/include', is_system: true),
  version: meson.project_version(),
)
