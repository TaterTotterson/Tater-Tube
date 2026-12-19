#!/usr/bin/env python3
"""Own the Tater session and recover without launching the firmware menu."""

from collections import deque
import json
import os
from pathlib import Path
import signal
import subprocess
import time

POWER_OFF = 11
REBOOT = 12


class Session:
    def __init__(self, command, run_dir, data_dir, ready_timeout=10,
                 crash_limit=3, crash_window=60, retry_delay=0.75, initial_ready_timeout=None, start_in_recovery=False):
        self.command = command
        self.run = Path(run_dir)
        self.data = Path(data_dir)
        self.ready_timeout = ready_timeout
        self.initial_ready_timeout = initial_ready_timeout if initial_ready_timeout is not None else ready_timeout
        self.launch_count = 0
        self.start_in_recovery = start_in_recovery
        self.sync_artwork = None
        self.crash_limit = crash_limit
        self.crash_window = crash_window
        self.retry_delay = retry_delay
        self.stopping = False
        self.child = None
        self.crashes = deque()
        self.run.mkdir(parents=True, exist_ok=True)
        self.data.mkdir(parents=True, exist_ok=True)

    def stop(self, *_):
        self.stopping = True
        if self.child and self.child.poll() is None:
            self.kill_group(self.child.pid, signal.SIGTERM)

    @staticmethod
    def kill_group(pid, sig):
        # Resolver/game subprocesses may create additional process groups, but
        # stay in the app's session. Native service daemons use their own sessions.
        groups = {pid}
        if Path('/proc').is_dir():
            for entry in Path('/proc').glob('[0-9]*/stat'):
                try:
                    fields = entry.read_text().rsplit(')', 1)[1].split()
                    if int(fields[3]) == pid:
                        groups.add(int(fields[2]))
                except (OSError, ValueError, IndexError):
                    continue
        for group in groups:
            try:
                os.killpg(group, sig)
            except ProcessLookupError:
                pass

    def clean_group(self, pid):
        # Each app gets its own process group. Native service daemons create
        # their own sessions and are deliberately outside this cleanup.
        self.kill_group(pid, signal.SIGTERM)
        deadline = time.monotonic() + 0.5
        while time.monotonic() < deadline:
            time.sleep(0.05)
        self.kill_group(pid, signal.SIGKILL)

    def note(self, event, **fields):
        path = self.data / 'session.log'
        if path.exists() and path.stat().st_size > 262144:
            self.rotate(path)
        with path.open('a') as stream:
            stream.write(json.dumps({'event': event, 'time': time.time(), **fields}) + '\n')

    def action(self):
        path = self.run / 'session-action'
        try:
            value = path.read_text().strip()
        except OSError:
            return ''
        path.unlink(missing_ok=True)
        if value == 'native-recovery': value = 'recovery'  # Older app packages enter Tater recovery too.
        return value if value in ('restart', 'recovery', 'shutdown', 'reboot') else ''

    def rotate(self, path):
        previous = path.with_suffix('.previous.log')
        if path.exists():
            previous.unlink(missing_ok=True)
            path.replace(previous)

    def launch(self, recovery):
        timeout = self.initial_ready_timeout if self.launch_count == 0 else self.ready_timeout
        self.launch_count += 1
        ready = self.run / 'ui-ready'
        ready.unlink(missing_ok=True)
        (self.run / 'session-action').unlink(missing_ok=True)
        env = {**os.environ, 'TATER_TUBE_READY_FILE': str(ready),
               'TATER_TUBE_SESSION_ACTION': str(self.run / 'session-action'),
               'TATER_TUBE_RECOVERY': '1' if recovery else '0'}
        log = self.data / ('tater-recovery.log' if recovery else 'tater-tube.log')
        self.rotate(log)
        with log.open('ab', buffering=0) as stream:
            self.child = subprocess.Popen(self.command, env=env, stdout=stream,
                                          stderr=subprocess.STDOUT, start_new_session=True)
            began = time.monotonic()
            rendered = False
            next_artwork_check = 0
            while self.child.poll() is None:
                try:
                    rendered = rendered or ready.read_text().strip() == str(self.child.pid)
                except OSError:
                    pass
                if self.stopping:
                    self.kill_group(self.child.pid, signal.SIGTERM)
                    try:
                        self.child.wait(timeout=1)
                    except subprocess.TimeoutExpired:
                        self.kill_group(self.child.pid, signal.SIGKILL)
                elif not rendered and time.monotonic() - began > timeout:
                    self.note('startup-timeout', recovery=recovery)
                    self.kill_group(self.child.pid, signal.SIGKILL)
                elif rendered and not recovery and self.sync_artwork and time.monotonic() >= next_artwork_check:
                    # Older updaters wait for the new UI before committing the OTA.
                    # Never touch the native logo while rollback is still possible.
                    try:
                        if self.sync_artwork():
                            self.sync_artwork = None
                        next_artwork_check = time.monotonic() + 1
                    except Exception as exc:
                        self.sync_artwork = None  # Retry on the next session.
                        self.note('artwork-deferred', error=str(exc))
                time.sleep(0.1)
            code = self.child.wait()
            self.clean_group(self.child.pid)
            ready.unlink(missing_ok=True)
            return code, rendered

    def run_session(self):
        recovery = self.start_in_recovery
        while not self.stopping:
            if (self.run.parent / 'quiet_halt').exists():
                return 0
            code, rendered = self.launch(recovery)
            requested = self.action()
            self.note('exited', recovery=recovery, exit_code=code, rendered=rendered,
                      action=requested or 'unexpected-exit')
            if self.stopping:
                return 0
            if requested == 'shutdown': return POWER_OFF
            if requested == 'reboot': return REBOOT
            if requested == 'recovery':
                recovery = True
                self.crashes.clear()
            elif requested == 'restart':
                recovery = False
                self.crashes.clear()
            elif not recovery:
                now = time.monotonic()
                self.crashes.append(now)
                while self.crashes and self.crashes[0] < now - self.crash_window:
                    self.crashes.popleft()
                recovery = len(self.crashes) >= self.crash_limit
                if recovery:
                    self.note('recovery-required', failures=len(self.crashes))
            time.sleep(self.retry_delay if not recovery else max(1, self.retry_delay))
        return 0


def main():
    app = Path(__file__).resolve().parent
    root = Path(os.environ['APP_ROOT'])
    data = Path(os.environ['DATA_ROOT'])
    run = Path(os.environ.get('TATER_TUBE_SESSION_RUN', '/run/muos/tater-tube'))
    binary = str(app / 'usr/bin/240mp')
    command = ['/lib/ld-linux-aarch64.so.1', '--library-path', str(root / 'runtime/lib'),
               '--argv0', binary, binary]
    session = Session(command, run, data, initial_ready_timeout=30,
                      start_in_recovery=os.environ.get('TATER_TUBE_START_RECOVERY') == '1')
    if (app / 'boot_sync.py').is_file():
        def sync_artwork():
            from boot_sync import after_update
            return after_update(app, run)
        session.sync_artwork = sync_artwork
    for sig in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP, signal.SIGUSR1):
        signal.signal(sig, session.stop)
    (run / 'session.pid').write_text(str(os.getpid()) + '\n')
    try:
        return session.run_session()
    finally:
        (run / 'session.pid').unlink(missing_ok=True)


if __name__ == '__main__':
    raise SystemExit(main())
