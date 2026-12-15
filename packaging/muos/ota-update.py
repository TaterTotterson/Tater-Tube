#!/usr/bin/python3
"""Verified device-specific app updates. Never writes firmware or user data."""
import argparse
import fcntl
import hashlib
import importlib.util
import json
import os
from pathlib import Path, PurePosixPath
import platform
import re
import shutil
import signal
import ssl
import stat
import struct
import subprocess
import sys
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
import uuid
import zipfile

SPEC = importlib.util.spec_from_file_location('ota_recovery', Path(__file__).with_name('ota-recover.py'))
recovery = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(recovery)
PROFILE_PATH = Path(__file__).with_name('device-profile.json')
PROFILE = json.loads(PROFILE_PATH.read_text()) if PROFILE_PATH.exists() else {
    'id': 'rg40xxh', 'board': 'rg40xx-h', 'target': 'rg40xxh-muos2606-aarch64',
    'firmware': '2606.0_ANDROMEDA', 'firmware_build': 'db2a3bd0',
    'manifest_url': 'https://github.com/TaterTotterson/Tater-Tube-Retro/releases/download/rg40xxh-stable/rg40xxh-update-manifest.json'}
TARGET, FIRMWARE, BUILD, FEED = (PROFILE[key] for key in ('target', 'firmware', 'firmware_build', 'manifest_url'))
MiB = 1024 * 1024


def https_url(value):
    url = urllib.parse.urlsplit(value)
    if url.scheme != 'https' or not url.hostname or url.username or url.password or url.fragment:
        raise ValueError('Update downloads require an HTTPS URL')
    return value


class SecureRedirect(urllib.request.HTTPRedirectHandler):
    def redirect_request(self, request, fp, code, message, headers, url):
        return super().redirect_request(request, fp, code, message, headers, https_url(url))


def open_url(url):
    opener = urllib.request.build_opener(SecureRedirect(),
                                        urllib.request.HTTPSHandler(context=ssl.create_default_context()))
    return opener.open(urllib.request.Request(https_url(url), headers={'User-Agent': 'Tater-Tube-RG40XXH-OTA/1'}), timeout=30)


def version(value):
    if not re.fullmatch(r'\d+\.\d+\.\d+', value):
        raise ValueError('Invalid application version')
    return tuple(map(int, value.split('.')))


def validate_manifest(value, identity=None):
    identity = identity or PROFILE
    if type(value.get('schema_version')) is not int or value['schema_version'] != 1 or value.get('target') != identity['target']:
        raise ValueError('This update is not for this handheld')
    if value.get('firmware') != identity['firmware'] or value.get('firmware_build') != identity['firmware_build']:
        raise ValueError('This update requires the matching muOS 2606.0 base')
    version(value.get('app_version', ''))
    if type(value.get('revision')) is not int or not 1 <= value['revision'] <= 2147483647:
        raise ValueError('Invalid handheld update revision')
    https_url(value.get('archive_url', ''))
    if not re.fullmatch(r'[a-f0-9]{64}', value.get('archive_sha256', '')):
        raise ValueError('Update has no valid checksum')
    for key, limit in (('archive_bytes', 2 * 1024 * MiB), ('unpacked_bytes', 4 * 1024 * MiB)):
        if type(value.get(key)) is not int or not 1 <= value[key] <= limit:
            raise ValueError('Invalid update package size')
    return value


def read_manifest(url):
    with open_url(url) as stream:
        raw = stream.read(65537)
    if len(raw) > 65536:
        raise ValueError('Update manifest is too large')
    return validate_manifest(json.loads(raw))


def clean_downloads(data):
    """Called under the update lock; remove only this app's abandoned work dirs."""
    root = Path(data) / 'updates'
    if root.is_dir() and not root.is_symlink():
        for path in root.iterdir():
            if re.fullmatch(r'[a-f0-9]{32}', path.name) and path.is_dir() and not path.is_symlink():
                shutil.rmtree(path)


