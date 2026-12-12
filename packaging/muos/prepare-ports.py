#!/usr/bin/env python3
"""Fetch pinned port sources and the checksummed SM64/Dusklight engine bundle."""
import argparse
import hashlib
import json
from pathlib import Path
import subprocess


def prepare(source, cache):
    lock = json.loads((source / 'packaging/muos/ports.lock.json').read_text())
    bundle = cache / 'pi-runtime-pinned'
    marker = bundle / '.verified-lock'
    expected = hashlib.sha256((source / lock['bundleLock']).read_bytes()).hexdigest()
    if not marker.exists() or marker.read_text() != expected:
        subprocess.run(['bash', str(source / 'scripts/fetch-pi-runtime-bundle.sh'), str(bundle)], check=True)
        marker.write_text(expected)
    for name, record in lock['ports'].items():
        if 'bundleBinarySha256' in record:
            binary = bundle / 'ports' / name / ('sm64coopdx' if name == 'sm64coopdx' else 'dusklight-bin')
            if hashlib.sha256(binary.read_bytes()).hexdigest() != record['bundleBinarySha256']:
                raise RuntimeError('Bundled port checksum differs: ' + name)
            continue
        repo = cache / 'ports-sources' / name
        if not repo.exists():
            subprocess.run(['git', 'clone', '--filter=blob:none', '--no-checkout', record['repository'], str(repo)], check=True)
            subprocess.run(['git', '-C', str(repo), 'checkout', '--detach', record['revision']], check=True)
            subprocess.run(['git', '-C', str(repo), 'submodule', 'update', '--init', '--recursive', '--depth', '1'], check=True)
        if subprocess.check_output(['git', '-C', str(repo), 'rev-parse', 'HEAD'], text=True).strip() != record['revision']:
            raise RuntimeError('Port source revision differs: ' + name)
        subprocess.run(['git', '-C', str(repo), 'diff', '--quiet', 'HEAD'], check=True)
        modules = subprocess.check_output(['git', '-C', str(repo), 'submodule', 'status', '--recursive'], text=True)
        if any(line and line[0] != ' ' for line in modules.splitlines()):
            raise RuntimeError('Port submodule revision differs: ' + name)
    print('Verified pinned handheld port sources and engine bundle.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--cache', type=Path, required=True)
    args = parser.parse_args()
    prepare(args.source.resolve(), args.cache.resolve())
