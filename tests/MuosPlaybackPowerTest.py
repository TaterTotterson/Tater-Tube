import importlib.util
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest

SOURCE = Path(__file__).resolve().parents[1]
HELPER = SOURCE / 'packaging/muos/playback-power.py'
spec = importlib.util.spec_from_file_location('playback_power', HELPER)
power = importlib.util.module_from_spec(spec)
spec.loader.exec_module(power)


class MuosPlaybackPowerTest(unittest.TestCase):
    def test_reclaims_dead_native_lease(self):
        with tempfile.TemporaryDirectory() as folder:
            flag = Path(folder) / 'idle_game_inhibit'
            flag.write_text('99999999')
            lease = power.IdleLease(flag)
            lease.acquire()
            self.assertEqual(flag.read_text().strip(), str(os.getpid()))
            lease.release()
            self.assertFalse(flag.exists())

    def test_handheld_kernel_without_task_children(self):
        with tempfile.TemporaryDirectory() as folder:
            proc = Path(folder)
            player = proc / '42'
            player.mkdir()
            (player / 'stat').write_text('42 (mpv player) S 10 1 1 0 0\n')
            (player / 'cmdline').write_bytes(b'mpv\0--input-ipc-server=/tmp/240mp-mpv.sock\0')
            self.assertTrue(power.media_active(10, proc))
            self.assertFalse(power.media_active(11, proc))

    def test_restores_normal_sleep(self):
        with tempfile.TemporaryDirectory() as folder:
            flag = Path(folder) / 'idle_game_inhibit'
            lease = power.IdleLease(flag)
            lease.acquire()
            self.assertTrue(flag.exists())
            lease.acquire()
            lease.release()
            self.assertFalse(flag.exists())

    def test_preserves_existing_native_lease(self):
        with tempfile.TemporaryDirectory() as folder:
            flag = Path(folder) / 'idle_game_inhibit'
            flag.write_text(str(os.getpid()))
            lease = power.IdleLease(flag)
            lease.acquire()
            lease.release()
            self.assertEqual(flag.read_text(), str(os.getpid()))

    def test_preserves_user_replacement(self):
        with tempfile.TemporaryDirectory() as folder:
            flag = Path(folder) / 'idle_game_inhibit'
            lease = power.IdleLease(flag)
            lease.acquire()
            replacement = Path(folder) / 'replacement'
            replacement.write_text('user changed setting')
            replacement.replace(flag)
            lease.release()
            self.assertEqual(flag.read_text(), 'user changed setting')

    @unittest.skipUnless(sys.platform == 'linux', 'Requires Linux procfs')
    def test_owner_exit_releases_lease(self):
        with tempfile.TemporaryDirectory() as folder:
            flag = Path(folder) / 'idle_game_inhibit'
            owner = subprocess.Popen([sys.executable, '-c',
                'import subprocess,sys,time; '
                'p=subprocess.Popen([sys.executable,"-c","import time;time.sleep(8)",'
                '"--input-ipc-server=/tmp/240mp-mpv.sock"]); '
                'time.sleep(1.5);p.terminate();p.wait()'])
            guard = subprocess.Popen([sys.executable, str(HELPER), '--owner-pid',
                                      str(owner.pid), '--run-dir', folder])
            try:
                deadline = time.monotonic() + 4
                while not flag.exists() and time.monotonic() < deadline:
                    time.sleep(0.02)
                self.assertTrue(flag.exists(), 'Active player must inhibit sleep')
                owner.wait(timeout=5)
                guard.wait(timeout=3)
                self.assertEqual(guard.returncode, 0)
                self.assertFalse(flag.exists(), 'Owner exit must restore display idle')
                self.assertFalse((Path(folder) / 'idle_sleep_inhibit').exists())
            finally:
                for process in (owner, guard):
                    if process.poll() is None:
                        process.terminate()
                    process.wait(timeout=3)
