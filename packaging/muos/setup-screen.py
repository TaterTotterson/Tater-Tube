#!/usr/bin/env python3
"""Show Tater's first-boot progress. This program never formats or mounts storage."""
import json
import importlib.util
import os
from pathlib import Path
import signal
import subprocess
import sys
import time

APP = Path('/opt/muos/share/application/Tater Tube')
RUN = Path('/run/muos/tater-tube')
MESSAGES = {'storage': 'Preparing your SD card', 'runtime': 'Setting up Tater',
            'complete': 'Setup complete. Restarting…',
            'failure': 'Setup could not finish.'}


def update(stage):
    if stage not in MESSAGES:
        raise ValueError('Unknown setup stage')
    RUN.mkdir(parents=True, exist_ok=True)
    path = RUN / 'setup-state.json'
    temporary = path.with_suffix('.new')
    temporary.write_text(json.dumps({'message': MESSAGES[stage], 'failed': stage == 'failure',
                                     'complete': stage == 'complete'}) + '\n')
    temporary.replace(path)


def renderer_pid():
    try:
        pid = int((RUN / 'setup-pid').read_text())
        values = (Path('/proc') / str(pid) / 'environ').read_bytes().split(b'\0')
        if b'TATER_TUBE_SETUP=1' in values:
            os.kill(pid, 0)
            return pid
    except (OSError, ValueError):
        pass
    return None


def start():
    RUN.mkdir(parents=True, exist_ok=True)
    if renderer_pid():
        return
    if not (RUN / 'setup-state.json').exists():
        update('storage')
    ready = RUN / 'setup-ready'
    ready.unlink(missing_ok=True)
    with (RUN / 'setup-launch.log').open('ab') as log:
        child = subprocess.Popen(['sh', str(APP / 'mux_launch.sh')],
            env={**os.environ, 'TATER_TUBE_SETUP': '1'}, stdin=subprocess.DEVNULL,
            stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
    (RUN / 'setup-pid').write_text(str(child.pid) + '\n')
    for _ in range(300):
        if child.poll() is not None:
            raise RuntimeError('Setup display could not start')
        if ready.exists() and ready.read_text().strip() == str(child.pid):
            subprocess.Popen([sys.executable, str(Path(__file__).resolve()), 'guard', str(child.pid)],
                             stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                             stderr=subprocess.DEVNULL, start_new_session=True)
            return
        time.sleep(.1)
    raise RuntimeError('Setup display did not render')


def guard(owner):
    spec = importlib.util.spec_from_file_location('setup_idle', APP / 'playback-power.py')
    idle = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(idle)
    identity = idle.process_identity(owner)
    if identity is None:
        return
    stopped = False
    def stop(*_):
        nonlocal stopped
        stopped = True
    for sig in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):
        signal.signal(sig, stop)
    leases = [idle.IdleLease(Path('/run/muos') / name)
              for name in ('idle_game_inhibit', 'idle_sleep_inhibit')]
    try:
        while not stopped and idle.process_identity(owner) == identity:
            for lease in leases:
                lease.acquire()
            time.sleep(.25)
    finally:
        for lease in leases:
            lease.release()


def main(args):
    operation = args[0] if args else 'start'
    if operation == 'guard' and len(args) == 2:
        guard(int(args[1]))
    elif operation == 'start':
        start()
    elif operation == 'stage' and len(args) == 2:
        update(args[1])
    elif operation == 'failure':
        update('failure')
        start()
    elif operation == 'stop':
        pid = renderer_pid()
        if pid:
            os.killpg(pid, signal.SIGTERM)
        (RUN / 'setup-pid').unlink(missing_ok=True)
    else:
        raise ValueError('Unknown setup display action')
    return 0


if __name__ == '__main__':
    try:
        raise SystemExit(main(sys.argv[1:]))
    except (OSError, ValueError, RuntimeError) as error:
        print('Tater setup display: ' + str(error), file=sys.stderr)
        raise SystemExit(1)
