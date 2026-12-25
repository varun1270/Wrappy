src = [
    'src/main.c',
    'src/annotations.c',
    'src/adb/adb.c',
    'src/adb/adb_device.c',
    'src/adb/adb_parser.c',
    'src/adb/adb_tunnel.c',
    'src/audio_player.c',
    'src/audio_regulator.c',
    'src/bug_report.c',
    'src/cli.c',
    'src/clock.c',
    'src/compat.c',
    'src/control_msg.c',
    'src/controller.c',
    'src/decoder.c',
    'src/demuxer.c',
    'src/device_info.c',
    'src/device_msg.c',
    'src/device_tasks.c',
    'src/disconnect.c',
    'src/egl.c',
    'src/events.c',
    'src/file_pusher.c',
    'src/fps_counter.c',
    'src/frame_buffer.c',
    'src/game_keys.c',
    'src/hwdec.c',
    'src/icon.c',
    'src/input_manager.c',
    'src/keyboard_sdk.c',
    'src/live_recorder.c',
    'src/macro.c',
    'src/mouse_capture.c',
    'src/mouse_sdk.c',
    'src/opengl.c',
    'src/options.c',
    'src/packet_merger.c',
    'src/phone3d.c',
    'src/phone3d_backs.c',
    'src/phone3d_capture.c',
    'src/phone3d_list.c',
    'src/phone3d_menu.c',
    'src/phone3d_model.c',
    'src/phone3d_paint.c',
    'src/phone3d_settings.c',
    'src/phone3d_skin.c',
    'src/phone3d_tools.c',
    'src/phone3d_ui.c',
    'src/qr_code.c',
    'src/showcase.c',
    'src/video_encoder.c',
    'src/receiver.c',
    'src/recorder.c',
    'src/wrappy.c',
    'src/screen.c',
    'src/sdl_hints.c',
    'src/server.c',
    'src/text_image.c',
    'src/texture.c',
    'src/version.c',
    'src/video_regulator.c',
    'src/hid/hid_gamepad.c',
    'src/hid/hid_keyboard.c',
    'src/hid/hid_mouse.c',
    'src/interop/interop.c',
    'src/interop/interop_software.c',
    'src/trait/frame_source.c',
    'src/trait/packet_source.c',
    'src/uhid/gamepad_uhid.c',
    'src/uhid/keyboard_uhid.c',
    'src/uhid/mouse_uhid.c',
    'src/uhid/uhid_output.c',
    'src/util/acksync.c',
    'src/util/audiobuf.c',
    'src/util/average.c',
    'src/util/env.c',
    'src/util/file.c',
    'src/util/intmap.c',
    'src/util/intr.c',
    'src/util/log.c',
    'src/util/memory.c',
    'src/util/net.c',
    'src/util/net_intr.c',
    'src/util/process.c',
    'src/util/process_intr.c',
    'src/util/rand.c',
    'src/util/sdl.c',
    'src/util/strbuf.c',
    'src/util/str.c',
    'src/util/term.c',
    'src/util/thread.c',
    'src/util/tick.c',
    'src/util/timeout.c',
]

feature_test_macros = [
    '-D_GNU_SOURCE',
    '-D_POSIX_C_SOURCE=200809L',
    '-D_XOPEN_SOURCE=700',
]

conf = configuration_data()

if host_machine.system() == 'windows'
    windows = import('windows')
    src += [
        'src/util/command.c',
        'src/sys/win/file.c',
        'src/sys/win/process.c',
        windows.compile_resources('wrappy-windows.rc'),
    ]
    feature_test_macros += [
        '-D_WIN32_WINNT=0x0600',
        '-DWINVER=0x0600',
    ]
else
    src += [
        'src/sys/unix/file.c',
        'src/sys/unix/process.c',
    ]
    if host_machine.system() == 'darwin'
        feature_test_macros += '-D_DARWIN_C_SOURCE'
    endif
endif

if host_machine.system() == 'darwin'
    # only available in Objective-C
    add_languages('objc')
    src += [ 'src/text_recognition.m' ]
else
    src += [ 'src/text_recognition.c' ]
endif


add_project_arguments(feature_test_macros, language: 'c')

v4l2_support = get_option('v4l2') and host_machine.system() == 'linux'
if v4l2_support
    src += [ 'src/v4l2_sink.c' ]
endif

vaapi_support = get_option('vaapi') and host_machine.system() == 'linux'
if vaapi_support
    src += [ 'src/interop/interop_vaapi.c' ]
endif

d3d11va_support = get_option('d3d11va') and host_machine.system() == 'windows'
if d3d11va_support
    src += [ 'src/interop/interop_d3d11va.c' ]
endif

videotoolbox_support = get_option('videotoolbox') \
                       and host_machine.system() == 'darwin'
if videotoolbox_support
    src += [ 'src/interop/interop_videotoolbox.c' ]
endif

