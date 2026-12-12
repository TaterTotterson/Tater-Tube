#!/usr/bin/env python3
"""Exercise Settings -> Device Settings with a temporary virtual gamepad."""

import fcntl
import json
import os
from pathlib import Path
import struct
import time
import zlib

APP = Path('/opt/muos/share/application/Tater Tube')


def app_pids():
    result = []
    for directory in Path('/proc').iterdir():
        if not directory.name.isdigit():
            continue
        try:
            args = (directory / 'cmdline').read_bytes().split(b'\0')
            if str(APP / 'usr/bin/240mp').encode() in args:
                result.append(int(directory.name))
        except OSError:
            pass
    return result


def capture(label):
    with open('/dev/fb0', 'rb', buffering=0) as framebuffer:
        variable, fixed = bytearray(160), bytearray(80)
        fcntl.ioctl(framebuffer, 0x4600, variable)
        fcntl.ioctl(framebuffer, 0x4602, fixed)
        width, height, _, _, xoffset, yoffset, depth = struct.unpack_from('7I', variable)
        stride = struct.unpack_from('I', fixed, 48)[0]
        assert (width, height, depth) == (640, 480, 32)
        red, green, blue = (struct.unpack_from('I', variable, i)[0] for i in (32, 44, 56))
        framebuffer.seek(yoffset * stride + xoffset * 4)
        data = framebuffer.read(height * stride)
    rows = []
    for y in range(height):
        pixels = struct.unpack('<640I', data[y * stride:y * stride + width * 4])
        rows.append(b'\0' + bytes(c for p in pixels for c in
                                  ((p >> red) & 255, (p >> green) & 255, (p >> blue) & 255)))
    def chunk(kind, value):
        return struct.pack('>I', len(value)) + kind + value + struct.pack('>I', zlib.crc32(kind + value))
    png = b'\x89PNG\r\n\x1a\n'
    png += chunk(b'IHDR', struct.pack('>2I5B', width, height, 8, 2, 0, 0, 0))
    png += chunk(b'IDAT', zlib.compress(b''.join(rows))) + chunk(b'IEND', b'')
    path = Path('/tmp') / ('tater-' + label + '.png')
    path.write_bytes(png)
    return str(path)


def run():
    assert Path('/opt/muos/device/config/board/name').read_text().strip() == 'rg40xx-h'
    assert app_pids(), 'Start the Tater Tube image application first'
    descriptor = os.open('/dev/uinput', os.O_WRONLY | os.O_NONBLOCK)
    created = False
    def event(kind, code, value):
        os.write(descriptor, struct.pack('llHHi', 0, 0, kind, code, value))
    def sync():
        event(0, 0, 0)
    def press(button):
        assert app_pids(), 'Stop input injection when the target app exits'
        event(1, button, 1); sync(); time.sleep(0.08)
        event(1, button, 0); sync(); time.sleep(0.25)
    def down():
        assert app_pids(), 'Stop input injection when the target app exits'
        event(3, 17, 1); sync(); time.sleep(0.08)
        event(3, 17, 0); sync(); time.sleep(0.25)
    try:
        fcntl.ioctl(descriptor, 0x40045564, 1)
        fcntl.ioctl(descriptor, 0x40045564, 3)
        for button in (304, 305, 307, 308, 310, 311, 314, 315, 316, 317, 318):
            fcntl.ioctl(descriptor, 0x40045565, button)
        axes = (0, 1, 2, 3, 4, 5, 16, 17)
        maximum, minimum = [0] * 64, [0] * 64
        for axis in axes:
            fcntl.ioctl(descriptor, 0x40045567, axis)
            minimum[axis], maximum[axis] = (-1, 1) if axis in (16, 17) else (-32768, 32767)
        device = struct.pack('<80sHHHHI', b'Tater Validation Pad', 3, 0x045e, 0x028e, 0x0114, 0)
        device += b''.join(struct.pack('<64i', *values) for values in
                           (maximum, minimum, [0] * 64, [0] * 64))
        os.write(descriptor, device)
        fcntl.ioctl(descriptor, 0x5501)
        created = True
        time.sleep(1)
        press(316)
        time.sleep(1)
        capture('settings-v12-home')
        press(305)
        time.sleep(.8)
        for _ in range(5): down()
        press(304)
        time.sleep(.8)
        for _ in range(4): down()
        press(304)
        time.sleep(3)
        captures = [capture('settings-v12-device-home')]
        for index, section in enumerate(('wifi', 'bluetooth', 'display', 'sound', 'power', 'time', 'storage', 'ssh')):
            press(304)
            time.sleep(.4)
            captures.append(capture('settings-v12-' + section))
            press(305)
            time.sleep(.2)
            if index < 7: down()
        press(316)
        time.sleep(1)
        assert app_pids(), 'Device settings must remain inside Tater'
        result = {'settings_kept_tater_running': bool(app_pids()),
                  'captures': captures, 'home_capture': capture('settings-v12-returned-home')}
        Path('/tmp/tater-device-settings-ui-validation.json').write_text(json.dumps(result, indent=2))
        print(json.dumps(result, indent=2))
    finally:
        if created:
            fcntl.ioctl(descriptor, 0x5502)
        os.close(descriptor)


if __name__ == '__main__':
    run()
