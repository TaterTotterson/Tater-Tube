#!/usr/bin/env python3
"""Build/package six optional native engines for the pinned muOS fbdev ABI."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess

EXECUTABLES = {'sm64coopdx': 'sm64coopdx', 'shipwright': 'soh.elf',
               '2ship2harkinian': '2s2h.elf', 'starship': 'starship',
               'spaghettikart': 'Spaghettify', 'dusklight': 'dusklight'}
SYSTEM = ('ld-linux', 'libc.so', 'libm.so', 'libpthread.so', 'libdl.so',
          'librt.so', 'libresolv.so', 'libSDL2-2.0.so', 'libEGL.so',
          'libGLES', 'libmali', 'libMali')


def sha(path):
    return hashlib.sha256(path.read_bytes()).hexdigest()


def fingerprint(source, name, record):
    paths = [source / ('scripts/build-' + name + '-port.sh'), source / 'packaging/muos/Dockerfile.ports']
    paths += sorted((source / 'packaging/ports' / name).glob('*.patch'))
    return {'pin': record, 'gles': True,
            'inputs': {str(p.relative_to(source)): sha(p) for p in paths}}


def dependencies(engine):
    lib = engine / 'lib'
    # The Pi bundle's driver stack must never override muOS. Re-resolve generic
    # dependencies in this SDK; retain an original library only if SDK lacks it.
    original = engine / '.original-lib'
    if lib.exists():
        lib.rename(original)
    lib.mkdir()
    queue = [p for p in engine.rglob('*') if p.is_file() and original not in p.parents
             and p.open('rb').read(4) == b'\x7fELF']
    records = {}
    while queue:
        binary = queue.pop()
        dynamic = subprocess.check_output(['readelf', '-d', str(binary)], text=True)
        if re.search(r'NEEDED.*\[lib(?:GL\.so|GLX|OpenGL)', dynamic):
            raise RuntimeError('Desktop OpenGL dependency in handheld port: ' + str(binary))
        linked = subprocess.run(['ldd', str(binary)], capture_output=True, text=True)
        resolved = dict(re.findall(r'^\s*(\S+) => (\S+) \(', linked.stdout, re.M))
        for name in re.findall(r'NEEDED.*\[(.*?)\]', dynamic):
            if name.startswith(SYSTEM) or (lib / name).exists():
                continue
            path = Path(resolved[name]) if name in resolved else original / name
            if not path.is_file():
                raise RuntimeError('Unresolved port dependency: ' + name)
            target = lib / name
            shutil.copyfile(path.resolve(), target)
            records[name] = {'source': str(path.resolve()), 'sha256': sha(target)}
            queue.append(target)
    if original.exists():
        shutil.rmtree(original)
    notices = engine / 'LICENSES'
    notices.mkdir(exist_ok=True)
    for item in records.values():
        package = subprocess.run(['dpkg-query', '-S', item['source']], capture_output=True, text=True)
        if package.returncode == 0:
            name = package.stdout.split(': ', 1)[0].split(':', 1)[0]
            notice = Path('/usr/share/doc') / name / 'copyright'
            if notice.is_file():
                shutil.copyfile(notice, notices / (name + '.txt'))
    (engine / 'private-libraries.json').write_text(json.dumps(records, indent=2) + '\n')


def build(source, cache, work, engines, output, ids=None):
    lock = json.loads((source / 'packaging/muos/ports.lock.json').read_text())
    selected = ids or list(lock['ports'])
    engines.mkdir(parents=True, exist_ok=True)
    def compile_port(name):
        record = lock['ports'][name]
        if 'bundleBinarySha256' in record:
            return
        target = engines / name
        stamp = engines / (name + '-stamp.json')
        wanted = fingerprint(source, name, record)
        if (target / EXECUTABLES[name]).exists() and stamp.exists() and json.loads(stamp.read_text()) == wanted:
            return
        text = (source / ('scripts/build-' + name + '-port.sh')).read_text()
        prefix = re.search(r'BUILD_ROOT="\$\{(\w+)_BUILD_ROOT:', text)[1]
        env = {**os.environ, 'TATER_PORT_SOURCE_DIR': str(cache / 'ports-sources' / name),
               'TATER_PORT_USE_OPENGLES': 'ON', prefix + '_BUILD_ROOT': str(work / name),
               prefix + '_BUILD_JOBS': '2'}
        with (engines / (name + '-build.log')).open('w') as log:
            subprocess.run(['bash', str(source / ('scripts/build-' + name + '-port.sh')), str(target)],
                           env=env, stdout=log, stderr=subprocess.STDOUT, check=True)
        stamp.write_text(json.dumps(wanted, indent=2) + '\n')
    with ThreadPoolExecutor(max_workers=2) as pool:
        list(pool.map(compile_port, selected))
    ports = output / 'ports'
    ports.mkdir(parents=True, exist_ok=True)
    for name in selected:
        record = lock['ports'][name]
        original = (cache / 'pi-runtime-pinned/ports' / name if 'bundleBinarySha256' in record else engines / name)
        if 'bundleBinarySha256' in record:
            binary = original / ('sm64coopdx' if name == 'sm64coopdx' else 'dusklight-bin')
            if sha(binary) != record['bundleBinarySha256']:
                raise RuntimeError('Pinned port binary differs: ' + name)
        target = ports / name
        if target.exists():
            shutil.rmtree(target)
        shutil.copytree(original, target, symlinks=False)
        if name in ('starship', 'spaghettikart'):
            config = target / 'config.yml'
            text = config.read_text().replace('logging: INFO', 'logging: WARN')
            if name == 'spaghettikart' and 'logging:' not in text:
                text = text.replace('  config:\n', '  config:\n    logging: WARN\n')
            config.write_text(text)
        game_archives = {'sf64.o2r', 'mk64.o2r', 'oot.o2r', 'oot-mq.o2r', 'mm.o2r', 'mm.otr'}
        for path in target.rglob('*'):
            if path.is_file() and (path.name.lower() in game_archives
                                   or path.name.lower().startswith('baserom')
                                   or path.suffix.lower() in ('.z64', '.n64', '.v64', '.iso', '.rvz', '.gcm')):
                raise RuntimeError('Refusing original or extracted game data: ' + str(path))
        dependencies(target)
        executable = EXECUTABLES[name]
        (target / executable).rename(target / (executable + '.native'))
        (target / executable).write_text('''#!/bin/sh
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd) || exit 1
exec python3 "$HERE/../launch.py" "$HERE/EXECUTABLE.native" "$@"
'''.replace('EXECUTABLE', executable))
        (target / executable).chmod(0o755)
        with (target / 'SOURCE.txt').open('a') as note:
            note.write('\nmuOS RG40XX H: native Mali GLES/SDL, conservative resolution; experimental.\n')
    shutil.copyfile(source / 'packaging/muos/port-launch.py', ports / 'launch.py')
    subprocess.run(['cc', '-O2', '-fPIC', '-shared', str(source / 'packaging/muos/egl-framebuffer.c'),
                    '-o', str(ports / 'libtater-egl-fb.so'), '-lGLESv2', '-ldl', '-lpthread'], check=True)
    (ports / 'sources.json').write_text(json.dumps(lock, indent=2) + '\n')
    info_path = output / 'build-info.json'
    info = json.loads(info_path.read_text()) if info_path.exists() else {}
    installed = [name for name, executable in EXECUTABLES.items()
                 if (ports / name / executable).is_file()]
    info['game_ports'] = {'engines': installed, 'experimental': True,
                          'native_sdl_preserved': True, 'original_game_data_included': False}
    info_path.write_text(json.dumps(info, indent=2) + '\n')
    sums = output / 'SHA256SUMS'
    sums.write_text(''.join(f'{sha(p)}  {p.relative_to(output)}\n'
                           for p in sorted(output.rglob('*')) if p.is_file() and p != sums))
    print('Packaged handheld port engines:', ', '.join(selected), flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('source', 'cache', 'work', 'engines', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--ids', nargs='+')
    args = parser.parse_args()
    build(args.source.resolve(), args.cache.resolve(), args.work.resolve(),
          args.engines.resolve(), args.output.resolve(), args.ids)