def package_files(archive):
    """Validate the entire archive table before creating any installed file."""
    files, size = {}, 0
    for item in archive.infolist():
        name = PurePosixPath(item.filename)
        if (name.is_absolute() or '..' in name.parts or '\\' in item.filename
                or not name.parts or name.parts[0] != 'Tater Tube'):
            raise ValueError('Unsafe update archive path')
        mode = item.external_attr >> 16
        if stat.S_IFMT(mode) not in (0, stat.S_IFREG, stat.S_IFDIR):
            raise ValueError('Update archive contains a link or special file')
        if item.is_dir():
            continue
        relative = str(PurePosixPath(*name.parts[1:]))
        if relative in files or relative == '.' or len(files) >= 50000:
            raise ValueError('Invalid or duplicate update archive path')
        files[relative] = item
        size += item.file_size
    required = {'SHA256SUMS', 'build-info.json', 'mux_launch.sh', 'tater-session.py',
                'tater-frontend.sh', 'ota-update.py', 'ota-recover.py', 'usr/bin/240mp',
                'usr/share/240mp/Main.qml', 'usr/share/240mp/views/Setup.qml', 'player/bin/mpv.bin'}
    if not required <= files.keys() or size > 4 * 1024 * MiB:
        raise ValueError('Incomplete handheld application package')
    if files['SHA256SUMS'].file_size > 4 * MiB or files['build-info.json'].file_size > MiB:
        raise ValueError('Update metadata is too large')
    checksums = {}
    for row in archive.read(files['SHA256SUMS']).decode().splitlines():
        match = re.fullmatch(r'([a-f0-9]{64})  (.+)', row)
        if not match or match[2] in checksums:
            raise ValueError('Invalid update file checksums')
        checksums[match[2]] = match[1]
    if set(checksums) != set(files) - {'SHA256SUMS'}:
        raise ValueError('Update file checksums do not cover the whole application')
    return files, checksums, size


def verify_release_metadata(archive, files, manifest):
    info = json.loads(archive.read(files['build-info.json']))
    release = info.get('ota', {})
    for key in ('schema_version', 'target', 'firmware', 'firmware_build', 'revision', 'app_version'):
        if release.get(key) != manifest.get(key):
            raise ValueError('Package does not match the selected update')
    with archive.open(files['usr/bin/240mp']) as binary:
        header = binary.read(64)
    if len(header) < 64 or header[:6] != b'\x7fELF\x02\x01' or struct.unpack_from('<H', header, 18)[0] != 183:
        raise ValueError('Package does not contain an ARM64 application')
    return info


