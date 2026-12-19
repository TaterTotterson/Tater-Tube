#!/usr/bin/env python3
"""Create the final legacy Steam release assets from verified Retro 2.0.0 files."""
import argparse
import hashlib
import json
from pathlib import Path
import shutil
import subprocess
import tempfile

REPO = 'TaterTotterson/Tater-Tube-Retro'
TAG = 'v2.0.0'
ARCHIVE = f'Tater-Tube-Steam-{TAG}-linux-x86_64.tar.zst'
FILES = (ARCHIVE, 'Tater-Tube-Steam-Artwork.tar.gz',
         'Install-Tater-Tube.desktop', 'install-steam-deck.sh', 'steam-update-manifest.json')


def digest(path):
    with path.open('rb') as stream:
        h = hashlib.sha256()
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            h.update(block)
        return h.hexdigest()


def prepare(source, output):
    # 1.9.9 looks up update-manifest.json, then runs its own bundled installer.
    # That installer reads SHA256SUMS.txt and both archives from the old repo.
    pairs = [line.split('  ', 1) for line in (source / 'SHA256SUMS.txt').read_text().splitlines()]
    sums = {name: value for value, name in pairs}
    if len(sums) != len(pairs):
        raise ValueError('Duplicate release files')
    for name in FILES:
        if digest(source / name) != sums.get(name):
            raise ValueError('Incorrect checksum for ' + name)
    manifest = json.loads((source / FILES[-1]).read_text())
    repo = 'https://github.com/' + REPO
    if (manifest.get('target') != 'linux-x86_64' or manifest.get('version') != TAG
            or manifest.get('app_version') != TAG[1:]
            or manifest.get('binary_archive') != f'{repo}/releases/download/{TAG}/{ARCHIVE}'
            or manifest.get('binary_sha256') != sums[ARCHIVE]
            or manifest.get('binary_bytes') != (source / ARCHIVE).stat().st_size
            or manifest.get('manifest_url') != repo + '/releases/latest/download/steam-update-manifest.json'):
        raise ValueError('Expected the Retro 2.0.0 Steam manifest')
    output.mkdir(parents=True, exist_ok=False)
    entries = []
    for name in FILES:
        dest = output / ('update-manifest.json' if name == FILES[-1] else name)
        shutil.copyfile(source / name, dest)
        if digest(dest) != sums[name]:
            raise ValueError('Copied file differs from release')
        entries.append(f'{sums[name]}  {dest.name}\n')
    (output / 'SHA256SUMS.txt').write_text(''.join(entries))


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, help='Use an offline directory of verified release files')
    parser.add_argument('--output', type=Path, required=True, help='New directory to create')
    args = parser.parse_args()
    if args.source:
        prepare(args.source, args.output)
    else:
        with tempfile.TemporaryDirectory() as tmp:
            status = json.loads(subprocess.check_output([
                'gh', 'release', 'view', TAG, '--repo', REPO, '--json', 'isDraft,isPrerelease']))
            if status['isDraft'] or status['isPrerelease']:
                raise SystemExit('Wait for the published stable Retro release.')
            cmd = ['gh', 'release', 'download', TAG, '--repo', REPO, '--dir', tmp]
            for name in (*FILES, 'SHA256SUMS.txt'):
                cmd.extend(['--pattern', name])
            subprocess.run(cmd, check=True)
            prepare(Path(tmp), args.output)
    print('Prepared verified migration files in', args.output)
