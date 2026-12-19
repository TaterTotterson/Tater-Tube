"""Exercise the on-device artwork migration against disposable firmware folders."""
import fcntl
import hashlib
import importlib.util
import json
from pathlib import Path
import runpy
import shutil
import sys
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]
MUOS = ROOT / 'packaging/muos'
with patch.object(sys, 'path', [str(MUOS), *sys.path]):
    import boot_sync
    import profiles
    package_artwork = runpy.run_path(str(MUOS / 'build-app.py'))['package_artwork']


class MuosBootSyncTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.app = self.root / 'app'
        self.run = self.root / 'run'
        self.muos = self.root / 'opt/muos'
        self.state = self.muos / 'config/tater-ota'
        self.boot = self.root / 'mnt/boot/bootlogo.bmp'
        for path in (self.run, self.state, self.app, self.boot.parent):
            path.mkdir(parents=True)
        self.result = self.state / 'last-result.json'
        self.marker = self.state / 'installed-artwork'
        self.info = self.app / 'build-info.json'
        self.art = self.app / 'artwork'
        self.release = {'app_version': '2.0.1', 'revision': 24}
        self.info.write_text(json.dumps({'ota': self.release}))

    def sync(self):
        return boot_sync.after_update(self.app, self.run, self.root)

    def test_no_writes_during_install_or_after_rollback_or_on_fresh_images(self):
        self.assertTrue(self.sync())
        with (self.run / 'update.lock').open('a') as lock:
            fcntl.flock(lock, fcntl.LOCK_EX)
            self.assertFalse(self.sync())
        pending = self.state / 'pending.json'
        pending.touch()
        self.assertFalse(self.sync())
        pending.unlink()
        for status, revision in (('rolled-back', 24), ('installed', 23)):
            self.result.write_text(json.dumps({**self.release, 'status': status, 'revision': revision}))
            self.assertTrue(self.sync())
        self.assertFalse(self.marker.exists())
        self.assertFalse(self.boot.exists())

    def prepare(self, device):
        profile = profiles.runtime_profile(ROOT, device)
        self.release['target'] = profile['target']
        display = profile['display']
        resolution = '%dx%d' % (display['width'], display['height'])
        self.default = self.muos / 'share/bootlogo' / resolution / 'bootlogo.bmp'
        self.theme = self.muos / 'share/theme/MustardOS' / resolution / 'image/bootlogo.png'
        self.splash = self.root / 'opt/tater-tube/splash' / resolution
        self.splash.mkdir(parents=True, exist_ok=True)
        self.default.parent.mkdir(parents=True, exist_ok=True)
        self.theme.parent.mkdir(parents=True, exist_ok=True)
        self.theme.write_bytes(b'old theme')
        for path, field in (('device/config/board/name', 'board'), ('config/system/version', 'firmware'),
                            ('config/system/build', 'firmware_build')):
            (self.muos / path).parent.mkdir(exist_ok=True, parents=True)
            (self.muos / path).write_text(profile[field])
        shutil.copyfile(MUOS / 'device-profile.py', self.app / 'device-profile.py')
        (self.app / 'device-profile.json').write_text(json.dumps(profile))
        if self.art.exists():
            shutil.rmtree(self.art)
        package_artwork(ROOT, self.app, profile)
        art = {p.name: hashlib.sha256(p.read_bytes()).hexdigest() for p in self.art.iterdir()}
        self.info.write_text(json.dumps({'ota': self.release, 'artwork': art}))
        self.result.write_text(json.dumps({**self.release, 'status': 'installed'}))
        self.marker.unlink(missing_ok=True)
        self.backup = self.state / 'original-bootlogo.bmp'
        self.backup.unlink(missing_ok=True)
        self.bitmap = (self.art / 'bootlogo.bmp').read_bytes()
        self.old = self.bitmap[:-1] + bytes([self.bitmap[-1] ^ 1])
        self.default.write_bytes(self.old)
        self.boot.write_bytes(self.old)

    @unittest.skipUnless(importlib.util.find_spec('PIL'), 'Image builder requires Pillow')
    def test_ota_updates_every_screen_only_once(self):
        for device in profiles.catalog(ROOT)['devices']:
            with self.subTest(device=device['id']), patch.object(Path, 'is_mount', return_value=True), \
                    patch.object(boot_sync, 'apply_vita') as apply_vita:
                self.prepare(device['id'])
                self.assertTrue(self.sync())
                self.assertTrue(self.sync())
                self.assertTrue(self.marker.is_file())
                self.assertEqual(self.default.read_bytes(), self.bitmap)
                if device['board'] == 'rg-vita-pro':
                    apply_vita.assert_called_once_with(self.default)
                    self.assertEqual(self.boot.read_bytes(), self.old)
                else:
                    apply_vita.assert_not_called()
                    self.assertEqual(self.boot.read_bytes(), self.bitmap)
                    self.assertEqual(self.backup.read_bytes(), self.old)
                logo = (self.art / 'bootlogo.png').read_bytes()
                self.assertEqual(self.theme.read_bytes(), logo)
                for role in ('load', 'bootlogo', 'shutdown', 'reset'):
                    self.assertEqual((self.splash / (role + '.png')).read_bytes(), logo)
                self.assertEqual((self.splash / 'reboot.png').read_bytes(), (self.art / 'reboot.png').read_bytes())

    @unittest.skipUnless(importlib.util.find_spec('PIL'), 'Image builder requires Pillow')
    def test_refuses_missing_mount_wrong_device_or_corruption_then_recovers(self):
        self.prepare('rg40xxh')
        with self.assertRaisesRegex(RuntimeError, 'not mounted'):
            self.sync()
        with patch.object(Path, 'is_mount', return_value=True):
            board = self.muos / 'device/config/board/name'
            board.write_text('tui-brick-pro')
            with self.assertRaisesRegex(ValueError, 'does not match'):
                self.sync()
            board.write_text('rg40xx-h')
            bitmap = self.art / 'bootlogo.bmp'
            bitmap.write_bytes(self.old)
            with self.assertRaisesRegex(ValueError, 'checksum'):
                self.sync()
            self.assertEqual(self.boot.read_bytes(), self.old)
            self.assertEqual(self.default.read_bytes(), self.old)
            self.assertFalse(self.marker.exists())
            bitmap.write_bytes(self.bitmap)
            self.assertTrue(self.sync())
            self.assertEqual(self.boot.read_bytes(), self.bitmap)


if __name__ == '__main__':
    unittest.main()
