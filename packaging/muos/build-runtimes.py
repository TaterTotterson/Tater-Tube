#!/usr/bin/env python3
"""Package YouTube, SMB/FUSE and private SDL Moonlight for the muOS ABI."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import zipfile


def sha256(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def build(source, cache, work, output):
    lock = json.loads((source / 'packaging/muos/runtime.lock.json').read_text())
    for item in lock['assets'].values():
        if sha256(cache / item['filename']) != item['sha256']:
            raise RuntimeError('Runtime download checksum differs: ' + item['filename'])
    work.mkdir(parents=True, exist_ok=True)
    moonlight_install = work / 'moonlight-install'
    stamp = work / 'moonlight-stamp.json'
    fingerprint = {'revision': lock['moonlight']['revision'],
                   'build_script': sha256(source / 'scripts/build-moonlight-sdl.sh')}
    if not (moonlight_install / 'bin/moonlight').is_file() or not stamp.exists() or json.loads(stamp.read_text()) != fingerprint:
        build_work = work / 'moonlight-build'
        if build_work.exists():
            shutil.rmtree(build_work)
        env = {**os.environ, 'MOONLIGHT_SOURCE_DIR': str(cache / 'moonlight-source'),
               'MOONLIGHT_BUILD_WORK_DIR': str(build_work), 'MOONLIGHT_KEEP_BUILD_DIR': '1',
               'MOONLIGHT_BUILD_JOBS': '2', 'CMAKE_GENERATOR': 'Ninja'}
        subprocess.run(['bash', str(source / 'scripts/build-moonlight-sdl.sh'), str(moonlight_install)],
                       env=env, check=True)
        stamp.write_text(json.dumps(fingerprint))

    if output.exists():
        shutil.rmtree(output)
    handheld = output / 'handheld'
    binary = handheld / 'bin'
    libexec = handheld / 'libexec'
    binary.mkdir(parents=True)
    libexec.mkdir()
    shutil.copyfile(cache / lock['assets']['yt-dlp']['filename'], libexec / 'yt-dlp.bin')
    shutil.copyfile(cache / lock['assets']['quickjs']['filename'], binary / 'qjs')
    with zipfile.ZipFile(cache / lock['assets']['rclone']['filename']) as archive:
        for name in ('rclone', 'README.txt'):
            entry = next(item for item in archive.namelist() if item.endswith('/' + name))
            target = binary / name if name == 'rclone' else handheld / name
            target.write_bytes(archive.read(entry))
    with zipfile.ZipFile(cache / lock['assets']['deno']['filename']) as archive:
        (binary / 'deno').write_bytes(archive.read('deno'))
    notices = handheld / 'licenses'
    notices.mkdir()
    for name in ('rclone-license', 'quickjs-license', 'yt-dlp-license', 'deno-license'):
        shutil.copyfile(cache / lock['assets'][name]['filename'], notices / (name + '.txt'))
    (binary / 'yt-dlp').write_text('''#!/bin/sh
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd) || exit 1
unset LD_PRELOAD LD_LIBRARY_PATH
exec "$HERE/../libexec/yt-dlp.bin" --js-runtimes "deno:$HERE/deno" --js-runtimes "quickjs:$HERE/qjs" "$@"
''')
    shutil.copyfile(source / 'packaging/muos/retro-mount.py', libexec / 'retro-mount')
    shutil.copyfile(source / 'packaging/muos/nas_dns.py', libexec / 'nas_dns.py')
    for path in [*binary.iterdir(), *libexec.iterdir()]:
        path.chmod(0o755)
    (handheld / 'sources.json').write_text(json.dumps(lock, indent=2) + '\n')

    moonlight = output / 'moonlight-sdl'
    shutil.copytree(moonlight_install, moonlight, symlinks=False)
    (moonlight / 'bin/moonlight').rename(moonlight / 'bin/moonlight.bin')
    queue = [moonlight / 'bin/moonlight.bin', *list((moonlight / 'lib').glob('*.so*'))]
    private = {}
    system = ('ld-linux', 'libc.so', 'libm.so', 'libpthread.so', 'libdl.so', 'librt.so',
              'libresolv.so', 'libSDL2', 'libEGL.so', 'libGLES', 'libmali', 'libMali')
    env = {**os.environ, 'LD_LIBRARY_PATH': str(moonlight / 'lib')}
    while queue:
        path = queue.pop()
        info = subprocess.check_output(['readelf', '-d', str(path)], text=True)
        mappings = subprocess.check_output(['ldd', str(path)], text=True, env=env)
        resolved = dict(re.findall(r'^\s*(\S+) => (\S+) \(', mappings, re.M))
        for name in re.findall(r'NEEDED.*\[(.*?)\]', info):
            if name.startswith(system) or name in private or (moonlight / 'lib' / name).exists():
                continue
            if name not in resolved:
                raise RuntimeError('Unresolved Moonlight dependency: ' + name)
            dependency = Path(resolved[name]).resolve()
            target = moonlight / 'lib' / name
            shutil.copyfile(dependency, target)
            private[name] = {'source': str(dependency), 'sha256': sha256(target)}
            queue.append(target)
    (moonlight / 'bin/moonlight').write_text('''#!/bin/sh
HERE=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd) || exit 1
exec /lib/ld-linux-aarch64.so.1 --library-path "$HERE/lib" "$HERE/bin/moonlight.bin" "$@"
''')
    (moonlight / 'bin/moonlight').chmod(0o755)
    shutil.copyfile(cache / 'moonlight-source/LICENSE', moonlight / 'LICENSE')
    (moonlight / 'private-libraries.json').write_text(json.dumps(private, indent=2) + '\n')
    notices = moonlight / 'licenses'
    notices.mkdir(exist_ok=True)
    for i, record in enumerate(private.values()):
        result = subprocess.run(['dpkg-query', '-S', record['source']], capture_output=True, text=True)
        if result.returncode == 0:
            package = result.stdout.split(': ', 1)[0].split(':', 1)[0]
            notice = Path('/usr/share/doc') / package / 'copyright'
            if notice.exists():
                shutil.copyfile(notice, notices / (package + '.txt'))
    (output / 'build-info.json').write_text(json.dumps({
        'runtimes': lock, 'private_moonlight_libraries': len(private),
        'native_sdl_preserved': True, 'live_tests': 'pending',
    }, indent=2) + '\n')
    files = sorted(p for p in output.rglob('*') if p.is_file())
    (output / 'SHA256SUMS').write_text(''.join(f'{sha256(p)}  {p.relative_to(output)}\n' for p in files))
    print('Packaged handheld runtimes:', output, flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('source', 'cache', 'work', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    args = parser.parse_args()
    build(args.source.resolve(), args.cache.resolve(), args.work.resolve(), args.output.resolve())