usb_support = get_option('usb')
if usb_support
    src += [
        'src/usb/aoa_hid.c',
        'src/usb/gamepad_aoa.c',
        'src/usb/keyboard_aoa.c',
        'src/usb/mouse_aoa.c',
        'src/usb/wrappy_otg.c',
        'src/usb/usb.c',
    ]
endif

cc = meson.get_compiler('c')

static = get_option('static')

dependencies = [
    dependency('libavformat', version: '>= 60.3', static: static),
    dependency('libavcodec', version: '>= 60.3', static: static),
    dependency('libavutil', version: '>= 58.2', static: static),
    dependency('libswresample', static: static),
    dependency('sdl3', version: '>= 3.4.0', static: static),
    cc.find_library('m', required: false),
]

if v4l2_support
    dependencies += dependency('libavdevice', static: static)
endif

if vaapi_support
    libdrm_dep = dependency('libdrm')
    dependencies += libdrm_dep.partial_dependency(compile_args: true,
                                                  includes: true)
    if static
        # libva and libdrm are loaded at runtime by a shim (which only needs
        # their headers), so that the static binary does not depend on them
        libva_drm_dep = dependency('libva-drm')
        dependencies += libva_drm_dep.partial_dependency(compile_args: true,
                                                         includes: true)
        # "required: false" because dlopen() may be provided by libc itself
        dependencies += cc.find_library('dl', required: false)
        src += [ 'src/vaapi_shim.c' ]
    endif
endif

if usb_support
    dependencies += dependency('libusb-1.0', static: static)
endif

if host_machine.system() == 'windows'
    dependencies += cc.find_library('mingw32')
    dependencies += cc.find_library('ws2_32')
endif

if host_machine.system() == 'darwin'
    dependencies += dependency('appleframeworks',
                               modules: ['CoreFoundation', 'CoreGraphics',
                                         'CoreText', 'Foundation', 'Vision'])
endif

check_functions = [
    'strdup',
    'asprintf',
    'vasprintf',
    'nrand48',
    'jrand48',
    'reallocarray',
]

foreach f : check_functions
  if cc.has_function(f)
    define = 'HAVE_' + f.underscorify().to_upper()
    conf.set(define, true)
  endif
endforeach

conf.set('HAVE_SOCK_CLOEXEC', host_machine.system() != 'windows' and
                              cc.has_header_symbol('sys/socket.h', 'SOCK_CLOEXEC'))

# the version, updated on release
conf.set_quoted('WRAPPY_VERSION', meson.project_version())

# the prefix used during configuration (meson --prefix=PREFIX)
conf.set_quoted('PREFIX', get_option('prefix'))

# build a "portable" version (with wrappy-server accessible from the same
# directory as the executable)
conf.set('PORTABLE', get_option('portable'))

# the default client TCP port range for the "adb reverse" tunnel
# overridden by option --port
conf.set('DEFAULT_LOCAL_PORT_RANGE_FIRST', '27183')
conf.set('DEFAULT_LOCAL_PORT_RANGE_LAST', '27199')

# run a server debugger and wait for a client to be attached
conf.set('SERVER_DEBUGGER', get_option('server_debugger'))

# enable V4L2 support (linux only)
conf.set('HAVE_V4L2', v4l2_support)

# enable VA-API hardware decoding (linux only)
conf.set('HAVE_VAAPI', vaapi_support)

# enable D3D11 hardware decoding (windows only)
conf.set('HAVE_D3D11VA', d3d11va_support)

# enable VideoToolbox hardware decoding (macOS only)
conf.set('HAVE_VIDEOTOOLBOX', videotoolbox_support)

# enable HID over AOA support (linux only)
conf.set('HAVE_USB', usb_support)

configure_file(configuration: conf, output: 'config.h')

src_dir = include_directories('src')

executable('wrappy', src,
           dependencies: dependencies,
           include_directories: src_dir,
           install: true,
           c_args: [])

# <https://mesonbuild.com/Builtin-options.html#directories>
datadir = get_option('datadir') # by default 'share'

install_man('wrappy.1')
install_data('data/wrappy.png',
             install_dir: datadir / 'icons/hicolor/256x256/apps')
install_data('data/disconnected.png',
             install_dir: datadir / 'icons/hicolor/256x256/apps')
install_data('data/zsh-completion/_wrappy',
             install_dir: datadir / 'zsh/site-functions')
install_data('data/bash-completion/wrappy',
             install_dir: datadir / 'bash-completion/completions')

# Desktop entry file for application launchers
if host_machine.system() == 'linux'
    # Install a launcher (ex: /usr/local/share/applications/wrappy.desktop)
    install_data('data/wrappy.desktop',
                 install_dir: datadir / 'applications')
    install_data('data/wrappy-console.desktop',
                 install_dir: datadir / 'applications')
endif


### TESTS

