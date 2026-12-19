#!/usr/bin/env python3
"""Exercise tagged artifact assembly, split downloads and OTA publication policy."""
import copy
import hashlib
import importlib.util
import json
from pathlib import Path
import tempfile
import unittest
from unittest.mock import patch

ROOT = Path(__file__).resolve().parents[1]


def load(name):
    spec = importlib.util.spec_from_file_location(name.replace('-', '_'), ROOT / 'scripts' / (name + '.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


RELEASE, JOIN, PUBLISH = (load(name) for name in ('release-artifacts', 'join-images', 'publish-release'))
MIGRATION = load('prepare-steam-migration')


class SteamMigrationTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.source = Path(temp.name)
        self.output = self.source / 'legacy'
        config = {'repository': MIGRATION.REPO, 'tag': MIGRATION.TAG,
                  'pi_manifest': {'version': MIGRATION.TAG, 'app_version': '2.0.0'}}
        items = []
        for _, name in RELEASE.steam_downloads(config):
            path = self.source / name
            path.write_bytes(name.encode())
            items.append({'name': name, 'sha256': RELEASE.digest(path), 'bytes': path.stat().st_size})
        RELEASE.write_steam_manifest(config, self.source, items)
        self.checksums()

    def checksums(self):
        (self.source / 'SHA256SUMS.txt').write_text(''.join(
            f'{RELEASE.digest(self.source / name)}  {name}\n' for name in MIGRATION.FILES))

    def test_old_installer_names_and_new_feed(self):
        MIGRATION.prepare(self.source, self.output)
        manifest = json.loads((self.output / 'update-manifest.json').read_text())
        self.assertEqual(manifest['target'], 'linux-x86_64')
        self.assertTrue(manifest['manifest_url'].endswith('/steam-update-manifest.json'))
        self.assertFalse((self.output / 'steam-update-manifest.json').exists())
        self.assertEqual(RELEASE.digest(self.output / MIGRATION.ARCHIVE), manifest['binary_sha256'])
        for line in (self.output / 'SHA256SUMS.txt').read_text().splitlines():
            sha, name = line.split('  ')
            self.assertEqual(RELEASE.digest(self.output / name), sha)

    def test_refuses_changed_archive(self):
        (self.source / MIGRATION.ARCHIVE).write_bytes(b'truncated')
        with self.assertRaisesRegex(ValueError, 'checksum'):
            MIGRATION.prepare(self.source, self.output)
        self.assertFalse(self.output.exists())

    def test_refuses_pi_update_even_with_correct_checksums(self):
        path = self.source / 'steam-update-manifest.json'
        RELEASE.write_json(path, {**json.loads(path.read_text()), 'target': 'linux-arm64'})
        self.checksums()
        with self.assertRaisesRegex(ValueError, 'Steam manifest'):
            MIGRATION.prepare(self.source, self.output)
        self.assertFalse(self.output.exists())


class ReleaseArtifactsTest(unittest.TestCase):
    def setUp(self):
        self.temporary = tempfile.TemporaryDirectory()
        self.addCleanup(self.temporary.cleanup)
        self.root = Path(self.temporary.name)
        self.version = __import__('re').search(r'project\(TaterTube VERSION ([0-9.]+)', (ROOT / 'CMakeLists.txt').read_text()).group(1)
        self.tag = 'v' + self.version
        self.config = RELEASE.plan(self.tag, 'Owner/Repository')

    def fixtures(self):
        artifacts = self.root / 'artifacts'
        app = artifacts / 'tarball-linux-arm64' / f'Tater-Tube-{self.tag}-linux-arm64.tar.gz'
        steam = artifacts / 'steam-linux-x86_64'
        steam.mkdir(parents=True)
        for _, name in RELEASE.steam_downloads(self.config):
            (steam / name).write_bytes(('Fixture ' + name).encode())
        app.parent.mkdir(parents=True)
        app.write_bytes(b'Pi application fixture')
        for profile in self.config['pi_profiles']:
            directory = artifacts / ('pi-image-' + profile)
            directory.mkdir()
            (directory / f'image_tater-tube-{self.tag}-{profile}.img.xz').write_bytes(b'Pi image fixture')
        for target in self.config['handhelds']:
            directory = artifacts / ('handheld-' + target['id'])
            directory.mkdir()
            package = directory / (target['id'] + '-ota.muxapp')
            package.write_bytes(b'Handheld application fixture')
            manifest = {'release_tag': self.tag, 'app_version': self.version, 'revision': 18,
                        'target': target['ota_target'], 'archive_bytes': package.stat().st_size,
                        'archive_sha256': RELEASE.digest(package),
                        'archive_url': f'https://github.com/Owner/Repository/releases/download/{self.tag}/{package.name}',
                        'source_sha256': 'b' * 64,
                        'source_archive_sha256': hashlib.sha256(b'Corresponding application source fixture').hexdigest()}
            RELEASE.write_json(directory / target['ota_manifest'], manifest)
            (directory / (target['id'] + '-source.tar.gz')).write_bytes(b'Corresponding application source fixture')
            RELEASE.write_json(directory / (target['id'] + '-image-build-info.json'), {'version': self.version})
            (directory / f'Tater-Tube-{self.tag}-{target["id"]}.img.gz').write_bytes(b'Handheld image fixture')
        return artifacts

    def test_tag_plan_matches_app_and_selects_all_profiles(self):
        self.assertFalse(self.config['prerelease'])
        self.assertEqual(set(self.config['pi_profiles']), {'crt-ntsc', 'crt-pal', 'pi5-hdmi-auto'})
        self.assertTrue(RELEASE.plan(self.tag + '-rc.1', 'Owner/Repository')['prerelease'])
        self.assertIn('/pi-stable/', self.config['pi_manifest']['manifest_url'])
        self.assertIn('/' + self.tag + '/', self.config['pi_manifest']['binary_archive'])

    def test_branch_or_mismatched_tag_is_rejected(self):
        for tag in ('main', 'v9999.0.0', self.tag + '/bad', self.tag + ';echo fail'):
            with self.subTest(tag=tag), self.assertRaises(ValueError):
                RELEASE.plan(tag, 'Owner/Repository')

    def test_release_notes_are_separate_from_the_published_ota_feed(self):
        (self.root / 'packaging').mkdir()
        (self.root / 'CMakeLists.txt').write_text(f'project(TaterTube VERSION {self.version})\n')
        RELEASE.write_json(self.root / 'packaging/release-targets.json', {'pi_profiles': [], 'handhelds': []})
        published = {'version': 'v0.0.1', 'notes': ['Published release']}
        RELEASE.write_json(self.root / 'update-manifest.json', published)
        notes = self.root / 'packaging/release-notes.json'
        RELEASE.write_json(notes, {'version': self.version, 'notes': ['New device images']})
        config = RELEASE.plan(self.tag, 'Owner/Repository', self.root)
        self.assertEqual(config['pi_manifest']['version'], self.tag)
        self.assertEqual(config['pi_manifest']['notes'], ['New device images'])
        self.assertEqual(json.loads((self.root / 'update-manifest.json').read_text()), published)
        for invalid in ({'version': '0.0.1', 'notes': ['Wrong release']},
                        {'version': self.version, 'notes': []},
                        {'version': self.version, 'notes': ['']}):
            RELEASE.write_json(notes, invalid)
            with self.assertRaisesRegex(ValueError, 'Release notes'):
                RELEASE.plan(self.tag, 'Owner/Repository', self.root)

    def test_complete_release_has_separate_matching_ota_and_checksums_for_every_file(self):
        assets = self.root / 'publish/assets'
        manifest = RELEASE.collect(self.config, self.fixtures(), assets)
        self.assertEqual(manifest['version'], self.tag)
        app = assets / f'Tater-Tube-{self.tag}-linux-arm64.tar.gz'
        self.assertEqual(manifest['binary_sha256'], RELEASE.digest(app))
        rows = (assets / 'SHA256SUMS.txt').read_text().splitlines()
        sums = {name: value for value, name in (row.split('  ', 1) for row in rows)}
        self.assertEqual(set(sums), {p.name for p in assets.iterdir()} - {'SHA256SUMS.txt'})
        for path in assets.iterdir():
            if path.name in sums:
                self.assertEqual(RELEASE.digest(path), sums[path.name])
        notes = (assets.parent / 'release-notes.md').read_text()
        for target in self.config['handhelds']:
            self.assertIn(target['name'], notes)
        self.assertNotIn('unverified', notes.lower())

    def test_missing_pi_image_prevents_release(self):
        artifacts = self.fixtures()
        next((artifacts / 'pi-image-crt-pal').iterdir()).unlink()
        with self.assertRaisesRegex(ValueError, 'Pi image'):
            RELEASE.collect(self.config, artifacts, self.root / 'publish/assets')

    def test_handheld_wrong_model_tag_version_or_hash_prevents_release(self):
        artifacts = self.fixtures()
        target = self.config['handhelds'][0]
        path = artifacts / ('handheld-' + target['id']) / target['ota_manifest']
        original = json.loads(path.read_text())
        for key, wrong in (('target', 'other-device'), ('release_tag', 'v0.0.1'),
                           ('app_version', '0.0.1'), ('archive_sha256', '0' * 64)):
            with self.subTest(key=key):
                RELEASE.write_json(path, {**original, key: wrong})
                with self.assertRaises(ValueError):
                    RELEASE.collect(self.config, artifacts, self.root / ('publish-' + key) / 'assets')

    def split(self):
        image = self.root / 'sample.img.gz'
        image.write_bytes(bytes(range(200)))
        output = self.root / 'downloads'
        with patch.object(RELEASE, 'ASSET_LIMIT', 100):
            description = RELEASE.stage_image(image, output, part_bytes=71)
        return image, description

    def test_large_image_splits_and_joins_to_exact_original(self):
        image, description = self.split()
        metadata = json.loads(description.read_text())
        self.assertEqual([p['bytes'] for p in metadata['parts']], [71, 71, 58])
        self.assertEqual(JOIN.join(description).read_bytes(), image.read_bytes())

    def test_corrupt_part_does_not_leave_flashable_or_partial_image(self):
        _, description = self.split()
        metadata = json.loads(description.read_text())
        (description.parent / metadata['parts'][1]['filename']).write_bytes(b'corrupt')
        with self.assertRaisesRegex(ValueError, 'checksum/size'):
            JOIN.join(description)
        self.assertFalse((description.parent / metadata['filename']).exists())
        self.assertFalse(list(description.parent.glob('*.joining')))

    def test_out_of_order_and_path_traversal_are_rejected(self):
        _, description = self.split()
        original = json.loads(description.read_text())
        modified = copy.deepcopy(original)
        modified['parts'].reverse()
        RELEASE.write_json(description, modified)
        with self.assertRaisesRegex(ValueError, 'order'):
            JOIN.join(description)
        modified = {**original, 'filename': '../outside.img.gz'}
        RELEASE.write_json(description, modified)
        with self.assertRaisesRegex(ValueError, 'filename'):
            JOIN.join(description)

    def test_join_preserves_existing_download(self):
        _, description = self.split()
        target = JOIN.join(description)
        with self.assertRaises(FileExistsError):
            JOIN.join(description)
        self.assertEqual(len(target.read_bytes()), 200)

    def test_small_image_is_uploaded_directly(self):
        image = self.root / 'small.img.xz'
        image.write_bytes(b'small')
        output = self.root / 'downloads'
        self.assertEqual(RELEASE.stage_image(image, output).read_bytes(), b'small')
        self.assertFalse(list(output.glob('*.parts.json')))

    def test_update_feeds_never_move_backwards_or_change_device(self):
        self.assertTrue(PUBLISH.feed_is_newer({'version': 'v1.10.0'}, {'version': 'v1.9.9'}))
        self.assertFalse(PUBLISH.feed_is_newer({'version': 'v1.9.8'}, {'version': 'v1.10.0'}))
        old = {'app_version': '1.9.7', 'revision': 18, 'target': 'model-a'}
        self.assertFalse(PUBLISH.feed_is_newer({**old, 'revision': 17}, old, True))
        self.assertTrue(PUBLISH.feed_is_newer({**old, 'revision': 19}, old, True))
        with self.assertRaisesRegex(ValueError, 'different device'):
            PUBLISH.feed_is_newer({**old, 'target': 'model-b'}, old, True)

    def test_draft_release_is_found_after_by_tag_endpoint_returns_404(self):
        draft = {'id': 12345, 'draft': True, 'tag_name': self.tag}
        pages = [[{'id': n, 'draft': False, 'tag_name': 'other-' + str(n)} for n in range(100)], [draft]]
        with patch.object(PUBLISH, 'api_optional', return_value=None) as by_tag, \
             patch.object(PUBLISH, 'gh', return_value=json.dumps(pages).encode()) as command:
            self.assertEqual(PUBLISH.release_by_tag('Owner/Repository', self.tag), draft)
            by_tag.assert_called_once_with('repos/Owner/Repository/releases/tags/' + self.tag)
            command.assert_called_once_with('api', '--paginate', '--slurp',
                                            'repos/Owner/Repository/releases?per_page=100')

    def test_published_release_lookup_avoids_listing_and_missing_release_is_none(self):
        existing = {'id': 10, 'draft': False, 'tag_name': self.tag}
        with patch.object(PUBLISH, 'api_optional', return_value=existing), \
             patch.object(PUBLISH, 'gh') as command:
            self.assertEqual(PUBLISH.release_by_tag('Owner/Repository', self.tag), existing)
            command.assert_not_called()
        with patch.object(PUBLISH, 'api_optional', return_value=None), \
             patch.object(PUBLISH, 'gh', return_value=b'[[]]'):
            self.assertIsNone(PUBLISH.release_by_tag('Owner/Repository', self.tag))

    def publication(self, prerelease=False, failed_upload=False):
        config = {**self.config, 'prerelease': prerelease}
        assets = self.root / 'publish/assets'
        RELEASE.collect(config, self.fixtures(), assets)
        events = []
        def command(*args, **kwargs):
            events.append(args)
            if failed_upload and args[:2] == ('release', 'upload'):
                raise RuntimeError('Upload failed')
            return b'{}'
        with patch.object(PUBLISH, 'release_by_tag', return_value=None), \
             patch.object(PUBLISH, 'gh', side_effect=command), \
             patch.object(PUBLISH, 'channel_manifest', return_value=None), \
             patch.object(PUBLISH, 'update_channel', side_effect=lambda *a, **k: events.append(('channel', a[2]))), \
             patch.object(PUBLISH, 'update_legacy_pi_feed', side_effect=lambda *a: events.append(('legacy',))):
            if failed_upload:
                with self.assertRaisesRegex(RuntimeError, 'Upload failed'):
                    PUBLISH.publish(config, assets, assets.parent / 'release-notes.md', 'commit')
            else:
                PUBLISH.publish(config, assets, assets.parent / 'release-notes.md', 'commit')
        return events

    def test_failed_asset_upload_never_publishes_or_advances_feeds(self):
        events = self.publication(failed_upload=True)
        self.assertFalse(any(event[0] in ('channel', 'legacy') or event[:2] == ('release', 'edit') for event in events))

    def test_stable_feeds_advance_after_complete_release_publication(self):
        events = self.publication()
        published = next(i for i, event in enumerate(events) if event[:2] == ('release', 'edit'))
        feeds = [i for i, event in enumerate(events) if event[0] in ('channel', 'legacy')]
        self.assertEqual(len(feeds), len(self.config['handhelds']) + 2)
        self.assertTrue(all(index > published for index in feeds))

    def test_prerelease_does_not_change_stable_feeds(self):
        events = self.publication(prerelease=True)
        self.assertFalse(any(event[0] in ('channel', 'legacy') for event in events))
        edit = next(event for event in events if event[:2] == ('release', 'edit'))
        self.assertIn('--prerelease=true', edit)
        self.assertIn('--latest=false', edit)

    def test_published_release_can_resume_feed_updates_without_overwriting_assets(self):
        assets = self.root / 'publish/assets'
        RELEASE.collect(self.config, self.fixtures(), assets)
        existing = {'draft': False, 'assets': [{'name': p.name, 'size': p.stat().st_size} for p in assets.iterdir()]}
        with patch.object(PUBLISH, 'api_optional', return_value=existing), \
             patch.object(PUBLISH, 'gh', return_value=(assets / 'SHA256SUMS.txt').read_bytes()) as command, \
             patch.object(PUBLISH, 'update_channel') as channel, \
             patch.object(PUBLISH, 'update_legacy_pi_feed') as legacy:
            PUBLISH.publish(self.config, assets, assets.parent / 'release-notes.md', 'commit')
            self.assertEqual(command.call_args.args[:2], ('release', 'download'))
            self.assertEqual(command.call_count, 1)
            self.assertEqual(channel.call_count, len(self.config['handhelds']) + 1)
            legacy.assert_called_once()

    def test_older_release_leaves_newer_stable_channel_untouched(self):
        incoming = self.root / 'update-manifest.json'
        RELEASE.write_json(incoming, {'version': 'v1.9.7'})
        with patch.object(PUBLISH, 'channel_manifest', return_value={'version': 'v1.10.0'}), \
             patch.object(PUBLISH, 'gh') as command:
            PUBLISH.update_channel('Owner/Repository', 'commit', 'pi-stable', incoming)
            command.assert_not_called()


if __name__ == '__main__':
    unittest.main()
