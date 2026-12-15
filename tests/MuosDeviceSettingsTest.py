#!/usr/bin/env python3
"""Native settings boundary: fixtures never touch host hardware or credentials."""
import importlib.util
import json
import shutil
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('device_settings', ROOT / 'packaging/muos/device-settings.py')
MODULE = importlib.util.module_from_spec(spec)
spec.loader.exec_module(MODULE)


class MuosDeviceSettingsTest(unittest.TestCase):
    def test_background_service_does_not_turn_success_into_timeout(self):
        # The native network helper starts keepalive/services with '&'. A pipe
        # capture waits for those descendants instead of the completed helper.
        result = MODULE.DeviceSettings.execute(
            ['sh', '-c', 'printf connected; sleep 0.4 &'], timeout=0.2)
        self.assertEqual(result.returncode, 0)
        self.assertEqual(result.stdout, 'connected')

    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.base = Path(temporary.name)
        self.calls = []
        self.powered = True
        self.failed_command = ''
        def command(args, timeout):
            self.calls.append(args)
            text = ''
            if args[-1] == 'show': text = 'Controller AA:BB:CC:DD:EE:FF\nPowered: ' + ('yes' if self.powered else 'no')
            if args[:2] == ['bluetoothctl', 'power']: self.powered = args[-1] == 'on'
            if args[0] == 'ip': text = '2: wlan0 inet 10.4.20.208/24 scope global'
            return subprocess.CompletedProcess(args, int(self.failed_command in args) if self.failed_command else 0, text, 'private service output')
        self.settings = MODULE.DeviceSettings(self.base / 'muos', self.base / 'run', self.base / 'system', command)
        self.settings.write('system/version', '2606.0_ANDROMEDA')
        board = self.settings.device / 'board/name'
        board.parent.mkdir(parents=True)
        board.write_text('rg40xx-h')
        zones = self.base / 'system/usr/share/zoneinfo/America'
        zones.mkdir(parents=True)
        (zones / 'Chicago').write_bytes(b'TZif' + b'\0' * 20)
        (self.base / 'system/etc').mkdir()

    def lighting_fixture(self, board='tui-brick-pro'):
        (self.settings.device / 'board/name').write_text(board)
        rgb = self.settings.device / 'led/rgb'
        rgb.parent.mkdir(parents=True, exist_ok=True)
        rgb.write_text('1')
        self.settings.write('system/build', 'db2a3bd0')
        profile = self.base / 'device-profile.json'
        profile.write_text(json.dumps({'board': board, 'firmware': '2606.0_ANDROMEDA',
                                      'firmware_build': 'db2a3bd0'}))
        self.settings.device_profile_path = profile
        led = self.settings.system / 'sys/class/led_anim'
        led.mkdir(parents=True)
        (led / 'max_scale').write_text('0')
        (led / 'effect_rgb_hex_m').write_text('000000 ')
        return led

    def test_theme_lighting_uses_native_static_color_and_moderate_brightness(self):
        self.lighting_fixture()
        self.settings.write('settings/general/rgb', '0')
        result = self.settings.dispatch('theme_lighting',
            {'color': '#ff4a00', 'enabled': True, 'brightness': 30})
        self.assertEqual(result['color'], '#FF4A00')
        self.assertTrue(result['lighting_available'])
        self.assertEqual(self.calls, [['sh', str(self.settings.root / 'script/device/rgb.sh'),
                                      '-b', 'sysfs', '1', '76', '255', '74', '0']])
        self.assertEqual(self.settings.get('settings/general/rgb'), '0')

    def test_theme_lighting_off_sets_zero_brightness(self):
        self.lighting_fixture()
        self.settings.dispatch('theme_lighting', {'color': '#00E5FF', 'enabled': False, 'brightness': 80})
        self.assertEqual(self.calls[0][-4:], ['0', '0', '229', '255'])

    def test_theme_lighting_defers_to_native_sleep(self):
        self.lighting_fixture()
        for flag in (self.settings.system / 'tmp/mux_blank', self.settings.run / 'is_idle',
                     self.settings.run / 'suspend_cpu_gov'):
            with self.subTest(flag=flag.name):
                flag.parent.mkdir(parents=True, exist_ok=True)
                flag.touch()
                result = self.settings.dispatch('theme_lighting', {'color': '#FF4A00', 'enabled': True, 'brightness': 30})
                self.assertTrue(result['deferred'])
                self.assertEqual(self.calls, [])
                flag.unlink()

    def test_theme_lighting_is_a_noop_on_other_devices_or_missing_hardware(self):
        params = {'color': '#FFFFFF', 'enabled': True, 'brightness': 30}
        self.assertEqual(self.settings.dispatch('theme_lighting', params), {'lighting_available': False})
        led = self.lighting_fixture()
        (led / 'max_scale').unlink()
        self.assertEqual(self.settings.dispatch('theme_lighting', params), {'lighting_available': False})
        self.assertEqual(self.calls, [])

    def test_theme_lighting_rejects_bad_values_before_hardware_access(self):
        self.lighting_fixture()
        params = {'color': '#FF4A00', 'enabled': True, 'brightness': 30}
        for key, value in [('color', '#FF4A00;reboot'), ('color', 'orange'), ('color', None),
                           ('enabled', 'yes'), ('brightness', True), ('brightness', -1), ('brightness', 101)]:
            with self.subTest(key=key, value=value), self.assertRaises(MODULE.SettingsError):
                self.settings.dispatch('theme_lighting', {**params, key: value})
        self.assertEqual(self.calls, [])

    def test_theme_lighting_supported_trimui_profiles(self):
        for board in ('tui-brick-pro', 'tui-brick', 'tui-spoon'):
            with self.subTest(board=board):
                if (self.settings.system / 'sys/class/led_anim').exists():
                    shutil.rmtree(self.settings.system / 'sys/class/led_anim')
                self.lighting_fixture(board)
                self.assertTrue(self.settings.dispatch('theme_lighting',
                    {'color': '#39FF14', 'enabled': True, 'brightness': 100})['lighting_available'])

    def test_theme_lighting_serial_rings_use_both_native_color_triplets(self):
        for board in ('rg40xx-h', 'rg40xx-v', 'rgcubexx-h'):
            with self.subTest(board=board):
                self.lighting_fixture(board)
                port = self.settings.system / 'dev/ttyS5'
                port.parent.mkdir(parents=True, exist_ok=True)
                port.touch()
                self.calls.clear()
                result = self.settings.dispatch('theme_lighting',
                    {'color': '#3EA0FF', 'enabled': True, 'brightness': 50})
                self.assertEqual(result['backend'], 'serial')
                self.assertEqual(self.calls, [[str(self.settings.root / 'frontend/murgb'),
                    '-b', 'serial', '1', '127', '62', '160', '255', '62', '160', '255']])
                self.calls.clear()
                self.settings.dispatch('theme_lighting',
                    {'color': '#3EA0FF', 'enabled': False, 'brightness': 50})
                self.assertEqual(self.calls[0][4], '0')
                shutil.rmtree(self.settings.system / 'sys/class/led_anim')

    def test_theme_lighting_vita_uses_native_joypad_interface(self):
        self.lighting_fixture('rg-vita-pro')
        control = self.settings.system / 'sys/devices/platform/singleadc-joypad/led_set'
        control.parent.mkdir(parents=True); control.touch()
        result = self.settings.dispatch('theme_lighting',
            {'color': '#FF2BD6', 'enabled': True, 'brightness': 30})
        self.assertEqual(result['backend'], 'joypad')
        self.assertEqual(self.calls, [[str(self.settings.root / 'frontend/murgb'),
            '-b', 'joypad', '1', '76', '255', '43', '214']])
        control.unlink()
        port = self.settings.system / 'dev/ttyS5'
        port.parent.mkdir(parents=True); port.touch()
        self.calls.clear()
        self.assertFalse(self.settings.dispatch('theme_lighting',
            {'color': '#FF2BD6', 'enabled': True, 'brightness': 30})['lighting_available'])
        self.assertEqual(self.calls, [])

    def test_theme_lighting_requires_native_rgb_capability_even_if_a_serial_port_exists(self):
        self.lighting_fixture('rg40xx-h')
        port = self.settings.system / 'dev/ttyS5'
        port.parent.mkdir(parents=True); port.touch()
        (self.settings.device / 'led/rgb').write_text('0')
        self.assertFalse(self.settings.dispatch('theme_lighting',
            {'color': '#FF4A00', 'enabled': True, 'brightness': 30})['lighting_available'])
        self.assertEqual(self.calls, [])

    def test_status_has_no_network_password(self):
        self.settings.wifi_connect({'ssid': 'test$(private)%', 'password': 'secret#pass%word'})
        result = self.settings.status()
        self.assertEqual(result['wifi']['address'], '10.4.20.208')
        self.assertNotIn('secret', json.dumps(result))
        self.assertNotIn('secret', json.dumps(self.calls))
        profile = self.settings.profiles()[0]
        self.assertEqual(profile['ssid'], 'test$(private)%')
        self.assertEqual(self.settings.profile_path(profile['profile']).stat().st_mode & 0o777, 0o600)
        self.assertEqual(self.calls[0][-2:], ['connect', profile['profile']])

    def test_native_scan_success_can_return_one_and_stale_results_are_rejected(self):
        scan = self.base / 'system/tmp/net_scan'
        scan.parent.mkdir()
        scan.write_text('stale network')
        def native(args, timeout):
            self.assertFalse(scan.exists())
            scan.write_text('Test network\nOther network\n')
            return subprocess.CompletedProcess(args, 1, '', '')
        self.settings.runner = native
        self.assertEqual(len(self.settings.wifi_scan()['networks']), 2)
        self.settings.runner = lambda args, timeout: subprocess.CompletedProcess(args, 1, '', '')
        with self.assertRaises(MODULE.SettingsError): self.settings.wifi_scan()

    def test_saved_network_switch_disconnects_first_and_current_profile_is_noop(self):
        target = self.settings.profile_path('target')
        target.parent.mkdir(parents=True)
        target.write_text('[network]\nssid=Target\npass=secret-password\n')
        self.settings.write('network/active', 'old')
        self.settings.wifi_connect({'profile': 'target'})
        network = str(self.settings.root / 'script/init/async/S02network.sh')
        calls = [args[1:] for args in self.calls if network in args]
        self.assertEqual(calls, [[network, 'disconnect'], [network, 'connect', 'target']])
        self.calls.clear()
        self.settings.write('network/active', 'target')
        self.settings.wifi_connect({'profile': 'target'})
        self.assertFalse(any(network in args for args in self.calls))

    def test_connected_scan_uses_supplicant_without_disconnecting(self):
        self.settings.write('network/active', 'home')
        self.settings.pause = lambda seconds: None
        def native(args, timeout):
            self.calls.append(args)
            text = 'bssid / frequency / signal level / flags / ssid\n00:11:22:33:44:55\t2412\t-50\t[WPA2]\tCafe\\x20Wi-Fi\n' if args[-1] == 'scan_results' else 'OK'
            return subprocess.CompletedProcess(args, 0, text, '')
        self.settings.runner = native
        self.assertEqual(self.settings.wifi_scan()['networks'], [{'ssid': 'Cafe Wi-Fi', 'profile': ''}])
        self.assertTrue(all(args[0] == 'wpa_cli' for args in self.calls))

    def test_startup_menu_choice_persists_and_clears_legacy_recovery_marker(self):
        self.settings.change('boot_recovery', True)
        state = self.settings.startup_state_dir()
        self.assertTrue(self.settings.boot_recovery())
        self.assertEqual((state / 'start-at-boot').read_text(), '0\n')
        (state / 'no-autostart.txt').touch()
        self.settings.change('boot_recovery', False)
        self.assertFalse(self.settings.boot_recovery())
        self.assertFalse((state / 'no-autostart.txt').exists())

    def test_first_run_requires_a_connected_saved_network_and_enables_boot_reconnect(self):
        marker = self.settings.startup_state_dir() / 'data/wifi-setup-complete'
        with self.assertRaisesRegex(MODULE.SettingsError, 'Connect to Wi-Fi'):
            self.settings.dispatch('wifi_setup_complete', {})
        self.assertFalse(marker.exists())
        self.settings.write('network/active', 'home')
        self.settings.write('network/ssid', 'Home')
        with self.assertRaisesRegex(MODULE.SettingsError, 'Save a Wi-Fi'):
            self.settings.dispatch('wifi_setup_complete', {})
        profile = self.settings.profile_path('home')
        profile.parent.mkdir(parents=True)
        profile.write_text('[network]\nssid=Home\npass=private-password\n')
        self.settings.write('settings/network/boot', 0)
        self.assertEqual(self.settings.dispatch('wifi_setup_complete', {}), {'completed': True})
        self.assertEqual(marker.read_text(), '1\n')
        self.assertEqual(marker.stat().st_mode & 0o777, 0o600)
        self.assertEqual(self.settings.get('settings/network/boot'), '1')
        self.assertNotIn('private', marker.read_text())
        # A later lost connection must not reset the completed first-run marker.
        self.settings.write('network/active', '')
        self.assertTrue(marker.is_file())

    def test_first_run_does_not_complete_without_an_ip_address(self):
        self.settings.write('network/active', 'home')
        self.settings.write('network/ssid', 'Home')
        self.settings.runner = lambda args, timeout: subprocess.CompletedProcess(args, 0, '', '')
        with self.assertRaisesRegex(MODULE.SettingsError, 'Connect to Wi-Fi'):
            self.settings.dispatch('wifi_setup_complete', {})
        self.assertFalse((self.settings.startup_state_dir() / 'data/wifi-setup-complete').exists())

    def test_input_rejected_before_native_calls(self):
        bad = [('wifi_connect', {'ssid': 'bad\npass=oops', 'password': ''}),
               ('wifi_connect', {'profile': '../private'}),
               ('wifi_connect', {'ssid': 'x', 'password': 'short'}),
               ('bluetooth_action', {'action': 'connect', 'address': 'AA;reboot'}),
               ('set', {'key': 'brightness', 'value': 0}),
               ('set', {'key': 'volume', 'value': True}),
               ('set', {'key': 'idle_sleep', 'value': 3}),
               ('set_zone', {'zone': '../etc/passwd'}),
               ('set_clock', {'value': '2026-12-12;reboot'})]
        for operation, params in bad:
            with self.subTest(operation=operation, params=params), self.assertRaises(MODULE.SettingsError):
                self.settings.dispatch(operation, params)
        self.assertEqual(self.calls, [])

    def test_native_helpers_apply_display_volume_and_pairing(self):
        self.settings.change('brightness', 50)
        self.assertIn(['sh', str(self.settings.root / 'script/device/bright.sh'), '128'], self.calls)
        self.settings.change('volume', 45)
        self.assertIn(['sh', str(self.settings.root / 'script/device/audio.sh'), '45'], self.calls)
        self.settings.bluetooth_action('pair', 'aa:bb:cc:dd:ee:ff')
        self.assertIn(['sh', str(self.settings.root / 'script/mux/bt_device.sh'), 'connect', 'AA:BB:CC:DD:EE:FF'], self.calls)

    def test_ssh_failure_rolls_back_and_does_not_leak_service_output(self):
        self.settings.write('web/sshd', 1)
        self.failed_command = str(self.settings.root / 'script/web/service.sh')
        with self.assertRaisesRegex(MODULE.SettingsError, '^The device could not apply that change.$'):
            self.settings.change('ssh_enabled', False)
        self.assertEqual(self.settings.get('web/sshd'), '1')

    def power_timers(self):
        return tuple(self.settings.get('settings/power/' + key)
                     for key in ('idle_display', 'idle_sleep', 'shutdown'))

    def test_power_defaults_on_new_install_and_all_shipped_profiles(self):
        devices = json.loads((ROOT / 'packaging/muos/devices.json').read_text())['devices']
        for device in devices:
            with self.subTest(board=device['board']):
                profile = self.base / 'device-profile.json'
                profile.write_text(json.dumps(device))
                self.settings = MODULE.DeviceSettings(self.base / device['board'], self.base / 'run',
                                                      self.base / 'system', profile_path=profile)
                board = self.settings.device / 'board/name'
                board.parent.mkdir(parents=True)
                board.write_text(device['board'])
                self.settings.write('system/version', device['firmware'])
                self.settings.write('system/build', device['firmware_build'])
                self.settings.dispatch('restore', {})
                self.assertEqual(self.power_timers(), ('120', '300', '600'))

    def test_upgrade_reloads_timers_once_and_keeps_subsequent_off(self):
        for key, seconds in [('idle_display', 120), ('idle_sleep', 0), ('shutdown', 600)]:
            self.settings.write('settings/power/' + key, seconds)
        pid = self.settings.run / 'process/hotkey.pid'
        pid.parent.mkdir(parents=True)
        pid.touch()
        self.settings.dispatch('restore', {})
        self.assertEqual(self.power_timers(), ('120', '300', '600'))
        self.assertEqual(len(self.calls), 1)
        self.assertIn('HOTKEY restart', self.calls[0][2])
        self.settings.dispatch('restore', {})
        self.assertEqual(len(self.calls), 1)
        result = self.settings.dispatch('set', {'key': 'idle_sleep', 'value': 0})
        self.assertEqual(result['idle_sleep'], 0)
        self.assertEqual(sum(call[0] == 'sh' for call in self.calls), 2)
        self.settings.dispatch('restore', {})
        self.assertEqual(self.power_timers(), ('120', '0', '600'))

    def test_upgrade_preserves_custom_timer_profiles(self):
        for timers in [('60', '0', '600'), ('120', '900', '600'), ('120', '0', '-1')]:
            with self.subTest(timers=timers):
                self.settings.config = self.base / '-'.join(timers)
                self.settings.write('system/version', '2606.0_ANDROMEDA')
                for key, seconds in zip(('idle_display', 'idle_sleep', 'shutdown'), timers):
                    self.settings.write('settings/power/' + key, seconds)
                self.settings.dispatch('restore', {})
                self.assertEqual(self.power_timers(), timers)
        self.assertEqual(self.calls, [])

    def test_timer_migration_leaves_native_wake_handler_running_while_dimmed(self):
        pid = self.settings.run / 'process/hotkey.pid'
        pid.parent.mkdir(parents=True)
        pid.touch()
        (self.settings.run / 'is_idle').touch()
        self.settings.dispatch('restore', {})
        self.assertEqual(self.power_timers(), ('120', '300', '600'))
        self.assertEqual(self.calls, [])

    def test_bluetooth_preference_restored(self):
        self.settings.change('bluetooth_enabled', False)
        self.assertEqual(self.settings.get('tater/bluetooth_enabled'), '0')
        self.powered = True
        self.settings.dispatch('restore', {})
        self.assertFalse(self.powered)

    def test_zone_and_clock_validate_and_apply(self):
        self.assertEqual(self.settings.zones()['zones'][0]['zone'], 'America')
        self.settings.set_zone('America/Chicago')
        self.assertEqual(self.settings.timezone(), 'America/Chicago')
        self.settings.set_clock('2026-12-12 12:30')
        self.assertIn(['date', '-s', '2026-12-12 12:30:00'], self.calls)
        (self.base / 'system/usr/share/zoneinfo/Escape').symlink_to('/etc/passwd')
        with self.assertRaises(MODULE.SettingsError): self.settings.set_zone('Escape')

    def test_unrelated_hardware_cannot_change_settings(self):
        self.settings.write('system/version', 'other')
        self.assertEqual(self.settings.dispatch('status', {}), {'available': False})
        with self.assertRaises(MODULE.SettingsError): self.settings.dispatch('set', {'key': 'volume', 'value': 45})
        self.assertEqual(self.calls, [])


if __name__ == '__main__': unittest.main()
