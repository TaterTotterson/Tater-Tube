#!/usr/bin/env python3
"""Stage large image assets per build job; publish only a complete target inventory.

Image files go directly to the draft release, so the publishing runner never
needs disk space for every handheld image at once. Actions carries small,
checksum-pinned inventories between jobs instead of a second image archive.
"""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import re
import shutil
import subprocess


def load(name):
    spec = importlib.util.spec_from_file_location(name.replace('-', '_'), Path(__file__).with_name(name + '.py'))
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module


release, publisher = load('release-artifacts'), load('publish-release')


def asset(path):
    if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9_.-]*', path.name) or not path.is_file():
        raise ValueError('Invalid release asset filename')
    if path.stat().st_size >= release.ASSET_LIMIT:
        raise ValueError('Release asset exceeds GitHub limit')
    return {'name': path.name, 'bytes': path.stat().st_size, 'sha256': release.digest(path)}


def inventory(config, directory, group):
    files = sorted(directory.iterdir())
    if not files:
        raise ValueError('Empty release build')
    documents = {p.name: json.loads(p.read_text()) for p in files
                 if p.name.endswith(('-update-manifest.json', '.parts.json'))}
    return {'schema_version': 1, 'tag': config['tag'], 'group': group,
            'assets': [asset(p) for p in files], 'documents': documents}


def draft(config):
    repository, tag = config['repository'], config['tag']
    existing = publisher.release_by_tag(repository, tag)
    if existing and not existing['draft']:
        raise ValueError('This version is already published; use a new version tag. To resume OTA publication, rerun only the failed publishing job.')
    if not existing:
        publisher.gh('release', 'create', tag, '--repo', repository, '--verify-tag', '--draft',
                     '--latest=false', '--title', 'Tater Tube Retro ' + tag,
                     '--notes', 'Images and OTA packages are being built. This release remains a draft until every configured target succeeds.')


def remote_assets(config):
    metadata = publisher.release_by_tag(config['repository'], config['tag'])
    if metadata is None:
        raise ValueError('The draft release is missing')
    pages = json.loads(publisher.gh('api', '--paginate', '--slurp',
                       f'repos/{config["repository"]}/releases/{metadata["id"]}/assets?per_page=100'))
    return metadata, {item['name']: item for page in pages for item in page}


def matches(config, expected, actual):
    if actual['size'] != expected['bytes']:
        return False
    digest = actual.get('digest')
    if digest:
        return digest == 'sha256:' + expected['sha256']
    # Older API responses can lack a digest. Stream verification without holding
    # or saving a multi-gigabyte image part on the publishing runner.
    import hashlib
    checksum = hashlib.sha256()
    with subprocess.Popen(['gh', 'api', '-H', 'Accept: application/octet-stream',
                           f'repos/{config["repository"]}/releases/assets/{actual["id"]}'],
                          stdout=subprocess.PIPE) as process:
        for block in iter(lambda: process.stdout.read(8 * 1024**2), b''):
            checksum.update(block)
        if process.wait() != 0:
            raise RuntimeError('Could not verify the uploaded asset')
    return checksum.hexdigest() == expected['sha256']


def stage(config, directory, group, output):
    report = inventory(config, directory, group)
    metadata, existing = remote_assets(config)
    for item in report['assets']:
        old = existing.get(item['name'])
        if old and matches(config, item, old):
            continue
        if not metadata['draft']:
            raise ValueError('Published assets are immutable; use a new version tag')
        publisher.gh('release', 'upload', config['tag'], str(directory / item['name']),
                     '--repo', config['repository'], '--clobber')
    output.mkdir(parents=True, exist_ok=True)
    release.write_json(output / 'inventory.json', report)
    return report


