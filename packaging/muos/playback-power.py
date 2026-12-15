#!/usr/bin/env python3
"""Hold muOS display/sleep PID leases while this app's media player is alive."""

import argparse
import os
from pathlib import Path
import signal
import time


class IdleLease:
    def __init__(self, flag):
        self.flag = Path(flag)
        self.active = False
        self.identity = None

    def acquire(self):
        if self.active:
            try:
                if pid_alive(int(self.flag.read_text().strip())):
                    return
            except (FileNotFoundError, ValueError):
                pass
            self.active = False
            self.identity = None
        for _ in range(2):
            try:
                descriptor = os.open(self.flag, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
                break
            except FileExistsError:
                try:
                    stat = self.flag.stat()
                    pid = int(self.flag.read_text().strip())
                    if pid_alive(pid):
                        self.active = True  # Preserve another active native lease.
                        return
                    if self.flag.stat().st_ino == stat.st_ino:
                        self.flag.unlink()
                except (FileNotFoundError, ValueError):
                    return
        else:
            return
        with os.fdopen(descriptor, 'w') as stream:
            stat = os.fstat(stream.fileno())
            self.identity = (stat.st_dev, stat.st_ino)
            stream.write(str(os.getpid()) + '\n')
        self.active = True

    def release(self):
        if self.identity is not None:
            try:
                stat = self.flag.stat()
                if ((stat.st_dev, stat.st_ino) == self.identity
                        and self.flag.read_text().strip() == str(os.getpid())):
                    self.flag.unlink()
            except FileNotFoundError:
                pass
        self.identity = None
        self.active = False


def pid_alive(pid):
    if pid <= 0:
        return False
    try:
        os.kill(pid, 0)
        return True
    except ProcessLookupError:
        return False
    except PermissionError:
        return True


def process_identity(pid):
    try:
        fields = Path('/proc/%d/stat' % pid).read_text().rsplit(')', 1)[1].split()
        return fields[19] if fields[0] != 'Z' else None
    except (OSError, IndexError):
        return None


def media_active(owner, proc=Path('/proc')):
    try:
        children = (proc / str(owner) / 'task' / str(owner) / 'children').read_text().split()
    except OSError:
        # The handheld's 4.9 kernel omits the optional task/children interface.
        children = []
        for entry in os.scandir(proc):
            if not entry.name.isdigit():
                continue
            try:
                # stat is much smaller than status. Avoid parsing every field
                # of every process four times a second on the handheld CPU.
                fields = (Path(entry.path) / 'stat').read_text().rsplit(')', 1)[1].split()
                if int(fields[1]) == owner:
                    children.append(entry.name)
            except (OSError, IndexError, ValueError):
                pass
    for child in children:
        try:
            args = (proc / child / 'cmdline').read_bytes().split(b'\0')
            if b'--input-ipc-server=/tmp/240mp-mpv.sock' in args:
                return True
        except OSError:
            pass
    return False


def watch(owner, run_dir, interval=1.0):
    identity = process_identity(owner)
    leases = [IdleLease(Path(run_dir) / name) for name in ('idle_game_inhibit', 'idle_sleep_inhibit')]
    try:
        while identity is not None and process_identity(owner) == identity:
            if media_active(owner):
                for lease in leases:
                    lease.acquire()
            else:
                for lease in leases:
                    lease.release()
            time.sleep(interval)
    finally:
        for lease in leases:
            lease.release()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--owner-pid', type=int, required=True)
    parser.add_argument('--run-dir', type=Path, required=True)
    args = parser.parse_args()
    signal.signal(signal.SIGTERM, lambda *_: exit(0))
    watch(args.owner_pid, args.run_dir)


if __name__ == '__main__':
    main()
