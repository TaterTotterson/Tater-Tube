#!/usr/bin/env python3
"""Download/check the pinned public base and recover its native build ABI."""

import argparse
import gzip
import hashlib
import importlib.util
import json
from pathlib import Path
import shutil
import subprocess
import urllib.request
import profiles


def digest(path):
    result = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(8 * 1048576), b''):
            result.update(block)
    return result.hexdigest()


def prepare(source, cache, device='rg40xxh', supplied_archive=None):
    cache.mkdir(parents=True, exist_ok=True)
    profile = profiles.device(source, device)
    base = {**profile['base'], 'firmware': 'muOS 2606.0 Andromeda',
            'device': profile['name'], 'source_revision': profile['source_revision'],
            'source_url': profile['source_url'], 'release_url': 'https://muos.dev/release/current/2606_0'}
    legacy = json.loads((source / 'packaging/muos/base.lock.json').read_text()) if profile['id'] == 'rg40xxh' else {}
    archive = supplied_archive or cache / base['filename']
    if not archive.exists():
        if supplied_archive:
            raise RuntimeError('Supplied base archive is missing')
        torrent = source / 'packaging/muos/torrents' / base['torrent']
        if digest(torrent) != base['torrent_sha256']:
            raise RuntimeError('Official torrent checksum differs')
        subprocess.run(['aria2c', '--seed-time=0', '--max-upload-limit=1K',
                        '--file-allocation=none', '--allow-overwrite=false',
                        '--auto-file-renaming=false', '--continue=true',
                        '--dir=' + str(cache), str(torrent)], check=True)
    if archive.stat().st_size != base['bytes'] or digest(archive) != base['sha256']:
        raise RuntimeError('Official base archive checksum differs; keep the suspect file for inspection')
    raw = cache / 'base.img'
    layout_path = cache / 'base-layout.json'
    previous = json.loads(layout_path.read_text()) if layout_path.exists() else legacy
    raw_valid = (raw.exists() and previous.get('sha256') == base['sha256']
                 and raw.stat().st_size == previous.get('uncompressed_bytes')
                 and digest(raw) == previous.get('uncompressed_sha256'))
    if not raw_valid:
        temporary = cache / 'base.img.partial'
        with gzip.open(archive, 'rb') as reader, temporary.open('wb') as writer:
            shutil.copyfileobj(reader, writer, 8 * 1048576)
        temporary.rename(raw)
    raw_sha256 = digest(raw)
    if legacy and (raw.stat().st_size != legacy['uncompressed_bytes'] or raw_sha256 != legacy['uncompressed_sha256']):
        raise RuntimeError('Uncompressed official base checksum differs')
    spec = importlib.util.spec_from_file_location('image_layout', source / 'packaging/muos/assemble-image.py')
    layout = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(layout)
    table = layout.partitions(raw)
    base.update({'uncompressed_bytes': raw.stat().st_size, 'uncompressed_sha256': raw_sha256,
                 'rootfs': {'partition': profile['root_partition'], **table[profile['root_partition']]},
                 'boot_resource': {'partition': profile['boot_partition'], **table[profile['boot_partition']]}})
    layout_path.write_text(json.dumps(base, indent=2) + '\n')
    rootfs = cache / 'native-rootfs.img'
    with raw.open('rb') as reader, rootfs.open('wb') as writer:
        reader.seek(base['rootfs']['offset'])
        remaining = base['rootfs']['bytes']
        while remaining:
            block = reader.read(min(8 * 1048576, remaining))
            if not block:
                raise RuntimeError('Truncated base rootfs')
            writer.write(block)
            remaining -= len(block)
    spec = importlib.util.spec_from_file_location('native_sdk', source / 'packaging/muos/prepare-native-sdk.py')
    helper = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(helper)
    helper.prepare(source, rootfs, cache / 'native-sdk-work', cache / 'native-media-sdk.tar.gz',
                   strict=profile['id'] == 'rg40xxh', base_sha256=base['sha256'], target=profile['name'])
    rootfs.unlink()
    pins = json.loads((source / 'packaging/muos/player.lock.json').read_text())
    for key, item in pins.items():
        if not isinstance(item, dict) or 'url' not in item:
            continue
        destination = cache / item.get('filename', 'waf-' + item['version'])
        if not destination.exists():
            temporary = destination.with_suffix(destination.suffix + '.partial')
            with urllib.request.urlopen(item['url'], timeout=60) as reader, temporary.open('wb') as writer:
                shutil.copyfileobj(reader, writer)
            temporary.rename(destination)
        if digest(destination) != item['sha256']:
            raise RuntimeError('Pinned player source checksum differs: ' + key)
    print('Verified clean base, native ABI and player sources.', flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--cache', type=Path, required=True)
    parser.add_argument('--device', default='rg40xxh')
    parser.add_argument('--archive', type=Path)
    args = parser.parse_args()
    prepare(args.source.resolve(), args.cache.resolve(), args.device, args.archive.resolve() if args.archive else None)
