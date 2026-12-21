project('whitegate', ['c', 'cpp'],
  version: '0.3.2',
  license: 'MIT',
  default_options: ['c_std=gnu11', 'cpp_std=c++17', 'warning_level=2', 'buildtype=debugoptimized'])

add_project_arguments('-DWG_VERSION="' + meson.project_version() + '"', language: ['c', 'cpp'])
add_project_arguments('-Wno-unused-parameter', language: ['c', 'cpp'])

glib = dependency('glib-2.0')
gio = dependency('gio-2.0')
gio_unix = dependency('gio-unix-2.0')
json_glib = dependency('json-glib-1.0')
mnl = dependency('libmnl')
nflog = dependency('libnetfilter_log')
nfqueue = dependency('libnetfilter_queue')
psl = dependency('libpsl')
soup = dependency('libsoup-3.0')
conntrack = dependency('libnetfilter_conntrack')
nftables = dependency('libnftables')
sqlite = dependency('sqlite3')

libexecdir = get_option('prefix') / get_option('libexecdir') / 'whitegate'
defaultsdir = get_option('prefix') / get_option('datadir') / 'whitegate' / 'defaults.d'
add_project_arguments('-DWG_DEFAULTS_DIR="' + defaultsdir + '"', language: ['c', 'cpp'])
add_project_arguments('-DWG_FETCH="' + libexecdir / 'whitegate-fetch' + '"', language: ['c', 'cpp'])

wg_core = static_library('wgcore',
  'daemon/addr.c', 'daemon/dns.c', 'daemon/sockdiag.c', 'daemon/proc.c',
  'daemon/appinfo.c', 'daemon/store.c', 'daemon/nft.c', 'daemon/dbus.c',
  'daemon/attrib.c', 'daemon/rules.c', 'daemon/queue.c', 'daemon/site.c',
  'daemon/adblock.c', 'daemon/traffic.c', 'daemon/conntrack.c',
  dependencies: [glib, gio, gio_unix, json_glib, mnl, nfqueue, psl, conntrack, sqlite, nftables])

executable('whitegated', 'daemon/main.c',
  link_with: wg_core,
  dependencies: [glib, gio, gio_unix, json_glib, mnl, nflog, nfqueue, psl, conntrack, sqlite, nftables],
  install: true, install_dir: libexecdir)

executable('whitegate-fetch', 'daemon/fetch.c',
  dependencies: [glib, soup],
  install: true, install_dir: libexecdir)

executable('whitegatectl', 'cli/whitegatectl.c',
  dependencies: [glib, gio, json_glib],
  install: true)

install_data('data/defaults/10-debian.json', install_dir: defaultsdir)

# Where systemd looks for units (Debian 12: /lib/systemd/system; there
# debhelper enables the service only from that directory).
systemd_dep = dependency('systemd', required: false)
unitdir = systemd_dep.found() ? systemd_dep.get_variable(pkgconfig: 'systemdsystemunitdir') \
  : get_option('prefix') / 'lib' / 'systemd' / 'system'
install_data('data/whitegated.service', install_dir: unitdir)
install_data('data/org.whitegate.Daemon1.conf',
  install_dir: get_option('datadir') / 'dbus-1' / 'system.d')

test('dns', executable('test-dns', 'tests/test_dns.c', 'daemon/dns.c', 'daemon/addr.c',
  dependencies: [glib, json_glib], build_by_default: false))
test('sockdiag', executable('test-sockdiag', 'tests/test_sockdiag.c', 'daemon/sockdiag.c',
  dependencies: [glib, json_glib, mnl], build_by_default: false))
test('traffic', executable('test-traffic', 'tests/test_traffic.c',
  link_with: wg_core, dependencies: [glib, gio, json_glib, sqlite], build_by_default: false))
test('appinfo', executable('test-appinfo', 'tests/test_appinfo.c',
  link_with: wg_core, dependencies: [glib, gio, json_glib], build_by_default: false))
test('addr', executable('test-addr', 'tests/test_addr.c', 'daemon/addr.c',
  dependencies: [glib, json_glib], build_by_default: false))

if get_option('ui')
  subdir('ui')
endif