def collect(config, reports, output, root=release.ROOT):
    expected_groups = {'tarball-linux-arm64', 'steam-linux-x86_64', *('pi-image-' + p for p in config['pi_profiles']),
                       *('handheld-' + p['id'] for p in config['handhelds'])}
    groups, files, documents = {}, {}, {}
    for path in reports.rglob('inventory.json'):
        value = json.loads(path.read_text())
        if value.get('schema_version') != 1 or value.get('tag') != config['tag'] or value['group'] in groups:
            raise ValueError('Invalid or duplicate tagged build inventory')
        groups[value['group']] = value
        for item in value['assets']:
            name = item['name']
            if not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9_.-]*', name) or name in files:
                raise ValueError('Duplicate or invalid release filename')
            if not re.fullmatch(r'[a-f0-9]{64}', item['sha256']) or not 0 < item['bytes'] < release.ASSET_LIMIT:
                raise ValueError('Invalid release size or checksum')
            files[name] = item
        for name, document in value['documents'].items():
            if name not in files or name in documents:
                raise ValueError('Invalid release document')
            documents[name] = document
    if set(groups) != expected_groups:
        raise ValueError('Incomplete release target inventory: ' + ', '.join(sorted(expected_groups - groups.keys())))
    output.mkdir(parents=True, exist_ok=True)
    assets = output / 'assets'
    assets.mkdir()
    app_name = f'Tater-Tube-{config["tag"]}-linux-arm64.tar.gz'
    app = files[app_name]
    manifest = {**config['pi_manifest'], 'binary_sha256': app['sha256'], 'binary_bytes': app['bytes']}
    release.write_json(assets / 'update-manifest.json', manifest)
    if 'steam-update-manifest.json' in files or 'update-manifest.json' in files:
        raise ValueError('Only the publisher may generate the Steam and Pi manifests')
    release.write_steam_manifest(config, assets, groups['steam-linux-x86_64']['assets'])
    downloads = [('Raspberry Pi app / OTA', app_name), *release.steam_downloads(config)]
    for profile in config['pi_profiles']:
        images = [p['name'] for p in groups['pi-image-' + profile]['assets']
                  if p['name'].endswith(('.img.xz', '.parts.json'))]
        if len(images) != 1 or config['tag'] not in images[0] or profile not in images[0]:
            raise ValueError('Missing or mismatched Pi image')
        downloads.append(('Raspberry Pi / ' + profile, images[0]))
    base = f'https://github.com/{config["repository"]}/releases/download/{config["tag"]}/'
    for target in config['handhelds']:
        group = groups['handheld-' + target['id']]
        ota = documents[target['ota_manifest']]
        if (ota['target'] != target['ota_target'] or ota['release_tag'] != config['tag']
                or ota['app_version'] != config['version'] or not ota['archive_url'].startswith(base)):
            raise ValueError('Mismatched handheld OTA identity')
        package = ota['archive_url'][len(base):]
        if package not in files or files[package]['sha256'] != ota['archive_sha256'] or files[package]['bytes'] != ota['archive_bytes']:
            raise ValueError('Handheld OTA checksum/size differs from uploaded package')
        sources = [p for p in group['assets'] if p['name'].endswith('-source.tar.gz')]
        if len(sources) != 1 or target['id'] + '-image-build-info.json' not in files:
            raise ValueError('Missing corresponding source or image metadata')
        if ota.get('source_archive_sha256') and sources[0]['sha256'] != ota['source_archive_sha256']:
            raise ValueError('Handheld source archive checksum mismatch')
        release.write_json(assets / target['ota_manifest'], ota)
        if asset(assets / target['ota_manifest']) != files[target['ota_manifest']]:
            raise ValueError('OTA manifest changed between build and publication')
        images = [p['name'] for p in group['assets'] if p['name'].endswith(('.img.gz', '.parts.json'))]
        if len(images) != 1 or config['tag'] not in images[0] or target['id'] not in images[0]:
            raise ValueError('Missing or mismatched handheld image')
        downloads.extend([(target['name'] + ' SD image', images[0]), (target['name'] + ' OTA', package)])
    for name, value in documents.items():
        if not name.endswith('.parts.json'):
            continue
        total = 0
        if name != value['filename'] + '.parts.json':
            raise ValueError('Invalid split image filename')
        for index, part in enumerate(value['parts'], 1):
            part_name = f'{value["filename"]}.part{index:03d}'
            if part['filename'] != part_name or files.get(part_name) != {'name': part_name, 'bytes': part['bytes'], 'sha256': part['sha256']}:
                raise ValueError('Incomplete or corrupt split image inventory')
            total += part['bytes']
        if total != value['bytes'] or not re.fullmatch(r'[a-f0-9]{64}', value['sha256']):
            raise ValueError('Invalid complete split image checksum/size')
    for name in ('install.sh', 'join-images.py'):
        shutil.copyfile(root / 'scripts' / name, assets / name)
    for path in assets.iterdir():
        record = asset(path)
        if record['name'] in files and files[record['name']] != record:
            raise ValueError('Duplicate release file differs')
        files[record['name']] = record
    (assets / 'SHA256SUMS.txt').write_text(''.join(f'{item["sha256"]}  {name}\n' for name, item in sorted(files.items())))
    files['SHA256SUMS.txt'] = asset(assets / 'SHA256SUMS.txt')
    release.write_json(output / 'publication-index.json', {'schema_version': 1, 'tag': config['tag'], 'assets': list(files.values())})
    notes = release.release_intro(config)
    notes += '| Device / package | Download |\n|---|---|\n'
    notes += ''.join(f'| {label} | [{name}]({base}{name}) |\n' for label, name in downloads)
    notes += release.installation_notes(config)
    split = {name: value for name, value in documents.items() if name.endswith('.parts.json')}
    if split:
        example = next(iter(split))
        notes += 'For a split image, download its JSON file and **all** matching numbered parts, '
        notes += f'plus [join-images.py]({base}join-images.py), into one folder. Run:\n\n```sh\npython3 join-images.py "{example}"\n```\n\n'
        notes += 'Use your device\'s JSON filename. The tool verifies every part and creates the complete image. **Do not flash individual parts.**\n\n'
        for name, value in split.items():
            notes += '**' + value['filename'] + '**\n\n'
            notes += ''.join(f'- [{part["filename"]}]({base}{part["filename"]})\n' for part in value['parts']) + '\n'
    notes += 'OTA: **Settings → System → Check For Updates**. OTA packages update Tater and its private runtimes; '
    notes += 'they preserve the base OS and require the matching device image. Stable feeds advance after every build succeeds.\n\n'
    notes += f'[SHA-256 checksums]({base}SHA256SUMS.txt) cover all downloads.\n'
    previous = subprocess.run(['git', 'describe', '--tags', '--abbrev=0', config['tag'] + '^'], cwd=root, capture_output=True, text=True)
    old_tag = previous.stdout.strip() if previous.returncode == 0 else ''
    changes = subprocess.run(['git', 'log', '--pretty=format:- %s (`%h`)', (old_tag + '..' if old_tag else '') + config['tag']], cwd=root, capture_output=True, text=True)
    if changes.returncode == 0 and changes.stdout.strip():
        notes += '\n### Changes' + (' since ' + old_tag if old_tag else '') + '\n\n' + changes.stdout + '\n'
    (output / 'release-notes.md').write_text(notes)
    return files