# do not build tests in release (assertions would not be executed at all)
if get_option('buildtype') == 'debug'
    tests = [
        ['test_adb_parser', [
            'tests/test_adb_parser.c',
            'src/adb/adb_device.c',
            'src/adb/adb_parser.c',
            'src/util/str.c',
            'src/util/strbuf.c',
        ]],
        ['test_binary', [
            'tests/test_binary.c',
        ]],
        ['test_audiobuf', [
            'tests/test_audiobuf.c',
            'src/util/audiobuf.c',
            'src/util/memory.c',
        ]],
        ['test_cli', [
            'tests/test_cli.c',
            'src/cli.c',
            'src/options.c',
            'src/phone3d_model.c',
            'src/util/log.c',
            'src/util/net.c',
            'src/util/str.c',
            'src/util/strbuf.c',
            'src/util/term.c',
        ]],
        ['test_command_windows', [
          'tests/test_command_windows.c',
          'src/util/command.c',
          'src/util/str.c',
          'src/util/strbuf.c',
        ]],
        ['test_control_msg_serialize', [
            'tests/test_control_msg_serialize.c',
            'src/control_msg.c',
            'src/util/str.c',
            'src/util/strbuf.c',
        ]],
        ['test_device_info', [
            'tests/test_device_info.c',
            'src/device_info.c',
            'src/util/log.c',
        ]],
        ['test_device_msg_deserialize', [
            'tests/test_device_msg_deserialize.c',
            'src/device_msg.c',
        ]],
        ['test_live_recorder', [
            'tests/test_live_recorder.c',
            'src/live_recorder.c',
            'src/options.c',
            'src/recorder.c',
            'src/util/log.c',
            'src/util/memory.c',
            'src/util/str.c',
            'src/util/strbuf.c',
            'src/util/thread.c',
            'src/util/tick.c',
        ]],
        ['test_orientation', [
            'tests/test_orientation.c',
            'src/options.c',
        ]],
        ['test_phone3d', [
            'tests/test_phone3d.c',
            'src/phone3d.c',
            'src/phone3d_backs.c',
            'src/phone3d_model.c',
            'src/phone3d_paint.c',
            'src/phone3d_skin.c',
            'src/util/log.c',
            'src/util/thread.c',
            'src/util/tick.c',
        ]],
        ['test_phone3d_camera', [
            'tests/test_phone3d_camera.c',
            'src/phone3d.c',
            'src/phone3d_backs.c',
            'src/phone3d_model.c',
            'src/phone3d_paint.c',
            'src/phone3d_skin.c',
            'src/util/log.c',
            'src/util/thread.c',
            'src/util/tick.c',
        ]],
        ['test_phone3d_capture', [
            'tests/test_phone3d_capture.c',
            'src/phone3d_capture.c',
            host_machine.system() == 'windows' ? 'src/sys/win/file.c'
                                               : 'src/sys/unix/file.c',
            'src/util/file.c',
            'src/util/log.c',
        ]],
        ['test_showcase', [
            'tests/test_showcase.c',
            'src/live_recorder.c',
            'src/options.c',
            'src/phone3d.c',
            'src/phone3d_backs.c',
            'src/phone3d_model.c',
            'src/phone3d_paint.c',
            'src/phone3d_skin.c',
            'src/recorder.c',
            'src/showcase.c',
            'src/util/log.c',
            'src/util/memory.c',
            'src/util/str.c',
            'src/util/strbuf.c',
            'src/util/thread.c',
            'src/util/tick.c',
            'src/video_encoder.c',
        ]],
        ['test_macro', [
            'tests/test_macro.c',
            'src/control_msg.c',
            'src/game_keys.c',
            'src/macro.c',
            'src/util/log.c',
            'src/util/str.c',
            'src/util/strbuf.c',
        ]],
        ['test_qr_code', [
            'tests/test_qr_code.c',
            'src/qr_code.c',
            'src/util/log.c',
        ]],
        ['test_strbuf', [
            'tests/test_strbuf.c',
            'src/util/strbuf.c',
        ]],
        ['test_str', [
            'tests/test_str.c',
            'src/util/str.c',
            'src/util/strbuf.c',
        ]],
        ['test_timeout', [
            'tests/test_timeout.c',
            'src/util/timeout.c',
            'src/util/thread.c',
            'src/util/tick.c',
        ]],
        ['test_vecdeque', [
            'tests/test_vecdeque.c',
            'src/util/memory.c',
        ]],
        ['test_vector', [
            'tests/test_vector.c',
        ]],
    ]

    foreach t : tests
        sources = t[1] + ['src/compat.c']
        exe = executable(t[0], sources,
                         include_directories: src_dir,
                         dependencies: dependencies,
                         c_args: ['-DSC_TEST'])
        test(t[0], exe)
    endforeach
endif

if meson.version().version_compare('>= 0.58.0')
       devenv = environment()
       devenv.set('WRAPPY_ICON_DIR', meson.current_source_dir() / 'data')
       meson.add_devenv(devenv)
endif
