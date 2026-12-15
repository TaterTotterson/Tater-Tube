#!/usr/bin/env python3
"""JSON interface to the pinned handheld firmware's device services."""

import configparser
import datetime
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile
import time


POWER_DEFAULTS = {'idle_display': 120, 'idle_sleep': 300, 'shutdown': 600}


class SettingsError(Exception):
    pass


class DeviceSettings:
    def __init__(self, root=Path('/opt/muos'), run=Path('/run/muos'), system=Path('/'), runner=None, pause=None, profile_path=None):
        self.root, self.run, self.system = Path(root), Path(run), Path(system)
        self.config = self.root / 'config'
        self.device = self.root / 'device/config'
        self.runner = runner or self.execute
        self.pause = pause or time.sleep
        self.device_profile_path = Path(profile_path) if profile_path else Path(__file__).with_name('device-profile.json')

    @staticmethod
    def execute(args, timeout=30):
        try:
            # Native network/service helpers leave daemons running. Their inherited
            # stdout must not hold communicate() open after the helper has exited.
            # Anonymous files also keep private service output off the UI/logs.
            with tempfile.TemporaryFile() as output, tempfile.TemporaryFile() as errors:
                result = subprocess.run(args, stdin=subprocess.DEVNULL, stdout=output,
                                        stderr=errors, timeout=timeout, start_new_session=True,
                                        env={**os.environ, 'LC_ALL': 'C'})
                output.seek(0)
                errors.seek(0)
                return subprocess.CompletedProcess(args, result.returncode,
                    output.read().decode(errors='replace'), errors.read().decode(errors='replace'))
        except (OSError, subprocess.TimeoutExpired):
            raise SettingsError('The device service did not respond.') from None

    def command(self, args, timeout=30, required=True):
        try:
            result = self.runner([str(a) for a in args], timeout=timeout)
        except SettingsError:
            if required:
                raise
            return ''
        if required and result.returncode:
            raise SettingsError('The device could not apply that change.')
        return result.stdout.strip()

    def script(self, path, *args, timeout=30, required=True):
        return self.command(['sh', self.root / 'script' / path, *args], timeout, required=required)

    @staticmethod
    def read(path, fallback=''):
        try:
            return Path(path).read_text().strip()
        except OSError:
            return fallback

    def get(self, key, default=''):
        return self.read(self.config / key, default)

    def number(self, key, default=0):
        try:
            return int(self.get(key, str(default)))
        except ValueError:
            return default

    def write(self, key, value):
        # Match SET_VAR's newline-free files and IN_MODIFY notifications.
        path = self.config / key
        path.parent.mkdir(parents=True, exist_ok=True)
        with path.open('w') as stream:
            stream.write(str(value))
            stream.flush()
            os.fsync(stream.fileno())

    def available(self):
        profile_path = self.device_profile_path
        if profile_path.exists():
            try:
                profile = json.loads(profile_path.read_text())
                return (self.get('system/version') == profile['firmware']
                        and self.get('system/build') == profile['firmware_build']
                        and self.read(self.device / 'board/name') == profile['board'])
            except (OSError, ValueError, KeyError):
                return False
        return (self.get('system/version') == '2606.0_ANDROMEDA'
                and self.read(self.device / 'board/name') == 'rg40xx-h')

    def interface(self):
        name = self.read(self.device / 'network/iface_active') or self.read(self.device / 'network/iface', 'wlan0')
        if not re.fullmatch(r'[A-Za-z0-9_.:-]{1,32}', name):
            raise SettingsError('The wireless interface is unavailable.')
        return name

    def profile_path(self, name):
        if not isinstance(name, str) or not re.fullmatch(r'[A-Za-z0-9_. -]{1,120}', name) or name in ('.', '..'):
            raise SettingsError('Invalid saved network.')
        return self.run / 'storage/network' / (name + '.ini')

    def profiles(self):
        rows = []
        for path in sorted((self.run / 'storage/network').glob('*.ini')):
            if path.is_symlink():
                continue
            parser = configparser.ConfigParser(interpolation=None, strict=False)
            try:
                parser.read(path)
                ssid = parser.get('network', 'ssid', fallback='')
                if ssid:
                    self.profile_path(path.stem)
                    rows.append({'profile': path.stem, 'ssid': ssid})
            except (configparser.Error, SettingsError):
                continue
        return rows

    def wifi_status(self):
        interface = self.interface()
        output = self.command(['ip', '-4', '-o', 'addr', 'show', 'dev', interface], required=False)
        match = re.search(r'\binet\s+([0-9.]+)/', output)
        return {'ssid': self.get('network/ssid') if match else '', 'address': match[1] if match else '',
                'boot': self.get('settings/network/boot', '1') == '1',
                'profiles': self.profiles()}

    def bluetooth_status(self):
        output = self.command(['bluetoothctl', 'show'], timeout=3, required=False)
        return {'powered': bool(re.search(r'Powered:\s+yes', output)),
                'available': bool(re.search(r'Controller\s+[0-9A-Fa-f:]+', output))}

    def storage(self):
        rows, seen = [], set()
        for label, key in [('System card', 'storage/rom/mount'), ('Second card', 'storage/sdcard/mount')]:
            name = self.read(self.device / key)
            if not name or name in seen:
                continue
            seen.add(name)
            path = self.system / name.lstrip('/')
            try:
                stat = os.statvfs(path)
                mounted = os.path.ismount(path)
                rows.append({'title': label, 'path': name, 'mounted': mounted,
                             'free': stat.f_bavail * stat.f_frsize, 'total': stat.f_blocks * stat.f_frsize})
            except OSError:
                rows.append({'title': label, 'path': name, 'mounted': False})
        return rows

    def timezone(self):
        try:
            path = (self.system / 'etc/localtime').resolve()
            return str(path.relative_to((self.system / 'usr/share/zoneinfo').resolve()))
        except (OSError, ValueError):
            return 'UTC'

    def display_inactive(self):
        return ((self.system / 'tmp/mux_blank').exists() or (self.run / 'is_idle').exists()
                or (self.run / 'suspend_cpu_gov').exists())

    def reload_idle_timers(self):
        # muhotkey reads both timeouts at startup. Leave an ongoing sleep or
        # dim/wake cycle alone so its owner can restore brightness and CPU speed.
        if (self.run / 'process/hotkey.pid').is_file() and not self.display_inactive():
            self.command(['sh', '-c', '. "$1" && HOTKEY restart', 'sh',
                          self.root / 'script/var/service.sh'], timeout=10)

    def apply_power_defaults(self):
        # Fresh images and earlier OTAs share the same muOS defaults. Migrate
        # only that combination, once, so later choices (including Off) stick.
        marker = 'tater/power_defaults_v1'
        if self.get(marker) == '1':
            return
        current = {key: self.get('settings/power/' + key) for key in POWER_DEFAULTS}
        legacy = {'idle_display': '120', 'idle_sleep': '0', 'shutdown': '600'}
        if all(value in ('', legacy[key]) for key, value in current.items()):
            for key, seconds in POWER_DEFAULTS.items():
                if current[key] != str(seconds):
                    self.write('settings/power/' + key, seconds)
            self.reload_idle_timers()
        self.write(marker, 1)

    def status(self):
        if not self.available():
            return {'available': False}
        maximum = int(self.read(self.device / 'screen/bright', '255'))
        return {'available': True, 'wifi': self.wifi_status(), 'bluetooth': self.bluetooth_status(),
                'brightness': round(self.number('settings/general/brightness', 90) * 100 / max(1, maximum)),
                'volume': self.number('settings/general/volume', 45),
                'idle_display': self.number('settings/power/idle_display', POWER_DEFAULTS['idle_display']),
                'idle_sleep': self.number('settings/power/idle_sleep', POWER_DEFAULTS['idle_sleep']),
                'idle_mute': self.number('settings/power/idle_mute', 1) == 1,
                'ssh_enabled': self.number('web/sshd') == 1,
                'ssh_port': self.number('web/sshd_port', 22),
                'timezone': self.timezone(), 'clock': time.strftime('%Y-%m-%d %H:%M'),
                'battery': self.battery(), 'boot_recovery': self.boot_recovery(),
                'storage': self.storage()}

    def startup_state_dir(self):
        mount = self.read(self.device / 'storage/rom/mount', '/mnt/mmc')
        if not Path(mount).is_absolute() or '..' in Path(mount).parts:
            raise SettingsError('Storage is unavailable.')
        return self.system / mount.lstrip('/') / 'MUOS/tater-tube'

    def boot_recovery(self):
        state = self.startup_state_dir()
        return (state / 'no-autostart.txt').exists() or self.read(state / 'start-at-boot', '1') == '0'

    def battery(self):
        capacity = self.read(self.device / 'battery/capacity')
        charging = self.read(self.device / 'battery/charger')
        try:
            percent = int(self.read(self.system / capacity.lstrip('/'), '-1')) if capacity else -1
        except ValueError:
            percent = -1
        return {'percent': percent if 0 <= percent <= 100 else -1,
                'charging': bool(charging and self.read(self.system / charging.lstrip('/')) == '1')}

    @staticmethod
    def integer(value, minimum, maximum):
        if isinstance(value, bool) or not isinstance(value, int) or not minimum <= value <= maximum:
            raise SettingsError('That value is outside the supported range.')
        return value

    def lighting_backend(self):
        if self.read(self.device / 'led/rgb') != '1':
            return ''
        board = self.read(self.device / 'board/name')
        led = self.system / 'sys/class/led_anim'
        if board in ('tui-brick', 'tui-brick-pro', 'tui-spoon'):
            return 'sysfs' if all((led / name).is_file() for name in ('max_scale', 'effect_rgb_hex_m')) else ''
        if board in ('rg40xx-h', 'rg40xx-v', 'rgcubexx-h'):
            return 'serial' if (self.system / 'dev/ttyS5').exists() else ''
        if board == 'rg-vita-pro':
            return 'joypad' if (self.system / 'sys/devices/platform/singleadc-joypad/led_set').is_file() else ''
        return ''

    def theme_lighting(self, params):
        color = params.get('color')
        enabled = params.get('enabled')
        brightness = self.integer(params.get('brightness'), 0, 100)
        if not isinstance(color, str) or not re.fullmatch(r'#[0-9a-fA-F]{6}', color):
            raise SettingsError('Choose a valid theme color.')
        if not isinstance(enabled, bool):
            raise SettingsError('Choose On or Off.')
        backend = self.lighting_backend()
        if not backend:
            return {'lighting_available': False}
        # The display can dim while a lighting request is starting. Let muOS
        # own the LEDs until its idle/suspend scripts have finished restoring.
        if self.display_inactive():
            return {'lighting_available': True, 'deferred': True}
        color = color.upper()
        channels = [int(color[i:i + 2], 16) for i in (1, 3, 5)]
        level = brightness * 255 // 100 if enabled else 0
        # Use the pinned firmware helper: Brick Pro stick rings use GRB and
        # its shoulder LEDs require a separate raw frame. It handles both.
        if backend == 'sysfs':
            self.script('device/rgb.sh', '-b', 'sysfs', '1', level, *channels, timeout=4)
        else:
            # The pinned native binary implements both the H700 ring protocol
            # and Vita Pro's joypad attributes. Send the same color to both rings.
            values = channels * 2 if backend == 'serial' else channels
            self.command([self.root / 'frontend/murgb', '-b', backend, '1', level, *values], timeout=4)
        return {'lighting_available': True, 'backend': backend, 'color': color, 'enabled': enabled,
                'brightness': brightness}

    def change(self, key, value):
        if key == 'brightness':
            percent = self.integer(value, 5, 100)
            maximum = int(self.read(self.device / 'screen/bright', '255'))
            self.script('device/bright.sh', str(round(percent * maximum / 100)))
        elif key == 'volume':
            self.script('device/audio.sh', str(self.integer(value, 0, 100)))
        elif key in ('idle_display', 'idle_sleep'):
            value = self.integer(value, 0, 3600)
            if value not in (0, 30, 60, 120, 300, 600, 900, 1800, 3600):
                raise SettingsError('Choose one of the listed idle times.')
            if self.get('settings/power/' + key) != str(value):
                self.write('settings/power/' + key, value)
                self.reload_idle_timers()
        elif key in ('idle_mute', 'wifi_boot', 'ssh_enabled'):
            if not isinstance(value, bool):
                raise SettingsError('Choose On or Off.')
            path = {'idle_mute': 'settings/power/idle_mute', 'wifi_boot': 'settings/network/boot',
                    'ssh_enabled': 'web/sshd'}[key]
            previous = self.get(path)
            self.write(path, int(value))
            if key == 'ssh_enabled' and previous != str(int(value)):
                try:
                    self.script('web/service.sh', 'apply', 'sshd')
                except SettingsError:
                    self.write(path, previous)
                    raise
        elif key == 'boot_recovery':
            if not isinstance(value, bool):
                raise SettingsError('Choose Tater or Recovery.')
            state = self.startup_state_dir()
            state.mkdir(parents=True, exist_ok=True)
            temporary = state / 'start-at-boot.new'
            with temporary.open('w') as stream:
                stream.write('0\n' if value else '1\n')
                stream.flush()
                os.fsync(stream.fileno())
            temporary.replace(state / 'start-at-boot')
            if not value:
                (state / 'no-autostart.txt').unlink(missing_ok=True)
        elif key == 'bluetooth_enabled':
            if not isinstance(value, bool):
                raise SettingsError('Choose On or Off.')
            if value and not self.bluetooth_status()['available']:
                self.script('init/S75bluetooth.sh', 'start')
            self.command(['bluetoothctl', 'power', 'on' if value else 'off'], timeout=8)
            if self.bluetooth_status()['powered'] != value:
                raise SettingsError('Bluetooth did not reach the requested state.')
            self.write('tater/bluetooth_enabled', int(value))
        else:
            raise SettingsError('Unknown device setting.')
        return self.status()

    def wifi_scan(self):
        known = {row['ssid']: row['profile'] for row in self.profiles()}
        names = []
        if self.get('network/active'):
            # Ask the connected supplicant to scan; it can coordinate with its
            # own radio activity when a direct iw scan reports busy.
            interface = self.interface()
            self.command(['wpa_cli', '-i', interface, 'scan'], timeout=4, required=False)
            self.pause(2)
            output = self.command(['wpa_cli', '-i', interface, 'scan_results'], timeout=4, required=False)
            for line in output.splitlines():
                fields = line.split('\t', 4)
                if len(fields) != 5 or not re.fullmatch(r'(?:[0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}', fields[0]):
                    continue
                encoded = re.sub(rb'\\x([0-9A-Fa-f]{2})', lambda m: bytes([int(m[1], 16)]), fields[4].encode())
                names.append(encoded.decode('utf-8', errors='replace'))
        if not names:
            scan = self.system / 'tmp/net_scan'
            scan.unlink(missing_ok=True)
            # This helper can return 1 on success: its last nonempty-file test
            # is false. A newly written output file is the completion signal.
            self.script('web/ssid.sh', timeout=55, required=False)
            if not scan.is_file():
                raise SettingsError('The wireless scan did not complete.')
            names = self.read(scan).splitlines()
        return {'networks': [{'ssid': s, 'profile': known.get(s, '')}
                             for s in sorted(set(names))
                             if s and s != '[!]' and not any(c in s for c in '\r\n\0')][:200]}

    def wifi_connect(self, params):
        name = params.get('profile', '')
        saved = bool(name)
        if name:
            path = self.profile_path(name)
            if not path.is_file() or path.is_symlink():
                raise SettingsError('Saved network not found.')
        else:
            ssid, password = params.get('ssid', ''), params.get('password', '')
            if (not isinstance(ssid, str) or not 1 <= len(ssid.encode()) <= 32
                    or any(c in ssid for c in '\r\n\0')):
                raise SettingsError('Enter a Wi-Fi name of 1 to 32 bytes.')
            if (not isinstance(password, str) or any(c in password for c in '\r\n\0')
                    or (password and not 8 <= len(password.encode()) <= 63
                        and not re.fullmatch('[0-9A-Fa-f]{64}', password))):
                raise SettingsError('Use an 8 to 63 byte Wi-Fi password, or leave it empty for an open network.')
            existing = next((r for r in self.profiles() if r['ssid'] == ssid), None)
            name = existing['profile'] if existing else 'tater-' + hashlib.sha256(ssid.encode()).hexdigest()[:16]
            path = self.profile_path(name)
            path.parent.mkdir(parents=True, exist_ok=True)
            # INI data is never evaluated by a shell; credentials stay off argv/stdout.
            descriptor = os.open(path, os.O_WRONLY | os.O_CREAT | os.O_TRUNC, 0o600)
            with os.fdopen(descriptor, 'w') as stream:
                os.fchmod(stream.fileno(), 0o600)
                stream.write('[network]\nssid=' + ssid + '\npass=' + password
                             + '\ntype=dhcp\npriority=1\n')
                stream.flush()
                os.fsync(stream.fileno())
        active = self.get('network/active')
        connected = bool(active and self.wifi_status()['address'])
        if not (saved and active == name and connected):
            # Native status 8 refuses switching between live profiles until the
            # current connection is explicitly disconnected.
            if connected and active != name:
                self.script('init/async/S02network.sh', 'disconnect')
            self.script('init/async/S02network.sh', 'connect', name, timeout=120)
        return {'wifi': self.wifi_status()}

    def complete_wifi_setup(self):
        wifi = self.wifi_status()
        active = self.get('network/active')
        if not wifi['address'] or not wifi['ssid'] or not active:
            raise SettingsError('Connect to Wi-Fi before continuing.')
        profile = self.profile_path(active)
        if not profile.is_file() or profile.is_symlink():
            raise SettingsError('Save a Wi-Fi network before continuing.')
        self.write('settings/network/boot', 1)
        marker = self.startup_state_dir() / 'data/wifi-setup-complete'
        marker.parent.mkdir(parents=True, exist_ok=True)
        temporary = marker.with_name(marker.name + '.new')
        with temporary.open('w') as stream:
            os.fchmod(stream.fileno(), 0o600)
            stream.write('1\n')
            stream.flush()
            os.fsync(stream.fileno())
        temporary.replace(marker)
        return {'completed': True}

    @staticmethod
    def address(value):
        if not isinstance(value, str) or not re.fullmatch(r'(?:[0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2}', value):
            raise SettingsError('Invalid Bluetooth device.')
        return value.upper()

    def bluetooth_devices(self, scan=False):
        if scan:
            self.command(['bluetoothctl', '--timeout', '8', 'scan', 'on'], timeout=12, required=False)
        text = self.command(['bluetoothctl', 'devices'], timeout=5, required=False)
        rows = []
        for line in text.splitlines():
            match = re.match(r'Device ((?:[0-9A-Fa-f]{2}:){5}[0-9A-Fa-f]{2})\s*(.*)', line)
            if match:
                rows.append({'address': match[1].upper(), 'name': match[2] or match[1]})
        return {'devices': rows[:100]}

    def bluetooth_action(self, action, address):
        address = self.address(address)
        if action not in ('pair', 'connect', 'disconnect', 'remove'):
            raise SettingsError('Unknown Bluetooth action.')
        native = {'pair': 'connect', 'remove': 'forget'}.get(action, action)
        # Native pairing also restores audio routing and updates its BT monitor.
        self.script('mux/bt_device.sh', native, address, timeout=90)
        info = self.command(['bluetoothctl', 'info', address], timeout=5, required=False)
        return {'address': address, 'paired': bool(re.search(r'Paired:\s+yes', info)),
                'connected': bool(re.search(r'Connected:\s+yes', info))}

    def zones(self, prefix=''):
        if not isinstance(prefix, str) or '..' in Path(prefix).parts or Path(prefix).is_absolute():
            raise SettingsError('Invalid time zone.')
        root = self.system / 'usr/share/zoneinfo'
        path = root / prefix
        try:
            path.resolve().relative_to(root.resolve())
        except ValueError:
            raise SettingsError('Invalid time zone.') from None
        rows = []
        for child in sorted(path.iterdir()):
            if child.name in ('posix', 'right', 'localtime') or child.name.startswith('.'):
                continue
            is_zone = child.is_dir()
            if child.is_file():
                with child.open('rb') as stream:
                    is_zone = stream.read(4) == b'TZif'
            if is_zone:
                rows.append({'name': child.name.replace('_', ' '),
                             'zone': str(child.relative_to(root)), 'directory': child.is_dir()})
        return {'zones': rows}

    def set_zone(self, zone):
        if not isinstance(zone, str) or Path(zone).is_absolute() or '..' in Path(zone).parts:
            raise SettingsError('Invalid time zone.')
        root = self.system / 'usr/share/zoneinfo'
        target = root / zone
        try:
            target.resolve().relative_to(root.resolve())
            with target.open('rb') as f:
                if f.read(4) != b'TZif':
                    raise SettingsError('Invalid time zone.')
        except (OSError, ValueError):
            raise SettingsError('Time zone not available.') from None
        link = self.system / 'etc/localtime'
        temporary = link.with_name('localtime.tater-new')
        temporary.unlink(missing_ok=True)
        temporary.symlink_to(target)
        temporary.replace(link)
        return {'timezone': zone}

    def set_clock(self, value):
        try:
            parsed = datetime.datetime.strptime(value, '%Y-%m-%d %H:%M')
            if not 2020 <= parsed.year <= 2099:
                raise ValueError
        except (ValueError, TypeError):
            raise SettingsError('Use YYYY-MM-DD HH:MM, with a year from 2020 to 2099.') from None
        self.command(['date', '-s', parsed.strftime('%Y-%m-%d %H:%M:00')], timeout=5)
        self.command(['hwclock', '-w'], timeout=5, required=False)
        return {'clock': value}

    def dispatch(self, operation, params):
        if not self.available():
            if operation == 'status':
                return {'available': False}
            raise SettingsError('Device settings are unavailable on this system.')
        if operation == 'status': return self.status()
        if operation == 'restore':
            self.apply_power_defaults()
            preference = self.get('tater/bluetooth_enabled')
            if preference in ('0', '1'):
                # The native adapter is initialized asynchronously at boot.
                for _ in range(20):
                    if self.bluetooth_status()['available']: break
                    self.pause(0.25)
                self.command(['bluetoothctl', 'power', 'on' if preference == '1' else 'off'], timeout=8)
            return {}
        if operation == 'set': return self.change(params.get('key'), params.get('value'))
        if operation == 'theme_lighting': return self.theme_lighting(params)
        if operation == 'wifi_scan': return self.wifi_scan()
        if operation == 'wifi_connect': return self.wifi_connect(params)
        if operation == 'wifi_setup_complete': return self.complete_wifi_setup()
        if operation == 'wifi_disconnect':
            self.script('init/async/S02network.sh', 'disconnect')
            return {'wifi': self.wifi_status()}
        if operation == 'bluetooth_devices': return self.bluetooth_devices(params.get('scan') is True)
        if operation == 'bluetooth_action': return self.bluetooth_action(params.get('action'), params.get('address'))
        if operation == 'zones': return self.zones(params.get('prefix', ''))
        if operation == 'set_zone': return self.set_zone(params.get('zone'))
        if operation == 'set_clock': return self.set_clock(params.get('value'))
        if operation == 'suspend':
            self.script('system/suspend.sh', timeout=86400)
            return {}
        raise SettingsError('Unknown device action.')


def main():
    try:
        request = json.loads(sys.stdin.buffer.read(65537))
        if not isinstance(request, dict) or not isinstance(request.get('params', {}), dict):
            raise SettingsError('Invalid device request.')
        result = DeviceSettings().dispatch(request.get('operation'), request.get('params', {}))
        print(json.dumps({'ok': True, **result}))
    except (SettingsError, ValueError, OSError, TypeError, OverflowError):
        # Native command output and credentials are deliberately excluded.
        error = sys.exc_info()[1]
        message = str(error) if isinstance(error, SettingsError) else 'The device settings request could not be completed.'
        print(json.dumps({'ok': False, 'message': message}))
        return 1
    return 0


if __name__ == '__main__':
    sys.exit(main())
