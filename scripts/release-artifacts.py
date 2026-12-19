#!/usr/bin/env python3
"""Plan a tagged release and collect its images and device-specific OTA artifacts."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]
ASSET_LIMIT = 2 * 1024**3
PART_BYTES = 1900 * 1024**2


def digest(path):
    value = hashlib.sha256()
    with path.open('rb') as source:
        for block in iter(lambda: source.read(8 * 1024**2), b''):
            value.update(block)
    return value.hexdigest()


def write_json(path, value):
    path.write_text(json.dumps(value, indent=2) + '\n')


def plan(tag, repository, root=ROOT):
    if not re.fullmatch(r'[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+', repository):
        raise ValueError('Invalid GitHub repository')
    match = re.fullmatch(r'v(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)(-[0-9A-Za-z]+(?:[.-][0-9A-Za-z]+)*)?', tag)
    if not match:
        raise ValueError('Check out a version tag, such as v1.9.8 (or v1.9.8-rc.1)')
    version = '.'.join(match.group(i) for i in (1, 2, 3))
    cmake = re.search(r'project\(TaterTube VERSION ([0-9.]+)', (root / 'CMakeLists.txt').read_text())
    if not cmake or cmake.group(1) != version:
        raise ValueError('Release tag must match the version in CMakeLists.txt')
    release_notes = json.loads((root / 'packaging/release-notes.json').read_text())
    notes = release_notes.get('notes')
    if (release_notes.get('version') != version or not isinstance(notes, list)
            or not notes or not all(isinstance(note, str) and note.strip() for note in notes)):
        raise ValueError('Release notes must match the application version and contain nonempty notes')
    targets = json.loads((root / 'packaging/release-targets.json').read_text())
    ids = [target['id'] for target in targets['handhelds']]
    if len(set(ids)) != len(ids) or len(set(targets['pi_profiles'])) != len(targets['pi_profiles']):
        raise ValueError('Duplicate release target')
    for target in targets['handhelds']:
        if not re.fullmatch('[a-z0-9-]+', target['id']):
            raise ValueError('Invalid handheld ID')
        if not (root / target['build_script']).is_file():
            raise ValueError('Missing handheld build script: ' + target['id'])
    feed = f'https://github.com/{repository}/releases/download/pi-stable/update-manifest.json'
    manifest = {'version': tag, 'app_version': version, 'channel': 'stable',
                'repo': f'https://github.com/{repository}', 'manifest_url': feed,
                'binary_archive': f'https://github.com/{repository}/releases/download/{tag}/Tater-Tube-{tag}-linux-arm64.tar.gz',
                'source_archive': f'https://github.com/{repository}/archive/refs/tags/{tag}.tar.gz',
                'notes': notes}
    return {**targets, 'tag': tag, 'repository': repository, 'version': version,
            'prerelease': bool(match.group(4)), 'pi_manifest': manifest}


def steam_downloads(config):
    return [
        ('Steam Deck installer', 'Install-Tater-Tube.desktop'),
        ('Linux x86_64 / Steam Deck', f'Tater-Tube-Steam-{config["tag"]}-linux-x86_64.tar.zst'),
        ('Steam artwork', 'Tater-Tube-Steam-Artwork.tar.gz'),
        ('Linux installer', 'install-steam-deck.sh'),
    ]


def write_steam_manifest(config, directory, items):
    # Only the publisher generates platform feeds, using the verified archive.
    expected = {name for _, name in steam_downloads(config)}
    if len(items) != len(expected) or {item['name'] for item in items} != expected:
        raise ValueError('Missing or mismatched Steam assets')
    package = next(item for item in items if item['name'].endswith('.tar.zst'))
    repo = 'https://github.com/' + config['repository']
    manifest = {
        **config['pi_manifest'], 'target': 'linux-x86_64',
        'manifest_url': repo + '/releases/latest/download/steam-update-manifest.json',
        'binary_archive': f'{repo}/releases/download/{config["tag"]}/{package["name"]}',
        'binary_bytes': package['bytes'], 'binary_sha256': package['sha256'],
    }
    write_json(directory / 'steam-update-manifest.json', manifest)


def release_intro(config):
    tree = f'https://github.com/{config["repository"]}/blob/{config["tag"]}'
    guide = f'[Installation guide]({tree}/README.md)'
    if config['version'].startswith('2.0.'):
        guide = f'[Upgrading to 2.0]({tree}/README.md#upgrading-to-20)'
    bullets = '\n'.join('- ' + note for note in config['pi_manifest']['notes'])
    return (f"## What's changed in Tater Tube Retro {config['tag']}\n\n{bullets}\n\n"
            f'{guide} · [Full changelog]({tree}/CHANGELOG.md)\n\n## Downloads\n\n')


def installation_notes(config):
    guide = f'https://github.com/{config["repository"]}/blob/{config["tag"]}/docs/STEAM-DECK-INSTALL.md'
    return (f'\nOn Steam Deck, switch to Desktop Mode and follow the [Linux installer guide]({guide}). '
            'For Raspberry Pi and muOS handhelds, flash the matching SD image with Etcher or Raspberry Pi Imager.\n\n')


def copy_asset(path, output):
    destination = output / path.name
    if destination.exists():
        raise ValueError('Duplicate release asset: ' + path.name)
    if path.stat().st_size >= ASSET_LIMIT:
        raise ValueError('Release asset exceeds GitHub limit: ' + path.name)
    shutil.copyfile(path, destination)
    return destination


def stage_image(path, output, part_bytes=PART_BYTES):
    output.mkdir(parents=True, exist_ok=True)
    if path.stat().st_size < ASSET_LIMIT:
        return copy_asset(path, output)
    if not 0 < part_bytes < ASSET_LIMIT:
        raise ValueError('Invalid image part size')
    parts, full, size = [], hashlib.sha256(), 0
    with path.open('rb') as source:
        index = 1
        while True:
            block = source.read(min(8 * 1024**2, part_bytes))
            if not block:
                break
            target = output / f'{path.name}.part{index:03d}'
            checksum, length = hashlib.sha256(), 0
            with target.open('xb') as destination:
                while block:
                    destination.write(block)
                    checksum.update(block)
                    full.update(block)
                    length += len(block)
                    if length == part_bytes:
                        break
                    block = source.read(min(8 * 1024**2, part_bytes - length))
            parts.append({'filename': target.name, 'bytes': length, 'sha256': checksum.hexdigest()})
            size += length
            index += 1
    result = output / (path.name + '.parts.json')
    write_json(result, {'schema_version': 1, 'filename': path.name, 'bytes': size,
                        'sha256': full.hexdigest(), 'parts': parts})
    return result


def stage_handheld(config, target, output, root=ROOT):
    images = list((root / target['image_directory']).glob(f'*{config["tag"]}*.img.gz'))
    if len(images) != 1:
        raise ValueError('Expected exactly one tagged handheld image: ' + target['id'])
    stage_image(images[0], output)
    info = root / target['image_directory'] / 'build-info.json'
    metadata = json.loads(info.read_text())
    if metadata['version'] != config['version']:
        raise ValueError('Handheld image version mismatch')
    if metadata['compressed_sha256'] != digest(images[0]):
        raise ValueError('Handheld image checksum mismatch')
    shutil.copyfile(info, output / (target['id'] + '-image-build-info.json'))
    ota = root / target['ota_directory']
    copy_asset(ota / target['ota_manifest'], output)
    for pattern in ('*.muxapp', '*-source.tar.gz'):
        files = list(ota.glob(pattern))
        if len(files) != 1:
            raise ValueError('Expected one OTA asset: ' + pattern)
        copy_asset(files[0], output)


def collect(config, artifacts, output, root=ROOT):
    output.mkdir(parents=True, exist_ok=True)
    if any(output.iterdir()):
        raise ValueError('Release output directory must be empty')
    app_name = f'Tater-Tube-{config["tag"]}-linux-arm64.tar.gz'
    app = copy_asset(artifacts / 'tarball-linux-arm64' / app_name, output)
    manifest = {**config['pi_manifest'], 'binary_sha256': digest(app), 'binary_bytes': app.stat().st_size}
    write_json(output / 'update-manifest.json', manifest)
    items = []
    for source in sorted((artifacts / 'steam-linux-x86_64').iterdir()):
        path = copy_asset(source, output)
        items.append({'name': path.name, 'bytes': path.stat().st_size, 'sha256': digest(path)})
    write_steam_manifest(config, output, items)
    downloads = [('Raspberry Pi app / OTA', app.name), *steam_downloads(config)]
    for profile in config['pi_profiles']:
        directory = artifacts / ('pi-image-' + profile)
        images = list(directory.glob(f'image_*{config["tag"]}*{profile}*.img.xz*'))
        images = [p for p in images if p.name.endswith(('.img.xz', '.parts.json'))]
        if len(images) != 1:
            raise ValueError('Expected one Pi image: ' + profile)
        for path in directory.iterdir():
            if path.name != 'SHA256SUMS.txt':
                copy_asset(path, output)
        downloads.append(('Raspberry Pi / ' + profile, images[0].name))
    for target in config['handhelds']:
        directory = artifacts / ('handheld-' + target['id'])
        if len(list(directory.glob('*-source.tar.gz'))) != 1 or not (directory / (target['id'] + '-image-build-info.json')).is_file():
            raise ValueError('Missing handheld source or image build metadata')
        for path in directory.iterdir():
            copy_asset(path, output)
        handheld = json.loads((output / target['ota_manifest']).read_text())
        base = f'https://github.com/{config["repository"]}/releases/download/{config["tag"]}/'
        if handheld['release_tag'] != config['tag'] or handheld['target'] != target['ota_target']:
            raise ValueError('Handheld OTA target/tag mismatch')
        if handheld['app_version'] != config['version']:
            raise ValueError('Handheld OTA app version mismatch')
        if not handheld['archive_url'].startswith(base):
            raise ValueError('Handheld OTA must reference this release')
        package_name = handheld['archive_url'][len(base):]
        if Path(package_name).name != package_name:
            raise ValueError('Invalid OTA package filename')
        package = output / package_name
        if digest(package) != handheld['archive_sha256'] or package.stat().st_size != handheld['archive_bytes']:
            raise ValueError('Handheld OTA archive checksum/size mismatch')
        images = [p for p in directory.iterdir() if p.name.endswith(('.img.gz', '.img.xz', '.parts.json'))]
        if len(images) != 1:
            raise ValueError('Expected one handheld image')
        downloads.extend([(target['name'] + ' SD image', images[0].name), (target['name'] + ' OTA', package.name)])
    copy_asset(root / 'scripts/install.sh', output)
    copy_asset(root / 'scripts/join-images.py', output)
    # Validate split-image descriptions and their actual downloadable parts.
    for path in output.glob('*.parts.json'):
        metadata = json.loads(path.read_text())
        complete, size = hashlib.sha256(), 0
        for index, part in enumerate(metadata['parts'], 1):
            if part['filename'] != f'{metadata["filename"]}.part{index:03d}':
                raise ValueError('Invalid image part order')
            item = output / part['filename']
            if digest(item) != part['sha256'] or item.stat().st_size != part['bytes']:
                raise ValueError('Split image part checksum/size mismatch')
            with item.open('rb') as stream:
                for block in iter(lambda: stream.read(8 * 1024**2), b''):
                    complete.update(block)
                    size += len(block)
        if complete.hexdigest() != metadata['sha256'] or size != metadata['bytes']:
            raise ValueError('Split image checksum/size mismatch')
    assets = sorted(output.iterdir())
    (output / 'SHA256SUMS.txt').write_text(''.join(f'{digest(p)}  {p.name}\n' for p in assets))
    base = f'https://github.com/{config["repository"]}/releases/download/{config["tag"]}/'
    notes = release_intro(config)
    notes += '| Device / package | Download |\n|---|---|\n'
    notes += ''.join(f'| {label} | [{name}]({base}{name}) |\n' for label, name in downloads)
    notes += installation_notes(config)
    split = sorted(output.glob('*.parts.json'))
    if split:
        notes += 'For a split image, download its JSON file and **all** matching numbered parts, '
        notes += f'plus [join-images.py]({base}join-images.py), into one folder. Run:\n\n```sh\n'
        notes += 'python3 join-images.py "' + split[0].name + '"\n```\n\n'
        notes += 'Use the JSON filename for your device. The tool verifies every part and creates '
        notes += 'the complete image to flash; do not flash individual parts.\n\n'
        for path in split:
            for part in json.loads(path.read_text())['parts']:
                notes += f'- [{part["filename"]}]({base}{part["filename"]})\n'
        notes += '\n'
    notes += 'Existing installations: **Settings → System → Check For Updates**. '
    notes += 'Pi and handheld OTA packages are separate; an OTA updates the app, not the base OS. '
    notes += 'Handheld updates require the matching Tater/muOS base.\n\n'
    notes += f'[SHA-256 checksums]({base}SHA256SUMS.txt) cover all downloadable assets.\n'
    previous = subprocess.run(['git', 'describe', '--tags', '--abbrev=0', config['tag'] + '^'],
                              cwd=root, capture_output=True, text=True)
    previous_tag = previous.stdout.strip() if previous.returncode == 0 else ''
    changes = subprocess.run(['git', 'log', '--pretty=format:- %s (`%h`)',
                              (previous_tag + '..' if previous_tag else '') + config['tag']],
                             cwd=root, capture_output=True, text=True)
    if changes.returncode == 0 and changes.stdout.strip():
        notes += '\n### Changes' + (' since ' + previous_tag if previous_tag else '') + '\n\n' + changes.stdout + '\n'
    (output.parent / 'release-notes.md').write_text(notes)
    return manifest


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('action', choices=('plan', 'pi-image', 'handheld', 'collect'))
    parser.add_argument('--tag', default=os.environ.get('GITHUB_REF_NAME', ''))
    parser.add_argument('--repository', default=os.environ.get('GITHUB_REPOSITORY', 'TaterTotterson/Tater-Tube-Retro'))
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--input', type=Path)
    parser.add_argument('--target')
    args = parser.parse_args()
    config = plan(args.tag, args.repository)
    args.output.mkdir(parents=True, exist_ok=True)
    if args.action == 'plan':
        write_json(args.output / 'release-plan.json', config)
        write_json(args.output / 'update-manifest.json', config['pi_manifest'])
        if os.environ.get('GITHUB_OUTPUT'):
            with open(os.environ['GITHUB_OUTPUT'], 'a') as stream:
                for key, value in {'pi_matrix': config['pi_profiles'], 'handheld_matrix': config['handhelds'],
                                   'prerelease': config['prerelease']}.items():
                    stream.write(key + '=' + json.dumps(value, separators=(',', ':')) + '\n')
    elif args.action == 'pi-image':
        images = list(args.input.glob(f'image_*{config["tag"]}*{args.target}*.img.xz'))
        if len(images) != 1:
            raise ValueError('Expected one tagged Pi image')
        stage_image(images[0], args.output)
        for path in args.input.glob('*.info'):
            copy_asset(path, args.output)
    elif args.action == 'handheld':
        stage_handheld(config, next(t for t in config['handhelds'] if t['id'] == args.target), args.output)
    else:
        collect(config, args.input, args.output)
