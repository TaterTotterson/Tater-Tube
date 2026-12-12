#!/usr/bin/env python3
"""Exercise the real boot manager against a disposable native-service fixture."""

import os
from pathlib import Path
import subprocess
import tempfile
import sys
import unittest

SCRIPT = Path(__file__).resolve().parents[1] / 'packaging/muos/tater-start.sh'


class MuosStartupTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.run = self.root / 'run'
        self.run.mkdir()
        (self.run / 'boot_confirmed').touch()
        self.storage = self.root / 'storage'
        self.state = self.storage / 'MUOS/tater-tube'
        self.state.mkdir(parents=True)
        self.app = self.root / 'application/Tater Tube'
        self.app.mkdir(parents=True)
        (self.app / 'mux_launch.sh').write_text('#!/bin/sh\nexit 0\n')
        (self.app / 'mux_launch.sh').chmod(0o755)
        var = self.root / 'muos/script/var'
        var.mkdir(parents=True)
        (var / 'runtime.sh').write_text('''
MUOS_RUN_DIR="$TATER_TEST_ROOT/run"
APP_GO="$MUOS_RUN_DIR/application"
GET_VAR() {
    case "$2" in
        boot/factory_reset) printf '%s\\n' "$TATER_TEST_FACTORY" ;;
        storage/rom/mount) printf '%s\\n' "$TATER_TEST_ROOT/storage" ;;
        *) return 1 ;;
    esac
}
BOOT_CONFIRM_GRACE=1
BOOT_GUARD_CONFIRM() { touch "$MUOS_RUN_DIR/guard-confirmed" "$MUOS_RUN_DIR/boot_confirmed"; }
''')
        (var / 'service.sh').write_text('''
FRONTEND_RUNNING() { return 0; }
FRONTEND() { printf '%s\\n' "$*" >> "$MUOS_RUN_DIR/service-calls"; }
''')
        (var / 'func.sh').write_text('WAIT_FOR_AUDIO_READY() { :; }\nSET_DEFAULT_GOVERNOR() { :; }\nLED_CONTROL_CHANGE() { :; }\n')
        (var / 'boot.sh').write_text('WATCHDOG_START() { :; }\n')
        bin_dir = self.root / 'bin'
        bin_dir.mkdir()
        (bin_dir / 'setsid').write_text('#!/bin/sh\nprintf "%s\\n" "$*" >"$TATER_TEST_ROOT/run/session-launch"\n')
        (bin_dir / 'setsid').chmod(0o755)
        self.environment = {**os.environ, 'TATER_MUOS_ROOT': str(self.root / 'muos'),
                            'TATER_APP_DIRECTORY': str(self.app),
                            'TATER_TEST_ROOT': str(self.root), 'TATER_TEST_FACTORY': '0',
                            'PATH': str(bin_dir) + os.pathsep + os.environ['PATH']}

    def start(self):
        subprocess.run(['sh', str(SCRIPT)], env=self.environment, check=True, timeout=5)

    def assert_not_started(self):
        self.assertFalse((self.run / 'service-calls').exists())

    def test_native_install_must_finish_before_startup(self):
        self.environment['TATER_TEST_FACTORY'] = '1'
        self.start()
        self.assert_not_started()
        self.assertFalse((self.run / 'tater-start.lock').exists())
        self.environment['TATER_TEST_FACTORY'] = '0'
        self.start()
        self.assertEqual((self.run / 'application').read_text().strip(), str(self.app))
        self.assertEqual((self.run / 'service-calls').read_text(), 'stop\n')
        self.assertEqual((self.run / 'session-launch').read_text().strip(), '-f ' + str(self.app / 'mux_launch.sh'))
        self.start()
        self.assertEqual((self.run / 'service-calls').read_text(), 'stop\n')

    def test_recovery_boot_choice_selects_tater_recovery(self):
        (self.state / 'start-at-boot').write_text('0\n')
        self.start()
        self.assertEqual((self.run / 'tater-tube/start-mode').read_text().strip(), 'recovery')

    def test_recovery_file_overrides_enabled_startup(self):
        (self.state / 'start-at-boot').write_text('1\n')
        (self.state / 'no-autostart.txt').touch()
        self.start()
        self.assertEqual((self.run / 'tater-tube/start-mode').read_text().strip(), 'recovery')

    def test_shutdown_or_missing_app_does_not_launch_other_menus(self):
        (self.run / 'quiet_halt').touch()
        self.start()
        self.assert_not_started()
        (self.run / 'quiet_halt').unlink()
        (self.app / 'mux_launch.sh').unlink()
        self.start()
        self.assert_not_started()

    def test_prepare_selects_app_without_launching_the_native_menu(self):
        result = subprocess.run(['sh', str(SCRIPT), 'prepare'], env=self.environment, timeout=5)
        self.assertEqual(result.returncode, 0)
        self.assertEqual((self.run / 'application').read_text().strip(), str(self.app))
        self.assert_not_started()

    def test_native_safe_mode_selects_tater_recovery(self):
        (self.run / 'safe_mode').touch()
        result = subprocess.run(['sh', str(SCRIPT), 'prepare'], env=self.environment, timeout=5)
        self.assertEqual(result.returncode, 0)
        self.assertEqual((self.run / 'tater-tube/start-mode').read_text().strip(), 'recovery')
        self.assert_not_started()

    @unittest.skipUnless(sys.platform.startswith('linux'), 'Native Linux process-name check')
    def test_only_a_rendered_running_app_confirms_direct_boot(self):
        (self.run / 'boot_confirmed').unlink()
        app = subprocess.Popen([sys.executable, '-c',
            'import ctypes,time; ctypes.CDLL(None).prctl(15,b"240mp",0,0,0); print("ready",flush=True); time.sleep(15)'],
            stdout=subprocess.PIPE, text=True)
        try:
            self.assertEqual(app.stdout.readline().strip(), 'ready')
            ready = self.run / 'tater-tube/ui-ready'
            ready.parent.mkdir()
            ready.write_text(str(app.pid) + '\n')
            subprocess.run(['sh', str(SCRIPT), 'confirm'], env=self.environment, check=True, timeout=5)
            self.assertTrue((self.run / 'guard-confirmed').exists())
            self.assert_not_started()
        finally:
            app.terminate()
            app.wait(timeout=5)
            app.stdout.close()


if __name__ == '__main__':
    unittest.main()