class NativeService:
    def __init__(self, app, run):
        self.app, self.run = Path(app), Path(run)
        self.screen = None

    def stop(self):
        try:
            subprocess.run(['/bin/sh', '-c', '. /opt/muos/script/var/service.sh; FRONTEND stop'],
                           timeout=20, stdout=subprocess.DEVNULL)
        except subprocess.TimeoutExpired:
            pass
        # A broken new launcher may already have lost its frontend wrapper.
        # Stop only Tater's exact app/session processes and their session groups.
        targets = {str(self.app / name).encode() for name in
                   ('usr/bin/240mp', 'tater-session.py', 'tater-frontend.sh')}
        sessions = set()
        for entry in Path('/proc').glob('[0-9]*'):
            try:
                if targets.intersection((entry / 'cmdline').read_bytes().split(b'\0')):
                    sessions.add(int((entry / 'stat').read_text().rsplit(')', 1)[1].split()[3]))
            except (OSError, ValueError, IndexError):
                pass
        for sig in (signal.SIGTERM, signal.SIGKILL):
            groups = set()
            for entry in Path('/proc').glob('[0-9]*/stat'):
                try:
                    values = entry.read_text().rsplit(')', 1)[1].split()
                    if int(values[3]) in sessions: groups.add(int(values[2]))
                except (OSError, ValueError, IndexError):
                    pass
            for group in groups:
                try: os.killpg(group, sig)
                except ProcessLookupError: pass
            if groups and sig == signal.SIGTERM: time.sleep(.5)
        (self.run / 'ui-ready').unlink(missing_ok=True)

    def start(self):
        # Updating from Tater after "Restart Tater" in recovery should restart
        # the normal app. This run-only flag does not change the next-boot preference.
        mode = self.run / 'start-mode'
        if mode.exists() and mode.read_text().strip() == 'recovery':
            mode.write_text('normal\n')
        env = dict(os.environ)
        for key in ('FORCE_RECOVERY', 'TATER_TUBE_RECOVERY', 'TATER_TUBE_SETUP'):
            env.pop(key, None)
        env['TATER_TUBE_START_RECOVERY'] = '0'
        with (self.run / 'update-launch.log').open('ab') as log:
            subprocess.Popen(['/usr/bin/tater-muos-start', 'launch'], stdin=subprocess.DEVNULL,
                             stdout=log, stderr=log, start_new_session=True, env=env)

    def start_screen(self, old_app):
        ready = self.run / 'setup-ready'
        ready.unlink(missing_ok=True)
        env = {**os.environ, 'TATER_TUBE_SETUP': '1',
               'TATER_TUBE_SETUP_STATE': str(self.run / 'update-state.json')}
        with (self.run / 'update-screen.log').open('ab') as log:
            self.screen = subprocess.Popen(['/bin/sh', str(old_app / 'mux_launch.sh')], env=env,
                                           stdin=subprocess.DEVNULL, stdout=log, stderr=log,
                                           start_new_session=True)
        deadline = time.monotonic() + 15
        while time.monotonic() < deadline:
            if self.screen.poll() is not None:
                raise RuntimeError('Could not start the update progress screen')
            if ready.exists() and ready.read_text().strip() == str(self.screen.pid):
                return
            time.sleep(.1)
        raise RuntimeError('Update progress screen did not render')

    def stop_screen(self):
        if self.screen and self.screen.poll() is None:
            os.killpg(self.screen.pid, signal.SIGTERM)
            try:
                self.screen.wait(timeout=2)
            except subprocess.TimeoutExpired:
                os.killpg(self.screen.pid, signal.SIGKILL)
                self.screen.wait(timeout=2)
        self.screen = None

    def healthy(self):
        deadline, began, identity = time.monotonic() + 45, None, None
        while time.monotonic() < deadline:
            current = None
            try:
                pid = int((self.run / 'ui-ready').read_text())
                proc = Path('/proc') / str(pid)
                args = (proc / 'cmdline').read_bytes().split(b'\0')
                env = (proc / 'environ').read_bytes().split(b'\0')
                if (str(self.app / 'usr/bin/240mp').encode() in args
                        and b'TATER_TUBE_RECOVERY=1' not in env and b'TATER_TUBE_SETUP=1' not in env):
                    current = (pid, (proc / 'stat').read_text().rsplit(')', 1)[1].split()[19])
            except (OSError, ValueError, IndexError):
                pass
            if current and current == identity:
                if time.monotonic() - began >= 8:
                    return True
            else:
                identity, began = current, time.monotonic()
            time.sleep(.2)
        return False

    def show_failure(self):
        try:
            self.start_screen(self.app)
            time.sleep(3)
        except (OSError, RuntimeError):
            pass
        finally:
            self.stop_screen()


