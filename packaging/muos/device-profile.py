#!/usr/bin/python3
"""Validate the installed device identity and select its native display backend."""
import json
import os
from pathlib import Path
import re
import shlex
import sys


def load(path=None):
    path = Path(path) if path else Path(__file__).with_name('device-profile.json')
    value = json.loads(path.read_text())
    if value.get('schema_version') != 1 or value.get('architecture') != 'aarch64':
        raise ValueError('Invalid handheld profile')
    for key in ('id', 'board'):
        if not re.fullmatch(r'[a-z0-9-]+', value.get(key, '')):
            raise ValueError('Invalid handheld model')
    if value.get('target') != value['id'] + '-muos2606-aarch64':
        raise ValueError('Invalid handheld update target')
    screen = value.get('display', {})
    if screen.get('device') not in ('/dev/fb0', '/dev/dri/card0'):
        raise ValueError('Unknown native display device')
    if not all(type(screen.get(key)) is int and 240 <= screen[key] <= 4096 for key in ('width', 'height')):
        raise ValueError('Invalid handheld display dimensions')
    return value


def check(value, root=Path('/opt/muos')):
    root = Path(root)
    actual = ((root / 'device/config/board/name').read_text().strip(),
              (root / 'config/system/version').read_text().strip(),
              (root / 'config/system/build').read_text().strip())
    expected = (value['board'], value['firmware'], value['firmware_build'])
    if actual != expected:
        raise ValueError('This package does not match the handheld and firmware base')


def environment(value):
    # Match the firmware's actual display backend. DRM ownership is handed to
    # external SDL players/games while they run, then reclaimed by Tater.
    drm = value['display']['device'].startswith('/dev/dri/')
    return {'QT_QPA_PLATFORM': 'linuxfb:fb=/dev/fb0', 'QT_QPA_FB_DRM': '1' if drm else '0',
            'TATER_TUBE_DRM_HANDOFF': '1' if drm else '0',
            'SDL_GAMECONTROLLERCONFIG': value['controller_mapping'],
            'TATER_TUBE_NATIVE_SDL_DRIVER': value.get('sdl_video_driver', ''),
            'TATER_TUBE_DEVICE_ID': value['id'], 'TATER_TUBE_DEVICE_NAME': value['name']}


if __name__ == '__main__':
    profile = load()
    check(profile)
    for key, value in environment(profile).items():
        print('export ' + key + '=' + shlex.quote(value))
