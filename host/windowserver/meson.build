project('encore-ws', 'c',
  version : '0.1',
  license : 'MIT',
  default_options : ['c_std=c11', 'warning_level=2', 'werror=true'])

add_project_arguments('-DWLR_USE_UNSTABLE', '-Wno-unused-parameter',
  language : 'c')

cc = meson.get_compiler('c')
m = cc.find_library('m')

proto = static_library('wsproto', 'wsproto.c', 'wscursor.c', dependencies : m)

wlroots = dependency('wlroots-0.20', required : get_option('server'))
if wlroots.found()
  deps = [wlroots, dependency('wayland-server'), dependency('xkbcommon'),
    dependency('pixman-1'), dependency('libdrm'), m]
  # X11 apps through Xwayland, when wlroots was built with it
  if wlroots.get_variable(pkgconfig : 'have_xwayland', default_value : 'false') == 'true'
    xargs = ['-DENCORE_WS_XWAYLAND']
    deps += dependency('xcb')
  else
    xargs = []
  endif
  scanner = find_program(dependency('wayland-scanner', native : true).get_variable('wayland_scanner'), native : true)
  gtk_shell = [
    custom_target('gtk-shell1-c', input : 'gtk-shell1.xml', output : 'gtk-shell1-protocol.c',
      command : [scanner, 'private-code', '@INPUT@', '@OUTPUT@']),
    custom_target('gtk-shell1-h', input : 'gtk-shell1.xml', output : 'gtk-shell1-protocol.h',
      command : [scanner, 'server-header', '@INPUT@', '@OUTPUT@']),
    custom_target('kwin-appmenu-c', input : 'kwin-appmenu.xml', output : 'kwin-appmenu-protocol.c',
      command : [scanner, 'private-code', '@INPUT@', '@OUTPUT@']),
    custom_target('kwin-appmenu-h', input : 'kwin-appmenu.xml', output : 'kwin-appmenu-protocol.h',
      command : [scanner, 'server-header', '@INPUT@', '@OUTPUT@'])]
  executable('encore-ws', 'encore-ws.c', 'gtkshell.c', gtk_shell,
    link_with : proto,
    dependencies : deps,
    c_args : xargs,
    install : true)
endif

# loaded into Linux apps (linux-run): Mac OS's Open and Save for GTK 3's
# older file dialog
gtkfiles = shared_library('gtkfiles', 'gtkfiles.c',
  name_prefix : '',
  override_options : ['c_std=gnu11'],
  install : true,
  install_dir : get_option('prefix') / 'lib/encoreos/linux')
# any program must be able to load it
test('gtkfiles', find_program('env'),
  depends : gtkfiles,
  args : ['LD_BIND_NOW=1', 'LD_PRELOAD=' + gtkfiles.full_path(), 'sh', '-c', 'test -z "$(ls / 2>&1 >/dev/null)"'])

executable('ws-probe', 'tests/ws-probe.c', link_with : proto,
  dependencies : m)
test('wsproto', executable('wsproto_test', 'tests/wsproto_test.c',
  link_with : proto))
test('wscursor', executable('wscursor_test', 'tests/wscursor_test.c',
  link_with : proto, dependencies : m), args : meson.current_build_dir() / 'cursor-theme')
