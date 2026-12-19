"""Offline tests of the shared Pi and handheld first-play installer."""
import hashlib
import importlib.util
import io
import json
import os
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch, Mock
import zipfile


SOURCE = Path(__file__).resolve().parents[1]
spec = importlib.util.spec_from_file_location('arm_ports', SOURCE / 'scripts/arm64-ports/launcher.py')
ports = importlib.util.module_from_spec(spec)
spec.loader.exec_module(ports)
ENGINES = json.loads(ports.LOCK.read_text())


def sha(data):
    return hashlib.sha256(data).hexdigest()


def fixture(name, data, **extra):
    return dict(name=name, url='https://example.invalid/file', bytes=len(data), sha256=sha(data), **extra)


class Response(io.BytesIO):
    def geturl(self):
        return 'https://example.invalid/file'


class ArmPortsTest(unittest.TestCase):
    def setUp(self):
        folder = tempfile.TemporaryDirectory()
        self.addCleanup(folder.cleanup)
        self.root = Path(folder.name) / 'user folder'
        self.root.mkdir()
        network = patch.object(ports.urllib.request, 'urlopen')
        self.fetch = network.start()
        self.addCleanup(network.stop)
        messages = patch.object(ports, 'report')
        self.report = messages.start()
        self.addCleanup(messages.stop)

    def test_manifests_have_pinned_engine_only_downloads(self):
        definitions = [json.loads(p.read_text()) for p in (SOURCE / 'modules/retro/ports').glob('*.json')]
        managed = {d['id']: d for d in definitions if d.get('distribution') == 'arm64-on-demand'}
        self.assertEqual(set(managed), set(ENGINES))
        for key, engine in ENGINES.items():
            self.assertEqual(managed[key]['romValidation'], 'name')
            self.assertTrue(managed[key]['romRequirements'])
            targets = set()
            for item in engine['files']:
                self.assertRegex(item['url'], r'^https://(raw\.githubusercontent\.com/[^/]+/[^/]+/[0-9a-f]{40}/|'
                                              r'github\.com/[^/]+/[^/]+/releases/download/v[0-9.]+/)')
                self.assertGreater(item['bytes'], 0)
                self.assertRegex(item['sha256'], r'^[a-f0-9]{64}$')
                for name, digest in item.get('members', {item['name']: item['sha256']}).items():
                    self.assertNotIn(name, targets)
                    self.assertNotRegex(name.lower(), r'\.(z64|v64|n64|iso|xiso|smc|sfc|md|gen|mpq|map)$')
                    self.assertRegex(digest, r'^[a-f0-9]{64}$')
                    targets.add(name)
            self.assertIn(engine['executable'], targets)

    def test_verified_executable_is_reused_and_corrupt_updates_are_atomic(self):
        data = b'fixture'
        engine = dict(executable='run', files=[fixture('run', data)])
        self.fetch.return_value = Response(data)
        ports.install(self.root, engine)
        self.report.assert_any_call('DOWNLOAD', len(data), len(data))
        binary = self.root / 'run'
        self.assertTrue(binary.stat().st_mode & 0o111)
        ports.install(self.root, engine)
        self.fetch.assert_called_once()
        engine['files'] = [fixture('run', b'updated')]
        self.fetch.return_value = Response(b'garbage')
        with self.assertRaisesRegex(ports.PortError, 'VERIFICATION'):
            ports.install(self.root, engine)
        self.assertEqual(binary.read_bytes(), data)
        self.assertFalse((self.root / 'run.tater-part').exists())

    def test_zip_installs_only_verified_members(self):
        data = io.BytesIO()
        with zipfile.ZipFile(data, 'w') as archive:
            archive.writestr('halo/run', b'program')
            archive.writestr('halo/unrequested', b'ignore')
            archive.writestr('../escape', b'ignore')
        item = fixture('download.zip', data.getvalue(), members={'run': sha(b'program')})
        engine = dict(executable='run', files=[item])
        self.fetch.return_value = Response(data.getvalue())
        ports.install(self.root, engine)
        self.assertEqual(list(self.root.iterdir()), [self.root / 'run'])
        self.assertFalse((self.root.parent / 'escape').exists())
        ports.install(self.root, engine)
        self.fetch.assert_called_once()
        item['members']['run'] = sha(b'other')
        self.fetch.return_value = Response(data.getvalue())
        with self.assertRaisesRegex(ports.PortError, 'VERIFICATION'):
            ports.install(self.root, engine)

    def test_low_space_and_unsafe_paths_fail_before_download(self):
        engine = dict(executable='run', files=[fixture('run', b'fixture')])
        with patch.object(ports.shutil, 'disk_usage', return_value=Mock(free=0)):
            with self.assertRaisesRegex(ports.PortError, 'FREE SPACE'):
                ports.install(self.root, engine)
        (self.root / 'link').symlink_to(self.root.parent)
        for name in ('../outside', '/outside', 'link/file'):
            with self.assertRaises(ports.PortError):
                ports.destination(self.root, name)
        self.fetch.assert_not_called()

    def test_harbour_assets_and_first_run_settings(self):
        with zipfile.ZipFile(self.root / 'assets.zip', 'w') as archive:
            archive.writestr('assets/yaml/us/test', 'extract')
        for port in ('lighthouse', 'paperboat'):
            name = port + '.cfg.json'
            ports.destination(self.root, 'defaults/' + name).write_text('{"Window":{},"CVars":{}}')
            ports.prepare_harbour(self.root, port)
            self.assertEqual((self.root / 'assets/yaml/us/test').read_text(), 'extract')
            config = self.root / name
            self.assertEqual(json.loads(config.read_text())['CVars']['gLowResMode'], 1)
            config.write_text('{"saved":true}')
            ports.prepare_harbour(self.root, port)
            self.assertEqual(config.read_text(), '{"saved":true}')

    def test_zelda_strips_copier_header_on_a_private_copy(self):
        ports.destination(self.root, 'defaults/zelda3.ini').write_text('defaults')
        ports.destination(self.root, 'tools/xdelta3').touch()
        rom = self.root / 'original.smc'
        original = b'H' * 512 + b'R' * 1024
        rom.write_bytes(original)

        def extract(args, **kwargs):
            self.assertEqual(args[4].read_bytes(), original[512:])
            args[-1].write_bytes(b'generated')
            return Mock(returncode=0)

        with patch.object(ports, 'ZELDA_DATA_SHA', sha(b'generated')), \
                patch.object(ports.subprocess, 'run', side_effect=extract) as tool:
            ports.prepare_zelda(self.root, rom)
            ports.prepare_zelda(self.root, rom)
            tool.assert_called_once()
        self.assertEqual(rom.read_bytes(), original)
        self.assertFalse((self.root / '.headerless.sfc').exists())

    def test_halo_reads_disc_directly_and_skips_completed_maps(self):
        image = self.root.parent / 'Xbox disc.iso'
        image.write_bytes(b'fixture')

        def copy_maps(source, destination, progress):
            self.assertEqual(source, str(image))
            self.assertEqual(destination, str(self.root))
            progress(.5)
            for name in ('ui.map', 'a10.map'):
                (self.root / 'maps' / name).write_bytes(b'fixture')

        with patch.object(ports.runpy, 'run_path', return_value={'copy_maps': copy_maps}) as reader:
            ports.prepare_halo(self.root, image)
            ports.prepare_halo(self.root, image)
            reader.assert_called_once()
        self.report.assert_called_once_with('EXTRACT', 50)
        self.assertFalse(list(self.root.glob('*.iso')))
        self.assertIn('auto = false', (self.root / 'config.toml').read_text())

    def test_controller_environment_and_paths(self):
        rom = self.root / 'game name.z64'
        for key, engine in ENGINES.items():
            with patch.dict(os.environ, {'TATER_TUBE_NATIVE_SDL_DRIVER': 'mali',
                                         'SDL_GAMECONTROLLERCONFIG': 'mapping',
                                         'LD_LIBRARY_PATH': '/app/private'}), patch.object(os, 'execve') as run:
                ports.launch(key, self.root, rom, engine)
                binary, args, env = run.call_args.args
                self.assertEqual(binary, self.root / engine['executable'])
                self.assertEqual(env['HOME'], str(self.root))
                self.assertEqual(env['SDL_VIDEODRIVER'], 'mali')
                self.assertEqual(env['SDL_GAMECONTROLLERCONFIG'], 'mapping')
                self.assertNotIn('/app/private', env.get('LD_LIBRARY_PATH', ''))
                if key == 'perfectdark':
                    self.assertEqual(args[-2:], ['--rom-file', str(rom)])
                if key == 'paperboat':
                    self.assertEqual(args, [str(binary)])
                if key == 'lighthouse':
                    self.assertEqual(args[1:], [str(rom)])
                    (self.root / 'bk.o2r').write_bytes(b'archive')
                    ports.launch(key, self.root, rom, engine)
                    self.assertEqual(run.call_args.args[1], [str(binary)])


if __name__ == '__main__':
    unittest.main()
