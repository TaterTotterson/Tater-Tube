#!/usr/bin/env python3
"""Build a private Lua-enabled mpv against the measured muOS media ABI."""

import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tarfile


def run(*args, **kwargs):
    print('+', ' '.join(map(str, args)), flush=True)
    return subprocess.run(list(map(str, args)), check=True, **kwargs)


def sha256(path):
    digest = hashlib.sha256()
    with Path(path).open('rb') as stream:
        for block in iter(lambda: stream.read(1048576), b''):
            digest.update(block)
    return digest.hexdigest()


def unpack(archive_path, destination):
    if destination.exists():
        return
    destination.mkdir(parents=True)
    with tarfile.open(archive_path) as archive:
        for member in archive.getmembers():
            parts = Path(member.name).parts
            if len(parts) < 2:
                continue
            if member.issym() or member.islnk() or '..' in parts:
                raise RuntimeError('Unexpected source archive link/path')
            member.name = '/'.join(parts[1:])
            archive.extract(member, destination)


def build(source, cache, work, output):
    lock = json.loads((source / 'packaging/muos/player.lock.json').read_text())
    for key in ('mpv', 'ffmpeg_headers'):
        item = lock[key]
        if sha256(cache / item['filename']) != item['sha256']:
            raise RuntimeError(f'Pinned source checksum differs: {key}')
    work.mkdir(parents=True, exist_ok=True)
    output.mkdir(parents=True, exist_ok=True)
    native = work / 'native'
    native.mkdir(exist_ok=True)
    sdk = cache / 'native-media-sdk.tar.gz'
    with tarfile.open(sdk) as archive:
        for member in archive.getmembers():
            if member.name.startswith('/') or '..' in Path(member.name).parts:
                raise RuntimeError('Unexpected native SDK path')
            if member.issym() or member.islnk():
                raise RuntimeError('Native SDK must contain dereferenced files')
        archive.extractall(native)
    abi_path = cache / 'native-media-abi.json'
    if not abi_path.exists():
        abi_path = source / 'packaging/muos/native-media-abi.json'
    measured_abi = json.loads(abi_path.read_text())
    expected_abi = measured_abi['libraries']
    if json.loads((native / 'libraries.json').read_text()) != expected_abi:
        raise RuntimeError('Native media SDK manifest differs from the pinned base ABI')
    for name, record in expected_abi.items():
        if sha256(native / 'lib' / name) != record['sha256']:
            raise RuntimeError('Native SDK library checksum differs: ' + name)

    ffmpeg = work / 'ffmpeg'
    unpack(cache / lock['ffmpeg_headers']['filename'], ffmpeg)
    run('./configure', '--disable-everything', '--disable-programs',
        '--disable-doc', '--disable-x86asm', '--disable-autodetect',
        '--enable-pic', f'--prefix={native}', cwd=ffmpeg)
    run('make', 'install-headers', cwd=ffmpeg)
    # The native full FFmpeg build has LZO enabled; the headers-only configure
    # omits its conditional public header unless it is copied explicitly.
    shutil.copyfile(ffmpeg / 'libavutil/lzo.h', native / 'include/libavutil/lzo.h')
    pc = native / 'lib/pkgconfig'
    pc.mkdir(parents=True, exist_ok=True)
    versions = {
        'libavutil': '56.70.100', 'libavcodec': '58.134.100',
        'libavformat': '58.76.100', 'libavfilter': '7.110.100',
        'libavdevice': '58.13.100', 'libswscale': '5.9.100',
        'libswresample': '3.9.100',
    }
    for name, version in versions.items():
        (pc / (name + '.pc')).write_text(
            f'prefix={native}\nlibdir=${{prefix}}/lib\nincludedir=${{prefix}}/include\n\n'
            f'Name: {name}\nDescription: measured muOS native ABI\nVersion: {version}\n'
            f'Libs: -L${{libdir}} -l{name[3:]}\nCflags: -I${{includedir}}\n')

    mpv = work / 'mpv'
    unpack(cache / lock['mpv']['filename'], mpv)
    # Cache the upstream-pinned waf so subsequent builds can work offline.
    cached_waf = cache / ('waf-' + lock['waf']['version'])
    if cached_waf.exists():
        if sha256(cached_waf) != lock['waf']['sha256']:
            raise RuntimeError('Pinned waf checksum differs')
        shutil.copyfile(cached_waf, mpv / 'waf')
    else:
        run(sys.executable, 'bootstrap.py', cwd=mpv)
    if sha256(mpv / 'waf') != lock['waf']['sha256']:
        raise RuntimeError('Bootstrapped waf checksum differs')
    env = {**os.environ, 'PKG_CONFIG_PATH': str(pc),
           'CFLAGS': '-I/opt/muos-compat/include',
           'LDFLAGS': f'-L{native}/lib -Wl,-rpath-link,{native}/lib'}
    options = [
        '--enable-cplayer', '--disable-libmpv-shared', '--disable-libmpv-static',
        '--lua=luajit', '--enable-sdl2', '--enable-sdl2-video', '--enable-alsa',
        '--disable-gl', '--disable-libplacebo', '--disable-vulkan',
        '--disable-x11', '--disable-wayland', '--disable-drm',
        '--disable-javascript', '--disable-libarchive', '--disable-pulse',
        '--disable-jack', '--disable-manpage-build', '--disable-html-build',
    ]
    run(sys.executable, 'waf', 'configure', '--prefix=/usr', *options, cwd=mpv, env=env)
    run(sys.executable, 'waf', 'build', '-j2', cwd=mpv, env=env)

    root = output / 'runtime'
    (root / 'bin').mkdir(parents=True, exist_ok=True)
    (root / 'lib').mkdir(exist_ok=True)
    shutil.copyfile(mpv / 'build/mpv', root / 'bin/mpv.bin')
    (root / 'bin/mpv.bin').chmod(0o755)
    lua = Path('/usr/lib/aarch64-linux-gnu/libluajit-5.1.so.2').resolve()
    shutil.copyfile(lua, root / 'lib/libluajit-5.1.so.2')
    # Preserve target media/driver SONAMEs; carry only additional SDK libraries
    # such as LuaJIT, JPEG 62 and charset detection in this process's runtime.
    native_sonames = set()
    for library in (native / 'lib').iterdir():
        if not library.is_file():
            continue
        info = subprocess.check_output(['readelf', '-d', str(library)], text=True)
        native_sonames.update(re.findall(r'SONAME.*\[(.*?)\]', info))
    system = ('ld-linux', 'libc.so', 'libm.so', 'libpthread.so', 'libdl.so',
              'librt.so', 'libresolv.so')
    queue = [root / 'bin/mpv.bin', root / 'lib/libluajit-5.1.so.2']
    private = {}
    while queue:
        library = queue.pop()
        info = subprocess.check_output(['readelf', '-d', str(library)], text=True)
        mappings = subprocess.check_output(
            ['ldd', str(library)], text=True,
            env={**os.environ, 'LD_LIBRARY_PATH': str(native / 'lib')})
        resolved = dict(re.findall(r'^\s*(\S+) => (\S+) \(', mappings, re.M))
        for name in re.findall(r'NEEDED.*\[(.*?)\]', info):
            if name in native_sonames or name.startswith(system) or name in private:
                continue
            if name not in resolved:
                raise RuntimeError('Unresolved private player dependency: ' + name)
            dependency = Path(resolved[name]).resolve()
            destination = root / 'lib' / name
            if destination.resolve() != dependency:
                shutil.copyfile(dependency, destination)
            private[name] = {'source': str(dependency), 'sha256': sha256(destination)}
            queue.append(destination)
    wrapper = root / 'bin/mpv'
    wrapper.write_text('''#!/bin/sh
set -e
HERE=$(CDPATH= cd -- "$(dirname -- "$0")/.." && pwd)
exec /lib/ld-linux-aarch64.so.1 --library-path "$HERE/lib" "$HERE/bin/mpv.bin" "$@"
''')
    wrapper.chmod(0o755)
    notices = root / 'licenses'
    notices.mkdir(exist_ok=True)
    shutil.copyfile(mpv / 'Copyright', notices / 'mpv-Copyright')
    shutil.copyfile(mpv / 'LICENSE.GPL', notices / 'mpv-GPL')
    shutil.copyfile(Path('/usr/share/doc/libluajit-5.1-2/copyright'), notices / 'LuaJIT.txt')
    shutil.copyfile(source / 'packaging/muos/player.lock.json', root / 'sources.json')
    shutil.copyfile(source / 'packaging/muos/Dockerfile.player', root / 'Dockerfile')
    (root / 'native-libraries.json').write_bytes((native / 'libraries.json').read_bytes())
    (root / 'private-libraries.json').write_text(json.dumps(private, indent=2) + '\n')
    for library in private.values():
        lookup = subprocess.run(['dpkg-query', '-S', library['source']],
                                capture_output=True, text=True)
        if lookup.returncode == 0:
            for row in lookup.stdout.splitlines():
                package = row.rsplit(': ', 1)[0].split(':')[0]
                copyright_file = Path('/usr/share/doc') / package / 'copyright'
                if copyright_file.is_file():
                    shutil.copyfile(copyright_file, notices / (package + '.txt'))
    metadata = {'target': measured_abi['target'], 'mpv_revision': lock['mpv']['revision'],
                'features': ['LuaJIT', 'SDL2 video', 'ALSA', 'libass'],
                'binary_sha256': sha256(root / 'bin/mpv.bin'),
                'native_sdk_sha256': sha256(sdk),
                'device_startup_test': 'pending'}
    (output / 'build-info.json').write_text(json.dumps(metadata, indent=2) + '\n')
    print('Built private muOS player:', root, flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('source', 'cache', 'work', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    args = parser.parse_args()
    build(args.source.resolve(), args.cache.resolve(), args.work.resolve(), args.output.resolve())