class Update:
    def __init__(self, app, data, state, run, service=None):
        self.app, self.data, self.state, self.run = map(Path, (app, data, state, run))
        self.service = service or NativeService(self.app, self.run)
        self.identifier = uuid.uuid4().hex
        self.stage = self.app.parent / ('.tater-stage-' + self.identifier)
        self.backup = self.app.parent / ('.tater-previous-' + self.identifier)
        self.failed = self.app.parent / ('.tater-failed-' + self.identifier)
        self.work = self.data / 'updates' / self.identifier
        self.stopped = False
        self.cancelled = False

    def progress(self, phase, message, percent=0, detail='', received=0, total=0, status='running'):
        recovery.atomic_json(self.run / 'update-state.json', {
            'session': self.identifier, 'pid': os.getpid(), 'status': status, 'phase': phase,
            'title': 'TATER UPDATE', 'message': message, 'detail': detail, 'percent': percent,
            'received': received, 'total': total, 'complete': status == 'installed', 'failed': status == 'error'})

    def check_cancelled(self):
        if self.cancelled:
            raise RuntimeError('Update was interrupted')

    def download(self, manifest):
        if shutil.disk_usage(self.data).free < manifest['archive_bytes'] + 512 * MiB:
            raise RuntimeError('Not enough SD card space to download the update')
        self.work.mkdir(parents=True, exist_ok=False)
        output = self.work / 'application.muxapp'
        done, digest = 0, hashlib.sha256()
        last_report = 0
        with open_url(manifest['archive_url']) as stream, output.open('xb') as file:
            length = stream.headers.get('Content-Length')
            if length is not None and int(length) != manifest['archive_bytes']:
                raise ValueError('Update download size does not match its manifest')
            while True:
                self.check_cancelled()
                block = stream.read(256 * 1024)
                if not block:
                    break
                done += len(block)
                if done > manifest['archive_bytes']:
                    raise ValueError('Update download exceeded its declared size')
                if shutil.disk_usage(self.data).free < 256 * MiB:
                    raise RuntimeError('Download stopped to protect free SD card space')
                file.write(block)
                digest.update(block)
                now = time.monotonic()
                if now - last_report >= .3:
                    last_report = now
                    self.progress('download', 'DOWNLOADING UPDATE', int(done * 55 / manifest['archive_bytes']),
                                  f'{done / MiB:.1f} / {manifest["archive_bytes"] / MiB:.1f} MB', done, manifest['archive_bytes'])
            file.flush()
            os.fsync(file.fileno())
        if done != manifest['archive_bytes'] or digest.hexdigest() != manifest['archive_sha256']:
            raise ValueError('Update download failed checksum verification')
        return output

    def extract(self, package, manifest):
        self.progress('verify', 'VERIFYING UPDATE', 55)
        with zipfile.ZipFile(package) as archive:
            files, checksums, size = package_files(archive)
            if size != manifest['unpacked_bytes']:
                raise ValueError('Update unpacked size does not match its manifest')
            verify_release_metadata(archive, files, manifest)
            if shutil.disk_usage(self.app.parent).free < size + 128 * MiB:
                raise RuntimeError('Not enough system space to install this update')
            self.stage.mkdir(mode=0o755)
            done, last_report = 0, 0
            for name, item in files.items():
                self.check_cancelled()
                destination = self.stage / name
                destination.parent.mkdir(parents=True, exist_ok=True)
                digest = hashlib.sha256()
                with archive.open(item) as source, destination.open('xb') as output:
                    while True:
                        self.check_cancelled()
                        block = source.read(256 * 1024)
                        if not block:
                            break
                        if shutil.disk_usage(self.app.parent).free < 64 * MiB:
                            raise RuntimeError('Installation stopped to protect system free space')
                        output.write(block)
                        digest.update(block)
                        done += len(block)
                if name != 'SHA256SUMS' and digest.hexdigest() != checksums[name]:
                    raise ValueError('Update file failed checksum verification: ' + name)
                destination.chmod(0o755 if (item.external_attr >> 16) & 0o111 else 0o644)
                now = time.monotonic()
                if now - last_report >= .3:
                    last_report = now
                    self.progress('extract', 'PREPARING UPDATE', 55 + int(done * 30 / size),
                                  'Checking application files')
        # All directory renames below stay on the app filesystem.
        os.sync()

    def install(self, manifest, package):
        self.extract(package, manifest)
        previous = {}
        try:
            previous = json.loads((self.state / 'last-result.json').read_text())
        except (OSError, ValueError):
            pass
        journal = {'schema_version': 1, 'stage': self.stage.name,
                   'backup': self.backup.name, 'failed': self.failed.name}
        recovery.atomic_json(self.state / 'pending.json', journal)
        self.progress('install', 'INSTALLING UPDATE', 87, 'Keep the handheld powered on')
        self.stopped = True
        self.service.stop()
        self.app.rename(self.backup)
        recovery.sync_directory(self.app.parent)
        self.service.start_screen(self.backup)
        self.app.parent.mkdir(exist_ok=True)
        self.stage.rename(self.app)
        recovery.sync_directory(self.app.parent)
        self.progress('restart', 'STARTING UPDATED TATER', 93, 'Checking the new version')
        self.service.stop_screen()
        self.service.start()
        if not self.service.healthy():
            raise RuntimeError('The new application did not start; previous version restored')
        # Commit only after the rendered normal UI has stayed alive for eight seconds.
        recovery.atomic_json(self.state / 'last-result.json', {
            'status': 'installed', 'app_version': manifest['app_version'],
            'revision': manifest['revision'], 'backup': self.backup.name,
            'message': 'UPDATE COMPLETE.'})
        (self.state / 'pending.json').unlink()
        recovery.sync_directory(self.state)
        self.stopped = False
        self.progress('complete', 'UPDATE COMPLETE', 100, status='installed')
        old_backup = previous.get('backup')
        if old_backup and old_backup != self.backup.name:
            try:
                path = recovery.sibling(self.app, old_backup, 'previous')
                if path.is_dir():
                    shutil.rmtree(path)
            except (OSError, ValueError):
                pass  # A cleanup failure cannot undo a healthy committed update.

    def run_update(self, manifest, package=None):
        validate_manifest(manifest)
        current = json.loads((self.app / 'build-info.json').read_text()).get('ota', {})
        current_version = current.get('app_version', '0.0.0')
        if (version(manifest['app_version']), manifest['revision']) <= (version(current_version), current.get('revision', 0)):
            raise ValueError('This update is not newer than the installed application')
        try:
            if package is None:
                package = self.download(manifest)
            else:
                package = Path(package)
                digest = hashlib.sha256()
                with package.open('rb') as stream:
                    for block in iter(lambda: stream.read(MiB), b''):
                        digest.update(block)
                if package.stat().st_size != manifest['archive_bytes'] or digest.hexdigest() != manifest['archive_sha256']:
                    raise ValueError('Update package failed checksum verification')
            self.install(manifest, package)
        except Exception as error:
            try:
                self.service.stop_screen()
                if self.stopped:
                    self.service.stop()
            except (OSError, RuntimeError, subprocess.SubprocessError):
                pass  # Recovery of the installed directory must still run.
            restored = recovery.recover(self.app, self.state)
            self.progress('error', 'UPDATE FAILED', detail=(str(error) + ('. PREVIOUS VERSION RESTORED.' if restored else ''))[:300], status='error')
            if self.stopped:
                self.service.show_failure()
                self.service.start()
            raise
        finally:
            for path in (self.stage, self.work):
                if path.is_dir():
                    shutil.rmtree(path)


