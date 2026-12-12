#!/usr/bin/env python3
"""Join a release image's downloaded parts, checking every SHA-256 before flashing.

Usage: python3 join-images.py Tater-Tube-....img.gz.parts.json
Put the JSON file and all its numbered parts in the same directory.
"""
import argparse
import hashlib
import json
from pathlib import Path
import re


def filename(value):
    if not isinstance(value, str) or not re.fullmatch(r'[A-Za-z0-9][A-Za-z0-9_.-]*', value):
        raise ValueError('Invalid image filename')
    return value


def join(manifest_path):
    metadata = json.loads(manifest_path.read_text())
    if metadata.get('schema_version') != 1:
        raise ValueError('Unknown split image format')
    target = manifest_path.parent / filename(metadata['filename'])
    if not (target.name.endswith('.img.gz') or target.name.endswith('.img.xz')):
        raise ValueError('Expected a compressed SD image')
    parts = metadata['parts']
    if not parts or len(parts) > 1000:
        raise ValueError('Invalid number of parts')
    for index, part in enumerate(parts, 1):
        if filename(part['filename']) != f'{target.name}.part{index:03d}':
            raise ValueError('Image parts are missing or out of order')
    temporary = target.with_name(target.name + '.joining')
    # Exclusive creation prevents overwriting an existing download or symlink.
    if target.exists():
        raise FileExistsError('Image already exists: ' + str(target))
    created = False
    try:
        with temporary.open('xb') as output:
            created = True
            complete, total = hashlib.sha256(), 0
            for part in parts:
                path = manifest_path.parent / part['filename']
                print('Checking and joining ' + path.name, flush=True)
                checksum, size = hashlib.sha256(), 0
                with path.open('rb') as source:
                    for block in iter(lambda: source.read(8 * 1024**2), b''):
                        checksum.update(block)
                        complete.update(block)
                        size += len(block)
                        output.write(block)
                if size != part['bytes'] or checksum.hexdigest() != part['sha256']:
                    raise ValueError('Part checksum/size mismatch: ' + path.name)
                total += size
            if total != metadata['bytes'] or complete.hexdigest() != metadata['sha256']:
                raise ValueError('Complete image checksum/size mismatch')
        if target.exists():
            raise FileExistsError('Image already exists: ' + str(target))
        temporary.rename(target)
        print('Verified image ready to flash: ' + str(target))
        return target
    finally:
        if created:
            temporary.unlink(missing_ok=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('manifest', type=Path)
    join(parser.parse_args().manifest.resolve())
