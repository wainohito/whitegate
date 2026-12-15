qt6 = import('qt6')
qt6_dep = dependency('qt6', modules: ['Core', 'Gui', 'Widgets', 'DBus', 'Network'])

moc = qt6.compile_moc(headers: 'client.h', dependencies: qt6_dep)

executable('whitegate', moc,
  'main.cpp', 'client.cpp', 'words.cpp', 'logpage.cpp', 'nowpage.cpp',
  'listenpage.cpp', 'aidialog.cpp', 'detaildialog.cpp', 'mainwindow.cpp',
  'blockedpage.cpp', 'rulespage.cpp', 'agent.cpp', 'adblockpage.cpp',
  'combokeys.cpp',
  dependencies: qt6_dep,
  install: true)

install_data('../data/whitegate.desktop',
  install_dir: get_option('datadir') / 'applications')
# The icon (drawn by macos/icon/make-icon.swift).
foreach size : ['16', '22', '24', '32', '48', '64', '128', '256', '512']
  dim = size + 'x' + size
  install_data('../data/icons/hicolor' / dim / 'apps' / 'whitegate.png',
    install_dir: get_option('datadir') / 'icons' / 'hicolor' / dim / 'apps')
endforeach
install_data('../data/whitegate-firstrun.desktop', '../data/whitegate-agent.desktop',
  install_dir: get_option('sysconfdir') / 'xdg' / 'autostart')
# The same two at login for Window Maker, which doesn't read xdg/autostart.
install_data('../data/windowmaker/whitegate-autostart',
  install_dir: get_option('datadir') / 'whitegate' / 'windowmaker', install_mode: 'rwxr-xr-x')
