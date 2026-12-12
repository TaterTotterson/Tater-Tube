#!/usr/bin/env python3
"""Reuse verified native runtimes from a previous complete handheld OTA package."""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import shutil
import zipfile

SPEC = importlib.util.spec_from_file_location('ota', Path(__file__).with_name('ota-update.py'))
ota = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(ota)


def prepare(package, expected, output, target=None, firmware_build=None):
    digest = hashlib.sha256()
    with package.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''): digest.update(block)
    if digest.hexdigest() != expected: raise ValueError('Runtime package checksum mismatch')
    with zipfile.ZipFile(package) as archive:
        files, checksums, _ = ota.package_files(archive)
        info = json.loads(archive.read(files['build-info.json']))
        if (info['ota']['target'] != (target or ota.TARGET)
                or info['ota']['firmware_build'] != (firmware_build or ota.BUILD)):
            raise ValueError('Native runtimes belong to a different device or firmware')
        if output.exists(): shutil.rmtree(output)
        features = output / 'features'
        features.mkdir(parents=True)
        for name, item in files.items():
            if name.startswith('player/'):
                target = output / name
            elif any(name.startswith('usr/share/240mp/vendor/' + group + '/') for group in ('handheld', 'moonlight-sdl', 'ports')):
                target = features / name.removeprefix('usr/share/240mp/vendor/')
            else:
                continue
            target.parent.mkdir(parents=True, exist_ok=True)
            digest = hashlib.sha256()
            with archive.open(item) as stream, target.open('wb') as destination:
                while True:
                    block = stream.read(1024 * 1024)
                    if not block: break
                    destination.write(block); digest.update(block)
            if digest.hexdigest() != checksums[name]: raise ValueError('Native runtime checksum mismatch: ' + name)
            target.chmod(0o755 if (item.external_attr >> 16) & 0o111 else 0o644)
        (features / 'build-info.json').write_text(json.dumps(info['module_runtimes'], indent=2) + '\n')
    lines = []
    for path in sorted(features.rglob('*')):
        if not path.is_file(): continue
        digest = hashlib.sha256()
        with path.open('rb') as stream:
            for block in iter(lambda: stream.read(1024 * 1024), b''): digest.update(block)
        lines.append(f'{digest.hexdigest()}  {path.relative_to(features).as_posix()}\n')
    (features / 'SHA256SUMS').write_text(''.join(lines))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--package', type=Path, required=True)
    parser.add_argument('--sha256', required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--target')
    parser.add_argument('--firmware-build')
    args = parser.parse_args()
    prepare(args.package, args.sha256, args.output, args.target, args.firmware_build)
