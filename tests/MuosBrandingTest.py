#!/usr/bin/env python3
"""Verify first-boot notice removal and splash priority without device access."""
import importlib.util
import json
import struct
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('branding_image', ROOT / 'packaging/muos/assemble-image.py')
IMAGE = importlib.util.module_from_spec(spec)
spec.loader.exec_module(IMAGE)
FIXTURE = ROOT / 'tests/fixtures/muos2606'


class MuosBrandingTest(unittest.TestCase):
    def test_startup_defaults_and_firmware_screens(self):
        defaults = json.loads((ROOT / 'packaging/muos/defaults.json').read_text())['app']
        self.assertNotIn('boot_image', defaults)
        self.assertNotIn('boot_sound', defaults)
        for screen, ratio in (('assets/images/startup/sunset-arcade-reboot.png', 4/3),
                              (IMAGE.BOOT_LOGO, 16/9)):
            with (ROOT / screen).open('rb') as image:
                header = image.read(24)
                self.assertEqual(header[:8], b'\x89PNG\r\n\x1a\n')
                w, h = struct.unpack_from('>II', header, 16)
                self.assertAlmostEqual(w/h, ratio, delta=0.002)
        self.assertIn(IMAGE.BOOT_LOGO, (ROOT / 'views/Components/StartupScreen.qml').read_text())
        self.assertIn(IMAGE.BOOT_LOGO.removeprefix('assets/images/'),
                      (ROOT / 'scripts/lib/pi-setup.sh').read_text())

    @unittest.skipUnless(importlib.util.find_spec('PIL'), 'Firmware builder requires Pillow')
    def test_native_artwork_for_all_displays(self):
        devices = json.loads((ROOT / 'packaging/muos/devices.json').read_text())['devices']
        sizes = {(d['display']['width'], d['display']['height']) for d in devices}
        for w, h in sizes:
            with self.subTest(size=(w, h)):
                boot = IMAGE.firmware_splash(ROOT, (w, h))
                self.assertEqual(boot.size, (w, h))
                self.assertEqual(boot.mode, 'RGB')
                # Check the mark and the muOS credit separately on the black canvas.
                split = h * 9 // 10
                left, top, right, bottom = boot.crop((0, 0, w, split)).getbbox()
                self.assertGreater(min(left, w - right), w * 0.07)
                self.assertGreater(min(top, h - bottom), h * 0.14)
                self.assertAlmostEqual((left + right) / 2, w / 2, delta=w * 0.01)
                self.assertAlmostEqual((top + bottom) / 2, h / 2, delta=h * 0.01)
                self.assertAlmostEqual((right - left) / (bottom - top), 1.66, delta=0.04)
                self.assertGreater(right - left, w * 0.58)
                credit = boot.crop((0, split, w, h)).getbbox()
                self.assertIsNotNone(credit)
                self.assertAlmostEqual(credit[0] + credit[2], w, delta=2)
                self.assertLess(credit[3], h - split)
                self.assertEqual(IMAGE.firmware_splash(ROOT, (w, h), reboot=True).size, (w, h))

    def test_only_the_first_boot_community_popup_is_removed(self):
        original = (FIXTURE / 'S01init.sh').read_text()
        patched = IMAGE.patch_first_boot_notice(original)
        self.assertNotIn('/opt/muos/frontend/muwarn', patched)
        self.assertIn('/opt/muos/script/device/module.sh load', patched)
        self.assertIn('BATTERY start', patched)
        removed = '\t[ "$FACTORY_RESET" -eq 1 ] && /opt/muos/frontend/muwarn &'
        added = '\t# Tater first-boot progress replaces the one-time community popup.'
        self.assertEqual(original.replace(removed, ''), patched.replace(added, ''))
        with self.assertRaises(RuntimeError): IMAGE.patch_first_boot_notice('changed upstream')

    def test_tater_splash_bypasses_theme_scaling_and_recolouring(self):
        text = IMAGE.patch_splash_theme((FIXTURE / 'theme.sh').read_text())
        with tempfile.TemporaryDirectory() as temporary:
            base = Path(temporary)
            image = base / 'splash/640x480/reboot.png'
            image.parent.mkdir(parents=True)
            image.write_bytes(b'fixture image')
            log = base / 'args'
            binary = base / 'musplash'
            binary.write_text('#!/bin/sh\nprintf "%s\\n" "$@" >"$TATER_TEST_ARGS"\n')
            binary.chmod(0o755)
            # Only execute the renderer-selection function with stubbed commands.
            function = text[text.index('SHOW_SPLASH() {'):]
            function = function.replace('/opt/muos/frontend/musplash', str(binary))
            function = function.replace('/opt/tater-tube/splash', str(base / 'splash'))
            script = base / 'preview.sh'
            script.write_text('''#!/bin/sh
GET_VAR() {
 case "$2" in
  screen/internal/width) printf 640;;
  screen/internal/height) printf 480;;
  screen/splash_rotate) printf 0;;
  settings/advanced/splash_scale) printf 3;;
  theme/active) printf MustardOS;;
 esac
}
FBCON_DISABLE() { :; }
MUOS_STORE_DIR=/unused
MUOS_SHARE_DIR=/unused
MUOS_LOG_DIR=/unused
''' + function + '\nSHOW_SPLASH reboot "' + str(base / 'ready') + '" 0\n')
            result = subprocess.run(['sh', str(script)], env={**os.environ, 'TATER_TEST_ARGS': str(log)}, capture_output=True, text=True, timeout=5)
            self.assertEqual(result.returncode, 0, result.stderr)
            args = log.read_text().splitlines()
            self.assertEqual(args[:2], ['-i', str(image)])
            self.assertEqual(args[args.index('-s') + 1], '0')
            self.assertEqual(args[args.index('-g') + 1], '000000:000000')
            self.assertNotIn('-t', args)
            self.assertEqual(args[args.index('-n') + 1], str(base / 'ready'))


if __name__ == '__main__': unittest.main()
