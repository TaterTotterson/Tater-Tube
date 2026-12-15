#!/usr/bin/python3
"""Mount Tater's configured SMB library through the native FUSE interface."""

import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import signal
import stat
import subprocess
import sys
import time
from nas_dns import resolve_host

DATA_ROOTS = tuple(Path('/mnt') / slot / 'MUOS/tater-tube/data' for slot in ('mmc', 'sdcard'))
RUN_ROOT = Path('/run/muos/tater-tube/runtime')


def validate_target(value, roots=DATA_ROOTS):
    path = Path(value)
    if path.is_symlink() or path.resolve() not in [root.resolve() / 'retronas' for root in roots]:
        raise ValueError('Invalid RetroNAS mount point')
    return path.resolve()


def parse_credentials(value, roots=DATA_ROOTS, run_root=RUN_ROOT):
    if value in ('', '-'):
        return 'guest', '', ''
    path = Path(value)
    allowed = [root / 'retronas.credentials' for root in (*roots, run_root)]
    if path.is_symlink() or path.resolve() not in [p.resolve() for p in allowed]:
        raise ValueError('Invalid RetroNAS credentials path')
    if not stat.S_ISREG(path.stat().st_mode):
        raise ValueError('Invalid RetroNAS credentials file')
    fields = {}
    for line in path.read_text().splitlines():
        key, separator, content = line.partition('=')
        if separator and key in ('username', 'password', 'domain'):
            fields[key] = content
    user = fields.get('username', 'guest')
    domain = fields.get('domain', '')
    if '\\' in user:
        domain, user = user.split('\\', 1)
    return user, fields.get('password', ''), domain


def mount_arguments(rclone, target, cache):
    return [rclone, 'mount', 'tater:', str(target), '--config', '/dev/null',
            '--read-only', '--vfs-cache-mode', 'off', '--cache-dir', str(cache),
            '--buffer-size', '4M', '--vfs-read-chunk-size', '8M',
            '--vfs-read-chunk-size-limit', '32M', '--dir-cache-time', '5m',
            '--poll-interval', '0', '--contimeout', '5s', '--timeout', '15s',
            '--file-perms', '0444', '--dir-perms', '0555']


def owned_process(pid, target):
    try:
        args = Path(f'/proc/{pid}/cmdline').read_bytes().split(b'\0')
        return b'mount' in args and str(target).encode() in args and any(b'rclone' in a for a in args)
    except OSError:
        return False


def wake_generation(run_root=Path('/run/muos')):
    # Wi-Fi is stopped during suspend. A still-mounted FUSE directory does not
    # mean its old SMB session survived; replace that session on the next use.
    try:
        return (run_root / 'input_resume').read_text().strip()
    except OSError:
        return ''


def unmount(target, state, state_file):
    if os.path.ismount(target):
        pid = state.get('pid', 0)
        if not owned_process(pid, target):
            raise RuntimeError('Mount point is already in use by another application')
        tool = shutil.which('fusermount3') or shutil.which('umount')
        if not tool:
            raise RuntimeError('NAS unmount utility is missing')
        args = [tool, '-u', str(target)] if Path(tool).name == 'fusermount3' else [tool, str(target)]
        result = subprocess.run(args, capture_output=True, timeout=10)
        if result.returncode:
            raise RuntimeError('RetroNAS is in use; close the game before changing servers')
    pid = state.get('pid', 0)
    if owned_process(pid, target):
        os.kill(pid, signal.SIGTERM)
    state_file.unlink(missing_ok=True)


