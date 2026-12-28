project('gtk-demo', 'c', version: '0.1.0', license: 'AGPL-3.0-or-later')
# On Linux GIO finds its TLS by itself; in an iOS app it must be linked
tls = dependency('libreios-tls', required: false)
resources = import('gnome').compile_resources('demo-resources', 'demo.gresource.xml', c_name: 'demo')
subdir('po')
executable('gtk-demo', 'main.c', resources, dependencies: [dependency('gtk4', version: '>= 4.14'), tls],
  export_dynamic: true, install: true)
