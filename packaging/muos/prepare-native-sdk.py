#!/usr/bin/env python3
"""Recover checksum-pinned native media libraries from the clean base rootfs."""

import argparse
import hashlib
import io
import json
from pathlib import Path
import re
import posixpath
import subprocess
import tarfile


def prepare(source, rootfs, work, output, strict=True, base_sha256=None, target=None):
    reference = json.loads((source / 'packaging/muos/native-media-abi.json').read_text())
    actual = {}
    work.mkdir(parents=True, exist_ok=True)
    output.parent.mkdir(parents=True, exist_ok=True)
    listing = subprocess.check_output(['debugfs', '-R', 'ls -p /usr/lib', str(rootfs)],
                                      text=True, stderr=subprocess.DEVNULL)
    regular = {row.split('/')[5] for row in listing.splitlines()
               if len(row.split('/')) > 6 and row.split('/')[2].startswith('100')}
    required = {'libavutil.so', 'libavcodec.so', 'libavformat.so', 'libavfilter.so',
                'libavdevice.so', 'libswscale.so', 'libswresample.so', 'libSDL2.so',
                'libass.so', 'libasound.so.2'}
    def resolve_native(name):
        path = '/usr/lib/' + name
        for _ in range(16):
            details = subprocess.check_output(['debugfs', '-R', 'stat "' + path + '"', str(rootfs)],
                                               text=True, stderr=subprocess.DEVNULL)
            link = re.search(r'Fast link dest: "([^"]+)"', details)
            if not link:
                if 'Type: regular' not in details:
                    raise RuntimeError('Missing native dependency: ' + name)
                return path
            path = posixpath.normpath(posixpath.join(posixpath.dirname(path), link[1]))
            if not re.fullmatch(r'/[A-Za-z0-9_.+/-]+', path):
                raise RuntimeError('Invalid native dependency link')
        raise RuntimeError('Native dependency link loop: ' + name)
    with tarfile.open(output, 'w:gz') as archive:
        for name, item in reference['libraries'].items():
            native_path = item['path']
            if Path(native_path).name not in regular and not strict:
                stem, version = Path(native_path).name.split('.so.', 1)
                soname = stem + '.so.' + version.split('.')[0]
                candidates = [entry for entry in regular if entry == soname or entry.startswith(soname + '.')]
                if not candidates:
                    if name in required:
                        raise RuntimeError('Missing compatible native media library: ' + soname)
                    # These are dependencies of the original H700 library set.
                    # Other boards can build the same ABI without optional codecs
                    # or font features; the linker and native-root audit check the
                    # dependencies actually required by their libraries.
                    continue
                selected = max(candidates, key=lambda entry: tuple(int(n) for n in re.findall(r'\d+', entry)))
                native_path = '/usr/lib/' + selected
            library_path = work / name
            library_path.unlink(missing_ok=True)
            command = 'dump "' + native_path + '" "' + str(library_path) + '"'
            subprocess.run(['debugfs', '-R', command, str(rootfs)], check=True,
                           stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
            data = library_path.read_bytes()
            if data[:4] != b'\x7fELF':
                raise RuntimeError('Native media library is not an ELF file: ' + name)
            checksum = hashlib.sha256(data).hexdigest()
            if strict and checksum != item['sha256']:
                raise RuntimeError('Native media ABI mismatch: ' + name)
            actual[name] = {**item, 'path': native_path, 'sha256': checksum}
            info = tarfile.TarInfo('lib/' + name)
            info.mode = 0o755
            info.size = len(data)
            archive.addfile(info, io.BytesIO(data))
        # Resolve the actual board's dependency graph as well as the shared
        # FFmpeg ABI. For example Vita Pro SDL requires its native Rockchip RGA
        # library, while H700 font dependencies include optional Brotli codecs.
        queue = list(actual)
        system = ('ld-linux', 'libc.so', 'libm.so', 'libpthread.so', 'libdl.so',
                  'librt.so', 'libresolv.so', 'libstdc++.so', 'libgcc_s.so')
        while queue:
            current = queue.pop()
            dynamic = subprocess.check_output(['readelf', '-d', str(work / current)], text=True)
            for needed in re.findall(r'NEEDED.*\[(.*?)\]', dynamic):
                if needed in actual or needed.startswith(system):
                    continue
                if not re.fullmatch(r'[A-Za-z0-9_.+-]+', needed):
                    raise RuntimeError('Invalid native library dependency')
                native_path = resolve_native(needed)
                destination = work / needed
                subprocess.run(['debugfs', '-R', 'dump "' + native_path + '" "' + str(destination) + '"', str(rootfs)],
                               check=True, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
                data = destination.read_bytes()
                if data[:4] != b'\x7fELF':
                    raise RuntimeError('Native dependency is not an ELF file: ' + needed)
                actual[needed] = {'path': native_path, 'sha256': hashlib.sha256(data).hexdigest()}
                info = tarfile.TarInfo('lib/' + needed)
                info.mode = 0o755; info.size = len(data)
                archive.addfile(info, io.BytesIO(data))
                queue.append(needed)
        data = json.dumps(actual, indent=2).encode()
        info = tarfile.TarInfo('libraries.json')
        info.size = len(data)
        archive.addfile(info, io.BytesIO(data))
    output.with_name('native-media-abi.json').write_text(json.dumps({
        'base_sha256': base_sha256 or reference['base_sha256'], 'target': target or reference['target'],
        'libraries': actual}, indent=2) + '\n')
    print('Prepared', len(actual), 'native libraries from the verified clean rootfs.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('source', 'rootfs', 'work', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    args = parser.parse_args()
    prepare(args.source.resolve(), args.rootfs.resolve(), args.work.resolve(), args.output.resolve())