def check_device():
    if (platform.machine() != 'aarch64'
            or Path('/opt/muos/device/config/board/name').read_text().strip() != PROFILE['board']
            or Path('/opt/muos/config/system/version').read_text().strip() != FIRMWARE
            or Path('/opt/muos/config/system/build').read_text().strip() != BUILD):
        raise RuntimeError('This updater requires the matching handheld and muOS firmware base')
    percent_path = Path('/opt/muos/device/config/battery/capacity').read_text().strip()
    charger_path = Path('/opt/muos/device/config/battery/charger').read_text().strip()
    percent = int(Path(percent_path).read_text())
    if Path(charger_path).read_text().strip() != '1' and not 25 <= percent <= 100:
        raise RuntimeError('Charge the battery to 25% or connect power before updating')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--manifest', default=FEED)
    parser.add_argument('--expected-sha256', required=True)
    parser.add_argument('--data-root', type=Path, required=True)
    args = parser.parse_args()
    if args.data_root not in tuple(Path('/mnt') / slot / 'MUOS/tater-tube/data' for slot in ('mmc', 'sdcard')):
        raise ValueError('Invalid update data directory')
    recovery.RUN.mkdir(parents=True, exist_ok=True)
    with (recovery.RUN / 'update.lock').open('a') as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            raise RuntimeError('Another update is already running')
        recovery.recover()
        clean_downloads(args.data_root)
        update = Update(recovery.APP, args.data_root, recovery.STATE, recovery.RUN)
        try:
            check_device()
        except Exception as error:
            update.progress('error', 'UPDATE FAILED', detail=str(error)[:300], status='error')
            raise
        for sig in (signal.SIGTERM, signal.SIGINT, signal.SIGHUP):
            signal.signal(sig, lambda *_: setattr(update, 'cancelled', True))
        stop_awake = threading.Event()
        spec = importlib.util.spec_from_file_location('ota_idle', recovery.APP / 'playback-power.py')
        idle = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(idle)
        leases = [idle.IdleLease(Path('/run/muos') / name) for name in ('idle_game_inhibit', 'idle_sleep_inhibit')]
        def keep_awake():
            while not stop_awake.is_set():
                for lease in leases:
                    lease.acquire()
                stop_awake.wait(.25)
        thread = threading.Thread(target=keep_awake, daemon=True)
        thread.start()
        try:
            update.progress('check', 'CHECKING UPDATE', 0)
            manifest = read_manifest(args.manifest)
            if manifest['archive_sha256'] != args.expected_sha256:
                raise ValueError('The selected update changed. Check for updates again')
            update.run_update(manifest)
        except Exception as error:
            update.progress('error', 'UPDATE FAILED', detail=str(error)[:300], status='error')
            raise
        finally:
            stop_awake.set()
            thread.join(timeout=2)
            for lease in leases:
                lease.release()
    return 0


if __name__ == '__main__':
    try:
        raise SystemExit(main())
    except Exception as error:
        print('Tater update: ' + str(error), file=sys.stderr)
        raise SystemExit(1)
