#!/usr/bin/env python3
"""Exercise real update extraction and crash recovery in isolated directories."""
import copy
import hashlib
import importlib.util
import io
import json
from pathlib import Path
import shutil
import stat
import struct
import tempfile
import unittest
from unittest.mock import patch
import uuid
import zipfile

ROOT = Path(__file__).resolve().parents[1]
SPEC = importlib.util.spec_from_file_location('ota_update', ROOT / 'packaging/muos/ota-update.py')
OTA = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(OTA)


class Service:
    def __init__(self, healthy=True):
        self.result, self.starts, self.stops, self.failure = healthy, 0, 0, False
    def stop(self): self.stops += 1
    def start(self): self.starts += 1
    def start_screen(self, _): pass
    def stop_screen(self): pass
    def healthy(self): return self.result
    def show_failure(self): self.failure = True


class MuosOtaTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.app = self.root / 'system/apps/Tater Tube'
        self.data, self.state, self.run = (self.root / p for p in ('data', 'state', 'run'))
        for path in (self.app, self.data, self.state, self.run): path.mkdir(parents=True)
        self.release = {'schema_version': 1, 'target': OTA.TARGET, 'firmware': OTA.FIRMWARE,
                        'firmware_build': OTA.BUILD, 'revision': 2, 'app_version': '1.9.7'}
        (self.app / 'build-info.json').write_text(json.dumps({'ota': {**self.release, 'revision': 1}}))
        (self.app / 'old-code').write_text('old working app')
        for name, value in (('config.json', 'private user settings'), ('ports/game/user/save.sav', 'saved game'),
                            ('rom-cache/files/example.nes', 'cached ROM'), ('wifi-setup-complete', 'done')):
            path = self.data / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text(value)
        self.user_files = {str(p.relative_to(self.data)): p.read_bytes() for p in self.data.rglob('*') if p.is_file()}
        self.sync = patch.object(OTA.os, 'sync')
        self.sync.start()
        self.addCleanup(self.sync.stop)

    def package(self, changes=None, extra=None, bad_file_hash=False):
        header = bytearray(64)
        header[:6] = b'\x7fELF\x02\x01'
        struct.pack_into('<H', header, 18, 183)
        files = {name: b'app file' for name in ('mux_launch.sh', 'tater-session.py', 'tater-frontend.sh',
            'ota-update.py', 'ota-recover.py', 'usr/share/240mp/Main.qml', 'usr/share/240mp/views/Setup.qml', 'player/bin/mpv.bin')}
        files['usr/bin/240mp'] = bytes(header)
        files['build-info.json'] = json.dumps({'ota': self.release}).encode()
        files.update(changes or {})
        sums = ''.join(f'{hashlib.sha256(value).hexdigest()}  {name}\n' for name, value in files.items())
        if bad_file_hash: sums = '0' * 64 + sums[64:]
        files['SHA256SUMS'] = sums.encode()
        output = self.root / ('package-' + uuid.uuid4().hex + '.muxapp')
        with zipfile.ZipFile(output, 'w', compression=zipfile.ZIP_DEFLATED) as archive:
            for name, value in files.items():
                info = zipfile.ZipInfo('Tater Tube/' + name)
                info.external_attr = (stat.S_IFREG | (0o755 if name.endswith('.py') or name == 'usr/bin/240mp' else 0o644)) << 16
                archive.writestr(info, value)
            if extra: archive.writestr(*extra)
        manifest = {**self.release, 'archive_url': 'https://example.org/app.muxapp',
                    'archive_bytes': output.stat().st_size,
                    'archive_sha256': hashlib.sha256(output.read_bytes()).hexdigest(),
                    'unpacked_bytes': sum(len(value) for value in files.values())}
        return output, manifest

    def updater(self, service=None):
        return OTA.Update(self.app, self.data, self.state, self.run, service or Service())

    def assert_user_files_unchanged(self):
        for name, value in self.user_files.items(): self.assertEqual((self.data / name).read_bytes(), value)

    def test_complete_update_keeps_previous_application_and_all_user_data(self):
        package, manifest = self.package()
        service = Service()
        update = self.updater(service)
        update.run_update(manifest, package)
        self.assertEqual(json.loads((self.app / 'build-info.json').read_text())['ota']['revision'], 2)
        self.assertEqual((update.backup / 'old-code').read_text(), 'old working app')
        self.assertFalse((self.state / 'pending.json').exists())
        self.assertEqual(json.loads((self.run / 'update-state.json').read_text())['status'], 'installed')
        self.assertEqual((service.stops, service.starts), (1, 1))
        self.assert_user_files_unchanged()

    def test_failed_start_restores_previous_application(self):
        package, manifest = self.package()
        service = Service(healthy=False)
        with self.assertRaisesRegex(RuntimeError, 'previous version restored'):
            self.updater(service).run_update(manifest, package)
        self.assertTrue((self.app / 'old-code').exists())
        self.assertEqual(json.loads((self.app / 'build-info.json').read_text())['ota']['revision'], 1)
        self.assertEqual((service.stops, service.starts), (2, 2))
        self.assertTrue(service.failure)
        self.assertFalse((self.state / 'pending.json').exists())
        self.assert_user_files_unchanged()

    def test_outer_and_inner_checksums_are_required_before_stopping_app(self):
        for corrupt_inner in (False, True):
            with self.subTest(inner=corrupt_inner):
                package, manifest = self.package(bad_file_hash=corrupt_inner)
                if not corrupt_inner: manifest['archive_sha256'] = '0' * 64
                service = Service()
                with self.assertRaisesRegex(ValueError, 'checksum'):
                    self.updater(service).run_update(manifest, package)
                self.assertEqual(service.stops, 0)
                self.assertTrue((self.app / 'old-code').exists())
        self.assert_user_files_unchanged()

    def test_rejects_wrong_device_insecure_urls_and_downgrades(self):
        package, original = self.package()
        for key, value in (('target', 'raspberry-pi'), ('firmware_build', 'other'),
                           ('archive_url', 'http://example.org/app'), ('revision', 1),
                           ('archive_bytes', 0), ('revision', 1.5)):
            with self.subTest(key=key, value=value), self.assertRaises(ValueError):
                self.updater().run_update({**original, key: value}, package)
        for url in ('http://example.org/a', 'https://name:password@example.org/a', 'file:///tmp/app'):
            with self.assertRaises(ValueError): OTA.https_url(url)
        self.assertTrue((self.app / 'old-code').exists())

    def test_archive_cannot_write_outside_app_or_install_links(self):
        link = zipfile.ZipInfo('Tater Tube/a-link')
        link.external_attr = (stat.S_IFLNK | 0o777) << 16
        for extra in (('Tater Tube/../../outside', b'bad'), (link, b'/etc/passwd')):
            package, manifest = self.package(extra=extra)
            service = Service()
            with self.assertRaises(ValueError): self.updater(service).run_update(manifest, package)
            self.assertEqual(service.stops, 0)
            self.assertFalse((self.root / 'outside').exists())
        self.assert_user_files_unchanged()

    def test_insufficient_system_space_never_stops_current_app(self):
        package, manifest = self.package()
        service = Service()
        with patch.object(OTA.shutil, 'disk_usage', return_value=shutil._ntuple_diskusage(100, 100, 0)):
            with self.assertRaisesRegex(RuntimeError, 'system space'):
                self.updater(service).run_update(manifest, package)
        self.assertEqual(service.stops, 0)
        self.assertTrue((self.app / 'old-code').exists())

    def test_download_checks_bytes_and_hash_and_cleans_partial_on_failure(self):
        package, manifest = self.package()
        for damaged in (False, True):
            with self.subTest(damaged=damaged):
                # Fresh fixture per attempted upgrade.
                if not (self.app / 'old-code').exists():
                    backup = next(self.app.parent.glob('.tater-previous-*'))
                    shutil.rmtree(self.app)
                    backup.rename(self.app)
                data = package.read_bytes()
                if damaged: data = data[:-1] + bytes([data[-1] ^ 1])
                stream = io.BytesIO(data)
                stream.headers = {'Content-Length': str(len(data))}
                update = self.updater()
                with patch.object(OTA, 'open_url', return_value=stream):
                    if damaged:
                        with self.assertRaisesRegex(ValueError, 'checksum'): update.run_update(manifest)
                    else: update.run_update(manifest)
                self.assertFalse(update.work.exists())

    def test_power_loss_at_each_rename_boundary_rolls_back(self):
        for phase in (0, 1, 2):
            with self.subTest(phase=phase):
                update = self.updater()
                update.stage.mkdir()
                (update.stage / 'new-code').write_text('new')
                OTA.recovery.atomic_json(self.state / 'pending.json', {'schema_version': 1,
                    'stage': update.stage.name, 'backup': update.backup.name, 'failed': update.failed.name})
                if phase >= 1: self.app.rename(update.backup)
                if phase >= 2: update.stage.rename(self.app)
                OTA.recovery.recover(self.app, self.state)
                self.assertTrue((self.app / 'old-code').exists())
                self.assertFalse((self.app / 'new-code').exists())
                self.assertFalse(update.stage.exists())
                self.assertFalse((self.state / 'pending.json').exists())
                self.assert_user_files_unchanged()

    def test_recovery_journal_cannot_authorize_deleting_user_files(self):
        OTA.recovery.atomic_json(self.state / 'pending.json', {'schema_version': 1,
            'stage': '../data', 'backup': '.tater-previous-' + 'a' * 32, 'failed': '.tater-failed-' + 'a' * 32})
        with self.assertRaises(ValueError): OTA.recovery.recover(self.app, self.state)
        self.assert_user_files_unchanged()

    def test_release_builder_rejects_bad_package_and_generates_pinned_manifest(self):
        spec = importlib.util.spec_from_file_location('builder', ROOT / 'packaging/muos/build-ota.py')
        builder = importlib.util.module_from_spec(spec); spec.loader.exec_module(builder)
        package, _ = self.package()
        output = self.root / 'release'
        manifest = builder.build(package, output, 'Owner/Repository')
        self.assertEqual(manifest['release_tag'], 'rg40xxh-v1.9.7-r2')
        self.assertTrue(manifest['archive_url'].endswith('Tater-Tube-1.9.7-r2-rg40xxh-muos2606-ota.muxapp'))
        self.assertEqual(json.loads((output / 'rg40xxh-update-manifest.json').read_text()), manifest)
        self.assertEqual(manifest['archive_sha256'], hashlib.sha256(package.read_bytes()).hexdigest())
        sources = self.root / 'source.tar.gz'; sources.write_bytes(b'corresponding source archive')
        with_sources = builder.build(package, self.root / 'with-sources', 'Owner/Repository', source_archive=sources)
        self.assertEqual(with_sources['source_archive_sha256'], hashlib.sha256(sources.read_bytes()).hexdigest())
        self.assertEqual(with_sources['source_archive_bytes'], sources.stat().st_size)
        tagged = builder.build(package, self.root / 'tagged-release', 'Owner/Repository', release_tag='v1.9.7')
        self.assertEqual(tagged['release_tag'], 'v1.9.7')
        self.assertIn('/releases/download/v1.9.7/', tagged['archive_url'])
        with self.assertRaisesRegex(ValueError, 'application version'):
            builder.build(package, self.root / 'wrong-version', 'Owner/Repository', release_tag='v1.9.8')
        broken, _ = self.package(bad_file_hash=True)
        with self.assertRaisesRegex(ValueError, 'checksum'):
            builder.build(broken, self.root / 'bad-release', 'Owner/Repository')
        self.assertFalse((self.root / 'bad-release').exists())

    def test_native_runtime_reuse_is_pinned_and_keeps_executable_permissions(self):
        spec = importlib.util.spec_from_file_location('runtime', ROOT / 'packaging/muos/prepare-ota-runtimes.py')
        runtime = importlib.util.module_from_spec(spec); spec.loader.exec_module(runtime)
        package, manifest = self.package({'build-info.json': json.dumps({'ota': self.release,
            'module_runtimes': {'runtimes': 'fixture'}}).encode(),
            'usr/share/240mp/vendor/handheld/bin/yt-dlp': b'legacy',
            'usr/share/240mp/vendor/moonlight-sdl/bin/moonlight': b'runtime',
            'usr/share/240mp/vendor/ports/engine.py': b'engine'})
        output = self.root / 'reuse'
        output.mkdir(); (output / 'previous-cache').write_text('keep when another model is rejected')
        with self.assertRaisesRegex(ValueError, 'different device'):
            runtime.prepare(package, manifest['archive_sha256'], output, target='tui-brick-muos2606-aarch64')
        self.assertEqual((output / 'previous-cache').read_text(), 'keep when another model is rejected')
        runtime.prepare(package, manifest['archive_sha256'], output)
        self.assertFalse((output / 'features/handheld').exists())
        self.assertEqual((output / 'features/moonlight-sdl/bin/moonlight').read_bytes(), b'runtime')
        self.assertTrue((output / 'features/ports/engine.py').stat().st_mode & 0o111)
        self.assertIn('ports/engine.py', (output / 'features/SHA256SUMS').read_text())
        with self.assertRaisesRegex(ValueError, 'checksum'):
            runtime.prepare(package, '0' * 64, self.root / 'bad-reuse')

    def test_wrong_architecture_and_mismatched_release_never_stop_current_app(self):
        for changes in ({'usr/bin/240mp': b'not ARM64'},
                        {'build-info.json': json.dumps({'ota': {**self.release, 'revision': 99}}).encode()}):
            package, manifest = self.package(changes)
            service = Service()
            with self.assertRaises(ValueError): self.updater(service).run_update(manifest, package)
            self.assertEqual(service.stops, 0)
            self.assertTrue((self.app / 'old-code').exists())

    def test_interrupted_extraction_cleans_only_orphan_code_staging(self):
        update = self.updater()
        update.stage.mkdir(); (update.stage / 'half-extracted').write_text('partial code')
        update.backup.mkdir(); (update.backup / 'old-backup').write_text('keep')
        OTA.recovery.recover(self.app, self.state)
        self.assertFalse(update.stage.exists())
        self.assertTrue((update.backup / 'old-backup').exists())
        self.assertTrue((self.app / 'old-code').exists())
        self.assert_user_files_unchanged()

    def test_abandoned_downloads_are_cleaned_before_retrying(self):
        update = self.updater()
        update.work.mkdir(parents=True)
        (update.work / 'application.muxapp').write_text('partial download')
        unrelated = self.data / 'updates/keep-this'
        unrelated.mkdir(); (unrelated / 'note').write_text('keep')
        OTA.clean_downloads(self.data)
        self.assertFalse(update.work.exists())
        self.assertEqual((unrelated / 'note').read_text(), 'keep')
        self.assert_user_files_unchanged()

    def test_stop_failure_does_not_skip_directory_recovery(self):
        class BrokenStop(Service):
            def stop(self):
                self.stops += 1
                raise RuntimeError('frontend wrapper failed')
        package, manifest = self.package()
        service = BrokenStop()
        with self.assertRaisesRegex(RuntimeError, 'frontend wrapper'):
            self.updater(service).run_update(manifest, package)
        self.assertTrue((self.app / 'old-code').exists())
        self.assertFalse((self.state / 'pending.json').exists())
        self.assertEqual(service.starts, 1)
        self.assert_user_files_unchanged()

    def test_restart_after_resuming_recovery_uses_normal_app_without_changing_preferences(self):
        (self.run / 'start-mode').write_text('recovery\n')
        service = OTA.NativeService(self.app, self.run)
        with patch.dict(OTA.os.environ, {'FORCE_RECOVERY': '1', 'TATER_TUBE_RECOVERY': '1',
                                        'TATER_TUBE_START_RECOVERY': '1'}), patch.object(OTA.subprocess, 'Popen') as start:
            service.start()
        self.assertEqual((self.run / 'start-mode').read_text(), 'normal\n')
        env = start.call_args.kwargs['env']
        self.assertNotIn('FORCE_RECOVERY', env)
        self.assertNotIn('TATER_TUBE_RECOVERY', env)
        self.assertEqual(env['TATER_TUBE_START_RECOVERY'], '0')
        self.assert_user_files_unchanged()


if __name__ == '__main__': unittest.main()
