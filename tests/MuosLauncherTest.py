#!/usr/bin/env python3
"""Run the launcher with muOS's newline-free setting-read contract."""

import os
from pathlib import Path
import subprocess
import tempfile
import unittest

SOURCE = Path(__file__).resolve().parents[1] / 'packaging/muos/mux_launch.sh'


class MuosLauncherTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix='tater-launch-')
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name)
        self.muos = self.root / 'muos'
        self.run = self.root / 'run'
        self.storage = self.root / 'storage'
        self.app = self.root / 'Tater Tube'
        self.data = self.storage / 'MUOS/tater-tube/data'
        for folder in (self.muos / 'config/system', self.muos / 'device/config/board',
                       self.muos / 'script/var', self.app / 'usr/bin', self.storage):
            folder.mkdir(parents=True)
        (self.muos / 'config/system/version').write_text('2606.0_ANDROMEDA')
        (self.muos / 'device/config/board/name').write_text('rg40xx-h')
        setting = self.root / 'rom-mount'
        setting.write_text(str(self.storage))  # Native settings omit trailing newlines.
        # GET_VAR uses read followed by printf in the installed muOS config.sh.
        # read returns 1 at EOF without a newline, even after reading the value.
        (self.muos / 'script/var/func.sh').write_text('''
BOOT_PROGRESS_STOP() { :; }
GET_VAR() {
    VALUE=
    IFS= read -r VALUE <"$TATER_TEST_SETTING"
    printf '%s' "$VALUE"
}
SETUP_APP() {
    VALUE=$(GET_VAR device storage/rom/mount)
    if [ -f "$TATER_TEST_CONTROLLER" ]; then
        IFS= read -r STYLE <"$TATER_TEST_CONTROLLER"
    fi
    [ -n "$VALUE" ]
}
''')
        loader = self.root / 'loader'
        loader.write_text('#!/bin/sh\nshift 2\nshift 2\nexec "$@"\n')
        loader.chmod(0o755)
        self.binary = self.app / 'usr/bin/240mp'
        self.binary.write_text('''#!/bin/sh
printf 'runtime=%s\ndata=%s\nprobe=%s\n' "$XDG_RUNTIME_DIR" "$DATA_ROOT" "${MP240_PROBE_QUIT_AFTER_MS-unset}"
''')
        self.binary.chmod(0o755)
        frontend = self.app / 'tater-frontend.sh'
        frontend.write_text('#!/bin/sh\nexec "' + str(loader) + '" --library-path unused --argv0 unused "' + str(self.binary) + '" >"$DATA_ROOT/tater-tube.log"\n')
        frontend.chmod(0o755)
        (self.app / 'device-settings.py').write_text("print('{}')\n")
        (self.app / 'defaults.json').write_text('{"test":true}\n')
        # Map fixed OS paths into an isolated fixture; no test hooks in shipping code.
        launcher = SOURCE.read_text().replace('/opt/muos', str(self.muos))
        launcher = launcher.replace('/run/muos', str(self.run))
        launcher = launcher.replace('/lib/ld-linux-aarch64.so.1', str(loader))
        self.launcher = self.app / 'mux_launch.sh'
        self.launcher.write_text(launcher)
        self.environment = {**os.environ, 'TATER_TEST_SETTING': str(setting),
                            'TATER_TEST_CONTROLLER': str(self.root / 'controller'),
                            'MP240_PROBE_QUIT_AFTER_MS': '20000'}

    def launch(self):
        return subprocess.run(['sh', str(self.launcher)], env=self.environment,
                              text=True, capture_output=True, timeout=5)

    def test_newline_free_native_setting_reaches_application(self):
        result = self.launch()
        self.assertEqual(result.returncode, 0, result.stderr)
        runtime = self.run / 'tater-tube/runtime'
        self.assertEqual(runtime.stat().st_mode & 0o777, 0o700)
        self.assertEqual((self.data / 'tater-tube.log').read_text().splitlines(),
                         [f'runtime={runtime}', f'data={self.data}', 'probe=unset'])
        self.assertEqual((self.data / 'config.json').read_text(), '{"test":true}\n')
        self.assertFalse((self.data / 'runtime').exists())

    def test_muos_menu_controller_flag_reaches_application(self):
        # SETUP_SDL_ENVIRONMENT reads this file directly in the native helper.
        # With errexit, its successful EOF-without-newline read aborts launch.
        (self.root / 'controller').write_text('system')
        result = self.launch()
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('probe=unset', (self.data / 'tater-tube.log').read_text())

    def test_missing_binary_is_reported_before_exec(self):
        self.binary.unlink()
        self.assertNotEqual(self.launch().returncode, 0)
        log = (self.run / 'tater-tube/launcher.log').read_text()
        self.assertIn('Application executable is missing', log)

    def test_wrong_device_is_reported_before_native_setup(self):
        (self.muos / 'device/config/board/name').write_text('another-device')
        self.assertNotEqual(self.launch().returncode, 0)
        log = (self.run / 'tater-tube/launcher.log').read_text()
        self.assertIn('does not match the handheld and firmware base', log)
        self.assertFalse(self.data.exists())


if __name__ == '__main__':
    unittest.main()