def main(argv):
    if len(argv) != 6:
        raise ValueError('Usage: retro-mount mount|status|unmount host share mountpoint credentials|-')
    _, action, host, share, target_value, credential_path = argv
    target = validate_target(target_value)
    RUN_ROOT.mkdir(parents=True, exist_ok=True, mode=0o700)
    RUN_ROOT.chmod(0o700)
    state_file = RUN_ROOT / 'retronas-mount.json'
    try:
        state = json.loads(state_file.read_text())
    except (OSError, ValueError):
        state = {}
    if action == 'status':
        print('mounted=' + str(int(os.path.ismount(target))))
        return
    if action in ('umount', 'unmount'):
        unmount(target, state, state_file)
        print('mounted=0')
        return
    if action != 'mount':
        raise ValueError('Unknown RetroNAS action')
    if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9_.-]*', host):
        raise ValueError('Invalid RetroNAS host')
    if not share or any(c in share for c in '/\\\r\n\0') or share in ('.', '..'):
        raise ValueError('Invalid RetroNAS share')
    if not Path('/dev/fuse').exists():
        raise RuntimeError('The FUSE filesystem driver is unavailable')
    rclone = shutil.which('rclone') or str(Path(__file__).resolve().parents[1] / 'bin/rclone')
    if not os.access(rclone, os.X_OK):
        raise RuntimeError('The RetroNAS runtime is missing')
    user, password, domain = parse_credentials(credential_path)
    login = hashlib.sha256((user + '\0' + password + '\0' + domain).encode()).hexdigest()
    desired = {'host': host, 'share': share, 'target': str(target), 'login': login,
               'cache_policy': 'managed-roms-v2', 'wake_generation': wake_generation()}
    if os.path.ismount(target):
        if all(state.get(k) == v for k, v in desired.items()) and owned_process(state.get('pid', 0), target):
            print('mounted=1')
            return
        unmount(target, state, state_file)
    target.mkdir(parents=True, exist_ok=True)
    # rclone expects an obscured password. Read it over stdin so credentials do
    # not appear in the process command line or application logs.
    obscured = subprocess.run([rclone, 'obscure', '-'], input=(password + '\n').encode(),
                              capture_output=True, check=True, timeout=10).stdout.decode().strip()
    connection_host = resolve_host(host)
    env = {**os.environ, 'RCLONE_CONFIG_TATER_TYPE': 'smb',
           'RCLONE_CONFIG_TATER_HOST': connection_host, 'RCLONE_CONFIG_TATER_USER': user,
           'RCLONE_CONFIG_TATER_PASS': obscured, 'RCLONE_CONFIG_TATER_DOMAIN': domain}
    probe = subprocess.run([rclone, 'lsf', 'tater:' + share, '--config', '/dev/null',
                            '--max-depth', '1', '--contimeout', '5s', '--timeout', '10s',
                            '--retries', '1', '--low-level-retries', '1'],
                           env=env, stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, timeout=20)
    if probe.returncode:
        raise RuntimeError('Cannot open the RetroNAS share; check its address, share and login')
    cache = target.parent / 'cache/retronas'
    # No mount is using this old app-owned VFS cache now. ROM copies are managed
    # by Tater, so reclaim the duplicate cache left by earlier app versions.
    if cache.is_dir() and not cache.is_symlink():
        shutil.rmtree(cache)
    cache.mkdir(parents=True, exist_ok=True)
    args = mount_arguments(rclone, target, cache)
    args[2] = 'tater:' + share
    with (RUN_ROOT / 'retronas-mount.log').open('wb') as log:
        child = subprocess.Popen(args, env=env, stdin=subprocess.DEVNULL,
                                 stdout=log, stderr=subprocess.STDOUT, start_new_session=True)
    deadline = time.monotonic() + 10
    while time.monotonic() < deadline:
        if child.poll() is not None:
            raise RuntimeError('RetroNAS mount failed; see the NAS runtime log')
        if os.path.ismount(target):
            state_file.write_text(json.dumps({**desired, 'pid': child.pid}))
            state_file.chmod(0o600)
            print('mounted=1')
            return
        time.sleep(0.1)
    child.terminate()
    raise RuntimeError('RetroNAS mount timed out')


if __name__ == '__main__':
    try:
        main(sys.argv)
    except (OSError, ValueError, RuntimeError, subprocess.SubprocessError) as error:
        print(str(error), file=sys.stderr)
        sys.exit(1)
