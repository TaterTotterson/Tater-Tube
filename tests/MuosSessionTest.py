#!/usr/bin/env python3
"""Run actual crashing/hung child processes inside a disposable Tater session."""
import importlib.util
import os
from pathlib import Path
import signal
import sys
import tempfile
import unittest
from unittest.mock import Mock

ROOT = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('tater_session', ROOT / 'packaging/muos/tater-session.py')
MODULE = importlib.util.module_from_spec(spec)
spec.loader.exec_module(MODULE)


class MuosSessionTest(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.base = Path(temporary.name)
        self.data = self.base / 'data'
        self.run = self.base / 'run/tater-tube'
        self.data.mkdir()
        self.config = self.data / 'config.json'
        self.config.write_text('{"keep":"my settings"}')

    def session(self, code, **kwargs):
        script = self.base / 'app.py'
        script.write_text('import os,time,signal,subprocess,sys\nfrom pathlib import Path\n'
                          'run=Path(os.environ["TATER_TUBE_READY_FILE"]).parent\n' + code)
        return MODULE.Session([sys.executable, str(script)], self.run, self.data,
                              ready_timeout=.25, retry_delay=.01, **kwargs)

    def test_repeated_crashes_open_recovery_without_resetting_config(self):
        session = self.session('''
if os.environ['TATER_TUBE_RECOVERY'] == '1':
    (run/'ui-ready').write_text(str(os.getpid()))
    (run/'session-action').write_text('shutdown')
else:
    os.kill(os.getpid(), signal.SIGKILL)
''', crash_limit=2)
        self.assertEqual(session.run_session(), MODULE.POWER_OFF)
        events = (self.data / 'session.log').read_text()
        self.assertEqual(events.count('unexpected-exit'), 2)
        self.assertIn('recovery-required', events)
        self.assertEqual(self.config.read_text(), '{"keep":"my settings"}')

    def test_requested_recovery_and_legacy_action_never_leave_tater(self):
        for action in ('recovery', 'native-recovery'):
            session = self.session("if os.environ['TATER_TUBE_RECOVERY'] == '1':\n    (run/'session-action').write_text('shutdown')\nelse:\n    (run/'session-action').write_text(%r)\n" % action)
            self.assertEqual(session.run_session(), MODULE.POWER_OFF)
        self.assertIn('"recovery": true', (self.data / 'session.log').read_text())

    def test_selected_recovery_boot_starts_recovery_first(self):
        session = self.session("assert os.environ['TATER_TUBE_RECOVERY'] == '1'\n(run/'session-action').write_text('shutdown')\n", start_in_recovery=True)
        self.assertEqual(session.run_session(), MODULE.POWER_OFF)

    def test_artwork_waits_for_normal_ui_and_retries_after_updater_unlocks(self):
        session = self.session("""
(run/'ui-ready').write_text(str(os.getpid()))
time.sleep(.3 if os.environ['TATER_TUBE_RECOVERY'] == '1' else 1.5)
""")
        sync = session.sync_artwork = Mock(side_effect=[False, True])
        self.assertEqual(session.launch(True), (0, True))
        sync.assert_not_called()
        self.assertEqual(session.launch(False), (0, True))
        self.assertEqual(sync.call_count, 2)
        self.assertIsNone(session.sync_artwork)

    def test_artwork_failure_does_not_interrupt_the_menu(self):
        session = self.session("""
(run/'ui-ready').write_text(str(os.getpid()))
time.sleep(.3)
(run/'session-action').write_text('shutdown')
""")
        session.sync_artwork = Mock(side_effect=OSError('read-only'))
        self.assertEqual(session.run_session(), MODULE.POWER_OFF)
        self.assertIn('artwork-deferred', (self.data / 'session.log').read_text())

    def test_hung_startup_is_bounded(self):
        session = self.session('''
if os.environ['TATER_TUBE_RECOVERY'] == '1':
    (run/'session-action').write_text('shutdown')
else: time.sleep(30)
''', crash_limit=1)
        self.assertEqual(session.run_session(), MODULE.POWER_OFF)
        self.assertIn('startup-timeout', (self.data / 'session.log').read_text())

    def test_cold_launch_has_extra_grace_but_later_hangs_remain_bounded(self):
        session = self.session("\ncount=run/'count'\nn=int(count.read_text()) if count.exists() else 0\ncount.write_text(str(n+1))\nif os.environ['TATER_TUBE_RECOVERY'] == '1':\n    (run/'session-action').write_text('shutdown')\nelse:\n    time.sleep(.45)\n    (run/'ui-ready').write_text(str(os.getpid()))\n    (run/'session-action').write_text('restart')\n", initial_ready_timeout=1, crash_limit=1)
        self.assertEqual(session.run_session(), MODULE.POWER_OFF)
        events = (self.data / 'session.log').read_text()
        self.assertEqual(events.count('startup-timeout'), 1)
        self.assertIn('"action": "restart"', events)

    def test_restart_is_intentional_then_reboot(self):
        session = self.session('''
count=run/'count'
n=int(count.read_text()) if count.exists() else 0
count.write_text(str(n+1))
(run/'ui-ready').write_text(str(os.getpid()))
(run/'session-action').write_text('restart' if n == 0 else 'reboot')
''')
        self.assertEqual(session.run_session(), MODULE.REBOOT)
        self.assertNotIn('recovery-required', (self.data / 'session.log').read_text())
        self.assertFalse((self.run / 'ui-ready').exists())

    @unittest.skipUnless(sys.platform.startswith('linux'), 'Uses Linux session inventory')
    def test_crash_cleans_separate_media_process_group(self):
        session = self.session('''
if os.environ['TATER_TUBE_RECOVERY'] == '1':
    (run/'session-action').write_text('shutdown')
else:
    child=subprocess.Popen([sys.executable,'-c','import time;time.sleep(30)'], preexec_fn=lambda: os.setpgid(0,0))
    (run/'media-pid').write_text(str(child.pid))
    time.sleep(.15)
    os.kill(os.getpid(),signal.SIGKILL)
''', crash_limit=1)
        self.assertEqual(session.run_session(), MODULE.POWER_OFF)
        pid = int((self.run / 'media-pid').read_text())
        try:
            self.assertEqual(Path('/proc/%d/stat' % pid).read_text().rsplit(')',1)[1].split()[0], 'Z')
        except FileNotFoundError: pass

    def test_native_shutdown_does_not_restart_app(self):
        session = self.session('raise RuntimeError("must not launch")')
        (self.run.parent / 'quiet_halt').touch()
        self.assertEqual(session.run_session(), 0)
        self.assertFalse((self.data / 'tater-tube.log').exists())


if __name__ == '__main__': unittest.main()
