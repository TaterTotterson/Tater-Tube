#!/usr/bin/env python3
"""Seed conservative handheld defaults, then exec the original port launcher.

No game data is included. Existing settings and saves are preserved.
"""
import json
import os
from pathlib import Path
import sys


def seed_config(path, defaults):
    if path.exists():
        value = json.loads(path.read_text())
    else:
        value = {}
    def merge(target, fallback):
        for key, item in fallback.items():
            if isinstance(item, dict):
                if key not in target:
                    target[key] = {}
                if isinstance(target[key], dict):
                    merge(target[key], item)
            else:
                target.setdefault(key, item)
    merge(value, defaults)
    path.parent.mkdir(parents=True, exist_ok=True)
    temporary = path.with_name(path.name + '.tmp')
    temporary.write_text(json.dumps(value, indent=2) + '\n')
    temporary.replace(path)


def main():
    program = Path(sys.argv[1]).resolve()
    port = program.parent.name
    args = sys.argv[2:]
    # SM64 is an ELF executable rather than a shell launcher; it needs the
    # same private dependency path as the other engines, including validation.
    os.environ['LD_LIBRARY_PATH'] = str(program.parent / 'lib')
    if '--tater-validate-disc' in args:
        os.execv(str(program), [str(program), *args])
    root = Path(os.environ['TATER_TUBE_PORT_USER_ROOT'])
    root.mkdir(parents=True, exist_ok=True)
    configs = {'shipwright': 'shipofharkinian.json',
               '2ship2harkinian': '2ship2harkinian.json',
               'starship': 'starship.cfg.json',
               'spaghettikart': 'spaghettify.cfg.json'}
    if port in configs:
        cvars = {'gLowResMode': 1, 'gInternalResolution': 1.0,
                 'gMSAAValue': 1, 'gInterpolationFPS': 20 if port == '2ship2harkinian' else 30}
        if port in ('shipwright', '2ship2harkinian'):
            cvars = {'gSettings': {'LowResMode': 1, 'InternalResolution': 1.0,
                                   'MSAAValue': 1, 'VsyncEnabled': 0}}
            if port == 'shipwright':
                cvars['gSettings']['InterpolationFPS'] = 20
            else:
                cvars['gInterpolationFPS'] = 20
        seed_config(root / configs[port], {
            'Window': {'Width': 640, 'Height': 480, 'AudioBackend': 'sdl',
                       'Fullscreen': {'Enabled': True, 'Width': 640, 'Height': 480}},
            'CVars': cvars})
    os.environ['SDL_AUDIODRIVER'] = 'alsa'
    os.environ['SDL_AUDIO_ALSA_DEFAULT_DEVICE'] = 'default'
    os.environ['SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS'] = '1'
    if port == 'dusklight':
        if os.environ.get('TATER_TUBE_DRM_HANDOFF') == '1':
            os.environ['SDL_VIDEODRIVER'] = 'kmsdrm'
            os.environ.pop('SDL_EGL_LIBRARY', None)
        else:
            os.environ['SDL_VIDEODRIVER'] = 'offscreen'
            os.environ['SDL_EGL_LIBRARY'] = str(program.parent.parent / 'libtater-egl-fb.so')
        os.environ['SDL_OPENGL_LIBRARY'] = '/usr/lib/libGLESv2.so.2'
        os.environ['AURORA_GL_DISABLE_PIPELINE_THREAD'] = '1'
        args = [a.replace('video.enableFullscreen=true', 'video.enableFullscreen=false') for a in args]
        args += ['--cvar', 'video.rememberWindowSize=true',
                 '--cvar', 'video.lastWindowWidth=320', '--cvar', 'video.lastWindowHeight=240',
                 '--cvar', 'game.internalResolutionScale=0.5']
    else:
        driver = os.environ.get('TATER_TUBE_NATIVE_SDL_DRIVER', 'mali')
        if driver:
            os.environ['SDL_VIDEODRIVER'] = driver
        else:
            os.environ.pop('SDL_VIDEODRIVER', None)
        if port == 'sm64coopdx':
            config = root / 'sm64config.txt'
            if not config.exists():
                config.write_text('window_w 320\nwindow_h 240\nframerate_mode 1\nframe_limit 30\n'
                                  'vsync false\nmsaa 0\ntexture_filtering 1\n')
            args += ['--width', '320', '--height', '240']
    os.execv(str(program), [str(program), *args])


if __name__ == '__main__':
    main()
