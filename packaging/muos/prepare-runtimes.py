#!/usr/bin/env python3
"""Fetch checksum-pinned handheld runtimes and Moonlight's pinned source."""

import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
from pathlib import Path
import subprocess
import urllib.request


def prepare(source, cache):
    lock = json.loads((source / 'packaging/muos/runtime.lock.json').read_text())
    cache.mkdir(parents=True, exist_ok=True)

    def fetch(item):
        name, record = item
        path = cache / record['filename']
        if path.exists() and hashlib.sha256(path.read_bytes()).hexdigest() == record['sha256']:
            return
        temporary = path.with_name(path.name + '.partial')
        with urllib.request.urlopen(record['url'], timeout=60) as response, temporary.open('wb') as output:
            while block := response.read(1048576):
                output.write(block)
        if hashlib.sha256(temporary.read_bytes()).hexdigest() != record['sha256']:
            raise RuntimeError('Runtime checksum differs: ' + name)
        temporary.replace(path)

    with ThreadPoolExecutor(max_workers=3) as pool:
        list(pool.map(fetch, lock['assets'].items()))
    repo = cache / 'moonlight-source'
    moonlight = lock['moonlight']
    if not repo.exists():
        subprocess.run(['git', 'clone', '--no-checkout', moonlight['repository'], str(repo)], check=True)
        subprocess.run(['git', '-C', str(repo), 'checkout', moonlight['revision']], check=True)
        subprocess.run(['git', '-C', str(repo), 'submodule', 'update', '--init', '--recursive'], check=True)
    head = subprocess.check_output(['git', '-C', str(repo), 'rev-parse', 'HEAD'], text=True).strip()
    if head != moonlight['revision']:
        raise RuntimeError('Moonlight source revision differs')
    subprocess.run(['git', '-C', str(repo), 'diff', '--quiet', 'HEAD'], check=True)
    modules = subprocess.check_output(['git', '-C', str(repo), 'submodule', 'status', '--recursive'], text=True)
    if any(line and line[0] != ' ' for line in modules.splitlines()):
        raise RuntimeError('Moonlight submodule revision differs')
    print('Verified handheld runtime assets and pinned Moonlight source.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--cache', type=Path, required=True)
    args = parser.parse_args()
    prepare(args.source.resolve(), args.cache.resolve())
