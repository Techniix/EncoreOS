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
  executable('encore-ws', 'encore-ws.c',
    link_with : proto,
    dependencies : deps,
    c_args : xargs,
    install : true)
endif

executable('ws-probe', 'tests/ws-probe.c', link_with : proto,
  dependencies : m)
test('wsproto', executable('wsproto_test', 'tests/wsproto_test.c',
  link_with : proto))
test('wscursor', executable('wscursor_test', 'tests/wscursor_test.c',
  link_with : proto, dependencies : m), args : meson.current_build_dir() / 'cursor-theme')