def publish(config, directory, commit):
    index = json.loads((directory / 'publication-index.json').read_text())
    if index['tag'] != config['tag']:
        raise ValueError('Wrong release publication index')
    expected = {item['name']: item for item in index['assets']}
    stage(config, directory / 'assets', 'publication', directory / 'publication-inventory')
    metadata, actual = remote_assets(config)
    if set(actual) != set(expected):
        raise ValueError('Uploaded release has missing or unexpected assets')
    for name, item in expected.items():
        if not matches(config, item, actual[name]):
            raise ValueError('Uploaded release checksum/size mismatch: ' + name)
    if metadata['draft']:
        old = publisher.channel_manifest(config['repository'], 'pi-stable', 'update-manifest.json') if not config['prerelease'] else None
        newest = not config['prerelease'] and (old is None or publisher.feed_is_newer(config['pi_manifest'], old))
        publisher.gh('release', 'edit', config['tag'], '--repo', config['repository'], '--draft=false',
                     '--prerelease=' + str(config['prerelease']).lower(), '--latest=' + str(newest).lower(),
                     '--notes-file', str(directory / 'release-notes.md'))
    if config['prerelease']:
        return
    publisher.update_channel(config['repository'], commit, 'pi-stable', directory / 'assets/update-manifest.json')
    for target in config['handhelds']:
        publisher.update_channel(config['repository'], commit, target['ota_channel'], directory / 'assets' / target['ota_manifest'], handheld=True)
    publisher.update_legacy_pi_feed(config['repository'], directory / 'assets/update-manifest.json')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('draft', 'stage', 'collect', 'publish'))
    parser.add_argument('--input', type=Path)
    parser.add_argument('--output', type=Path)
    parser.add_argument('--group')
    parser.add_argument('--tag', default=os.environ.get('GITHUB_REF_NAME', ''))
    parser.add_argument('--repository', default=os.environ.get('GITHUB_REPOSITORY', 'TaterTotterson/Tater-Tube-Retro'))
    args = parser.parse_args()
    config = release.plan(args.tag, args.repository)
    if args.action == 'draft': draft(config)
    elif args.action == 'stage': stage(config, args.input, args.group, args.output)
    elif args.action == 'collect': collect(config, args.input, args.output)
    else: publish(config, args.input, os.environ['GITHUB_SHA'])
