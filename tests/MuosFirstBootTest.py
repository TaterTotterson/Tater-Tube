#!/usr/bin/env python3
"""Exercise first-boot orchestration with disposable, non-device commands."""
import importlib.util
import os
from pathlib import Path
import subprocess
import tempfile
import unittest

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('image_first_boot', ROOT / 'packaging/muos/assemble-image.py')
IMAGE = importlib.util.module_from_spec(spec)
spec.loader.exec_module(IMAGE)
FACTORY = ROOT / 'tests/fixtures/muos2606/factory.sh'


class MuosFirstBootTest(unittest.TestCase):
    def test_native_storage_reset_is_retained_without_native_ui(self):
        result = IMAGE.patch_factory(FACTORY.read_text())
        self.assertNotIn('/opt/muos/frontend/', result)
        self.assertNotIn('mux/install.sh', result)
        self.assertNotIn('factory.mp3', result)
        self.assertIn('IMPORT_OEM_PROFILE', result)
        self.assertIn('if ! /opt/muos/script/system/reset.sh;', result)
        self.assertLess(result.index('/opt/muos/script/system/reset.sh'), result.index('boot/factory_reset" "0"'))
        self.assertIn('tater-muos-setup stage complete', result)

    def run_factory(self, fail=False):
        with tempfile.TemporaryDirectory() as temporary:
            base = Path(temporary)
            muos = base / 'muos'
            calls = base / 'calls'
            for folder in ('script/var', 'script/system', 'script/device', 'config/boot', 'log', 'share'):
                (muos / folder).mkdir(parents=True, exist_ok=True)
            (base / 'tmp').mkdir()
            (base / 'sbin').mkdir()
            (base / 'bin').mkdir()
            flag = muos / 'config/boot/factory_reset'
            flag.write_text('1')
            functions = '''
MUOS_RUN_DIR="$TATER_TEST_ROOT/tmp"
MUOS_SHARE_DIR="$TATER_TEST_ROOT/muos/share"
GET_VAR() { printf ''; }
SET_VAR() { printf '%s\\n' "$*" >>"$TATER_TEST_ROOT/calls"; }
SET_VAR_DURABLE() {
 printf '%s\\n' "$*" >>"$TATER_TEST_ROOT/calls"
 if [ "$2" = boot/factory_reset ]; then printf '%s' "$3" >"$TATER_TEST_ROOT/muos/config/boot/factory_reset"; fi
}
LOG_INFO() { :; }
LOG_WARN() { :; }
RUN_DEVICE_SCRIPT() { :; }
RESET_MIXER() { :; }
HOTKEY() { :; }
EXFAT_NATIVE_BUILTIN() { return 1; }
EXFAT_NATIVE_READY() { return 0; }
'''
            (muos / 'script/var/service.sh').write_text(functions)
            (muos / 'script/var/storage.sh').touch()
            (muos / 'script/device/speaker.sh').write_text('#!/bin/sh\nexit 0\n')
            (muos / 'script/device/speaker.sh').chmod(0o755)
            reset = muos / 'script/system/reset.sh'
            reset.write_text('#!/bin/sh\nprintf "reset-called\\n" >>"$TATER_TEST_ROOT/calls"\nexit ' + ('1' if fail else '0') + '\n')
            reset.chmod(0o755)
            setup = base / 'sbin/tater-muos-setup'
            setup.write_text('#!/bin/sh\nprintf "setup %s\\n" "$*" >>"$TATER_TEST_ROOT/calls"\n')
            setup.chmod(0o755)
            for name in ('date', 'sleep', 'ldconfig', 'hwclock'):
                tool = base / 'bin' / name
                tool.write_text('#!/bin/sh\nexit 0\n')
                tool.chmod(0o755)
            pgrep = base / 'bin/pgrep'
            pgrep.write_text('#!/bin/sh\nexit 1\n')
            pgrep.chmod(0o755)
            text = IMAGE.patch_factory(FACTORY.read_text())
            text = text.replace('/tmp/', str(base / 'tmp') + '/')
            text = text.replace('/lib/', str(base / 'lib') + '/').replace('/lib32/', str(base / 'lib32') + '/')
            text = text.replace('/opt/muos', str(muos)).replace('/usr/bin/tater-muos-setup', str(setup))
            script = base / 'factory.sh'
            script.write_text(text)
            result = subprocess.run(['sh', str(script)], env={**os.environ,
                'PATH': str(base / 'bin') + os.pathsep + os.environ['PATH'],
                'TATER_TEST_ROOT': str(base)}, capture_output=True, text=True, timeout=5)
            self.assertTrue(calls.exists(), result.stderr)
            return result.returncode, flag.read_text(), calls.read_text()

    def test_automatic_setup_marks_complete_only_after_native_reset(self):
        code, flag, calls = self.run_factory()
        self.assertEqual(code, 0)
        self.assertEqual(flag, '0')
        self.assertIn('setup start', calls)
        self.assertLess(calls.index('reset-called'), calls.index('boot/factory_reset 0'))
        self.assertLess(calls.index('boot/factory_reset 0'), calls.index('setup stage complete'))

    def test_failed_reset_keeps_first_boot_marker_and_tater_failure_screen(self):
        code, flag, calls = self.run_factory(fail=True)
        self.assertNotEqual(code, 0)
        self.assertEqual(flag, '1')
        self.assertIn('setup failure', calls)
        self.assertNotIn('setup stage complete', calls)

    def test_boot_progress_and_critical_errors_do_not_launch_native_ui(self):
        result = IMAGE.patch_boot_progress('BOOT_PROGRESS_START() {\n old_native_call\n}\n')
        self.assertIn('return 0', result)
        result = IMAGE.patch_critical_failure('/opt/muos/frontend/muxmessage 0 "$MESSAGE"\nsleep 10\n')
        self.assertNotIn('/opt/muos/frontend/', result)
        self.assertIn('tater-muos-setup failure', result)
        with self.assertRaises(RuntimeError): IMAGE.patch_critical_failure('changed upstream')


if __name__ == '__main__': unittest.main()
