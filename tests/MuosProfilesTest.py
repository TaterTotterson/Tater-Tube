#!/usr/bin/env python3
"""Validate device coverage, model isolation, display selection and logo boundaries."""
import copy
import hashlib
import importlib.util
import json
from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]


def load(name):
    spec = importlib.util.spec_from_file_location(name.replace('-', '_'), ROOT / 'packaging/muos' / (name + '.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


PROFILES, DEVICE, OTA, ART, IMAGE, SETTINGS = (load(name) for name in (
    'profiles', 'device-profile', 'ota-update', 'boot-artwork', 'assemble-image', 'device-settings'))


class MuosProfilesTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.profiles = PROFILES.catalog(ROOT)['devices']

    def test_every_builtin_wifi_device_and_only_those_devices_are_configured(self):
        expected = {'rg-vita-pro', 'rg34xx-h', 'rg34xx-sp', 'rg35xx-h', 'rg35xx-plus',
                    'rg35xx-pro', 'rg35xx-sp', 'rg40xx-h', 'rg40xx-v', 'rgcubexx-h',
                    'rgsp', 'tui-brick-pro', 'tui-brick', 'tui-spoon'}
        self.assertEqual({p['board'] for p in self.profiles}, expected)
        self.assertTrue(all(p['builtin_wifi'] for p in self.profiles))
        targets = json.loads((ROOT / 'packaging/release-targets.json').read_text())['handhelds']
        self.assertEqual({p['id'] for p in targets}, {p['id'] for p in self.profiles})
        for excluded in ('rg28xx-h', 'rg35xx-2024', 'rk-g350-v', 'rk-pixel-2'):
            with self.assertRaises(ValueError): PROFILES.device(ROOT, excluded)

    def test_profiles_preserve_native_screen_storage_and_controller_definitions(self):
        for p in self.profiles:
            with self.subTest(device=p['id']):
                upstream = p['upstream_config']
                self.assertEqual(p['display']['width'], int(upstream['screen/width']['value']))
                self.assertEqual(p['display']['height'], int(upstream['screen/height']['value']))
                self.assertEqual(p['display']['device'], upstream['screen/device']['value'])
                self.assertEqual(p['controller_mapping'], upstream['board/sdl_map']['value'])
                self.assertEqual(p['root_partition'], int(upstream['storage/root/num']['value']))
                self.assertEqual(p['boot_partition'], int(upstream['storage/boot/num']['value']))
                torrent = ROOT / 'packaging/muos/torrents' / p['base']['torrent']
                self.assertEqual(hashlib.sha256(torrent.read_bytes()).hexdigest(), p['base']['torrent_sha256'])
                self.assertRegex(p['base']['sha256'], r'^[a-f0-9]{64}$')
                self.assertGreater(p['base']['bytes'], 1024**3)

    def test_rgb_capabilities_match_the_pinned_firmware_flags(self):
        expected = {'rg-vita-pro', 'rg40xx-h', 'rg40xx-v', 'rgcubexx-h',
                    'tui-brick-pro', 'tui-brick', 'tui-spoon'}
        self.assertEqual({p['board'] for p in self.profiles if p['rgb_lighting']}, expected)
        for p in self.profiles:
            with self.subTest(device=p['id']):
                self.assertEqual(p['rgb_lighting'], p['upstream_config']['led/rgb']['value'] == '1')
                self.assertEqual(PROFILES.runtime_profile(ROOT, p['id'])['rgb_lighting'], p['rgb_lighting'])

    def test_distinct_partition_and_display_families_are_not_coerced_to_rg40(self):
        self.assertEqual(PROFILES.device(ROOT, 'rg-vita-pro')['root_partition'], 4)
        self.assertEqual(PROFILES.device(ROOT, 'tui-brick')['boot_partition'], 4)
        self.assertEqual(PROFILES.device(ROOT, 'rg40xxh')['boot_partition'], 2)
        self.assertEqual(PROFILES.device(ROOT, 'rgcubexx-h')['display']['width'], 720)
        self.assertEqual(PROFILES.device(ROOT, 'tui-spoon')['display']['width'], 1280)

    def test_installed_profiles_accept_only_the_matching_board_and_firmware(self):
        for p in self.profiles:
            profile = PROFILES.runtime_profile(ROOT, p['id'])
            path = self.root / 'device-profile.json'
            path.write_text(json.dumps(profile))
            self.assertEqual(DEVICE.load(path), profile)
            for key, value in (('device/config/board/name', p['board']),
                               ('config/system/version', p['firmware']),
                               ('config/system/build', p['firmware_build'])):
                target = self.root / 'muos' / key
                target.parent.mkdir(parents=True, exist_ok=True)
                target.write_text(value)
            DEVICE.check(profile, self.root / 'muos')
            wrong = {**profile, 'board': 'different-device'}
            with self.assertRaises(ValueError): DEVICE.check(wrong, self.root / 'muos')
            wrong = {**profile, 'firmware_build': 'different-build'}
            with self.assertRaises(ValueError): DEVICE.check(wrong, self.root / 'muos')

    def test_all_ota_targets_and_channels_are_distinct_and_cannot_cross_devices(self):
        identities = [PROFILES.runtime_profile(ROOT, p['id']) for p in self.profiles]
        self.assertEqual(len({p['target'] for p in identities}), 14)
        self.assertEqual(len({p['manifest_url'] for p in identities}), 14)
        for p in identities:
            manifest = {**{k: p[k] for k in ('target', 'firmware', 'firmware_build')},
                        'schema_version': 1, 'app_version': '1.9.7', 'revision': 19,
                        'archive_url': 'https://example.org/app.muxapp', 'archive_sha256': 'a' * 64,
                        'archive_bytes': 100, 'unpacked_bytes': 200}
            OTA.validate_manifest(manifest, p)
            for other in identities:
                if other['id'] != p['id']:
                    with self.assertRaises(ValueError): OTA.validate_manifest(manifest, other)

    def test_native_drm_backend_has_display_handoff_and_other_models_keep_fbdev(self):
        for p in self.profiles:
            profile = PROFILES.runtime_profile(ROOT, p['id'])
            env = DEVICE.environment(profile)
            drm = p['display']['device'] == '/dev/dri/card0'
            self.assertEqual(env['QT_QPA_FB_DRM'], '1' if drm else '0')
            self.assertEqual(env['TATER_TUBE_DRM_HANDOFF'], '1' if drm else '0')
            self.assertEqual(env['SDL_GAMECONTROLLERCONFIG'], p['controller_mapping'])
        self.assertEqual(DEVICE.environment(PROFILES.runtime_profile(ROOT, 'tui-brick'))['TATER_TUBE_NATIVE_SDL_DRIVER'], '')
        self.assertEqual(DEVICE.environment(PROFILES.runtime_profile(ROOT, 'rg40xxh'))['TATER_TUBE_NATIVE_SDL_DRIVER'], 'mali')

    def test_settings_use_installed_identity_and_reject_other_firmware(self):
        profile = PROFILES.runtime_profile(ROOT, 'tui-spoon')
        path = self.root / 'device-profile.json'; path.write_text(json.dumps(profile))
        for key, value in (('device/config/board/name', profile['board']),
                           ('config/system/version', profile['firmware']),
                           ('config/system/build', profile['firmware_build'])):
            file = self.root / 'muos' / key; file.parent.mkdir(parents=True, exist_ok=True); file.write_text(value)
        settings = SETTINGS.DeviceSettings(root=self.root / 'muos', profile_path=path)
        self.assertTrue(settings.available())
        self.assertEqual(settings.profile_path('saved').name, 'saved.ini')
        (self.root / 'muos/device/config/board/name').write_text('rg40xx-h')
        self.assertFalse(settings.available())

    def resource(self):
        image = self.root / 'image.bin'
        data = bytearray(b'\x5a' * 100000)
        start, length = 1024, 65536
        data[start:start + 512] = bytes(512)
        data[start:start + 4] = b'RSCE'; data[start + 9] = 1; data[start + 10] = 1
        for index, (name, block) in enumerate((('logo.bmp', 10), ('logo_kernel.bmp', 30), ('rk3576.dtb', 50))):
            offset = start + (index + 1) * 512
            data[offset:offset + 512] = bytes(512)
            data[offset:offset + 4] = b'ENTR'
            data[offset + 4:offset + 4 + len(name)] = name.encode()
            struct.pack_into('<III', data, offset + 256, 0, block, 500)
        data[start + 4 * 512:start + 4 * 512 + 4] = bytes(4)
        image.write_bytes(data)
        return image, {'offset': start, 'bytes': length}

    def test_vita_artwork_changes_only_original_logo_slots_and_size_fields(self):
        image, partition = self.resource()
        before = IMAGE.protected_digest(image, ART.mutable_logo_regions(image, partition))
        logo = self.root / 'logo.bmp'; logo.write_bytes(b'BM' + b'new Tater logo' * 20)
        ART.install_resource_logos(image, partition, logo)
        self.assertEqual(before, IMAGE.protected_digest(image, ART.mutable_logo_regions(image, partition)))
        entries = ART.resource_entries(image, partition)
        self.assertEqual(next(e for e in entries if e['name'].endswith('.dtb'))['size'], 500)
        self.assertEqual([e['size'] for e in entries[:2]], [logo.stat().st_size] * 2)

    def test_hashed_or_oversized_resource_logos_are_rejected_before_writing(self):
        image, partition = self.resource(); before = image.read_bytes()
        logo = self.root / 'logo.bmp'; logo.write_bytes(b'BM' + b'x' * 20000)
        with self.assertRaises(ValueError): ART.install_resource_logos(image, partition, logo)
        self.assertEqual(image.read_bytes(), before)
        data = bytearray(before); struct.pack_into('<I', data, partition['offset'] + 512 + 256, 1); image.write_bytes(data)
        with self.assertRaises(ValueError): ART.mutable_logo_regions(image, partition)

    def test_legacy_vita_logo_length_is_replaced_without_writing_past_partition(self):
        image, partition = self.resource()
        data = bytearray(image.read_bytes())
        struct.pack_into('<I', data, partition['offset'] + 2 * 512 + 264, 8 * 1024**2)
        image.write_bytes(data)
        before = IMAGE.protected_digest(image, ART.mutable_logo_regions(image, partition))
        logo = self.root / 'logo.bmp'; logo.write_bytes(b'BM' + b'x' * 100)
        ART.install_resource_logos(image, partition, logo)
        self.assertEqual(before, IMAGE.protected_digest(image, ART.mutable_logo_regions(image, partition)))

    def test_native_link_audit_checks_underlying_port_binaries_not_shell_wrappers(self):
        base = self.root / 'system'
        app = base / 'opt/muos/share/application/Tater Tube'
        paths = ['usr/bin/240mp', 'usr/share/240mp/runtime/plugins/platforms/libqlinuxfb.so',
                 'player/bin/mpv.bin', 'usr/share/240mp/vendor/moonlight-sdl/bin/moonlight.bin']
        for port, binary in (('sm64coopdx', 'sm64coopdx.native'), ('shipwright', 'soh.elf.native'),
                             ('2ship2harkinian', '2s2h.elf.native'), ('starship', 'starship-bin'),
                             ('spaghettikart', 'Spaghettify.native'), ('dusklight', 'dusklight-bin')):
            paths.append(f'usr/share/240mp/vendor/ports/{port}/{binary}')
        for name in paths:
            path = app / name; path.parent.mkdir(parents=True, exist_ok=True); path.write_bytes(b'\x7fELF' + bytes(64))
        for port in ('starship', 'dusklight'):
            (app / f'usr/share/240mp/vendor/ports/{port}/{port}.native').write_text('#!/bin/sh\nexec original-game-bin\n')
        with patch.object(IMAGE.subprocess, 'run', return_value=__import__('subprocess').CompletedProcess([], 0, 'linked', '')) as command:
            self.assertEqual(IMAGE.audit_runtimes(base, self.root / 'abi.log'), 10)
            programs = [call.args[0][-1] for call in command.call_args_list]
            self.assertTrue(any(program.endswith('/starship-bin') for program in programs))
            self.assertFalse(any(program.endswith('/starship.native') for program in programs))


if __name__ == '__main__':
    unittest.main()
