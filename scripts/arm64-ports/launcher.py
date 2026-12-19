#!/usr/bin/env python3
"""Install pinned ARM64 ports on first play. The game always comes from the user's library."""
import hashlib
import http.client
import json
import os
from pathlib import Path
import runpy
import shutil
import subprocess
import sys
import time
import urllib.error
import urllib.request
import zipfile


LOCK = Path(__file__).with_name('engines.json')
BLOCK = 256 * 1024
RESERVE = 64 * 1024 * 1024
# RHH-Ports publishes this checksum for the generated data, not the source ROM.
ZELDA_DATA_SHA = '0fe2e4bd75d70f06fb9a74cd3a9cb336c838149b831b56e8792114a89292c793'


class PortError(Exception):
    pass


def report(*values):
    print(*values, flush=True)


def destination(root, name):
    path = root / name
    if (not name or Path(name).is_absolute() or '..' in Path(name).parts
            or path.is_symlink() or not path.resolve().is_relative_to(root.resolve())):
        raise PortError('UNSAFE PORT INSTALL PATH')
    path.parent.mkdir(parents=True, exist_ok=True)
    return path


def digest(path):
    sha = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(BLOCK), b''):
            sha.update(block)
    return sha.hexdigest()


def verified(path, sha):
    return path.is_file() and digest(path) == sha


def write_file(path, stream, sha, size, progress=None):
    # The input may be a network stream or a member of a verified archive.
    # Interrupted downloads never replace the last complete file.
    part = path.with_name(path.name + '.tater-part')
    part.unlink(missing_ok=True)
    try:
        done = 0
        value = hashlib.sha256()
        with part.open('xb') as output:
            while True:
                block = stream.read(BLOCK)
                if not block:
                    break
                done += len(block)
                if done > size:
                    raise PortError('PORT DOWNLOAD EXCEEDED EXPECTED SIZE')
                output.write(block)
                value.update(block)
                if progress:
                    progress(done)
        if done != size or value.hexdigest() != sha:
            raise PortError('PORT DOWNLOAD FAILED VERIFICATION. TRY AGAIN')
        part.replace(path)
    finally:
        part.unlink(missing_ok=True)


def download(item, path, progress):
    for attempt in range(3):
        try:
            with urllib.request.urlopen(item['url'], timeout=25) as response:
                if not response.geturl().startswith('https://'):
                    raise PortError('PORT DOWNLOAD REQUIRES HTTPS')
                write_file(path, response, item['sha256'], item['bytes'], progress)
            return
        except (urllib.error.URLError, http.client.HTTPException, TimeoutError, ConnectionError):
            if attempt == 2:
                raise PortError('PORT DOWNLOAD FAILED. CHECK WI-FI AND TRY AGAIN') from None
            time.sleep(attempt + 1)


def make_executable(path):
    # Some removable filesystems report X_OK even with no execute bits set.
    if not path.stat().st_mode & 0o111:
        path.chmod(0o755)
    if not os.access(path, os.X_OK):
        raise PortError('PORT STORAGE DOES NOT ALLOW EXECUTABLES')


def install(root, engine):
    pending = []
    for item in engine['files']:
        targets = item.get('members', {item['name']: item['sha256']})
        if not all(verified(destination(root, name), sha) for name, sha in targets.items()):
            pending.append(item)
    total = sum(item['bytes'] for item in pending)
    if total and shutil.disk_usage(root).free < total * 2 + RESERVE:
        raise PortError('NOT ENOUGH FREE SPACE TO INSTALL THE PORT')
    done = 0
    for item in pending:
        path = destination(root, item['name'])
        report('DOWNLOAD', done, total)
        download(item, path, lambda count: report('DOWNLOAD', done + count, total))
        done += item['bytes']
        if 'members' in item:
            # Only the port executable, support files and notices are installed.
            # Never run the upstream installer, system tweaks or auto-updater.
            with zipfile.ZipFile(path) as archive:
                for name, sha in item['members'].items():
                    info = archive.getinfo('halo/' + name)
                    with archive.open(info) as stream:
                        write_file(destination(root, name), stream, sha, info.file_size)
            path.unlink()
    make_executable(destination(root, engine['executable']))
    report('PREPARE')


def seed(root, name, contents):
    target = destination(root, name)
    if not target.exists():
        target.write_text(contents)


def prepare_harbour(root, port):
    # This archive contains extraction descriptors. The game-specific .o2r
    # is produced locally by the engine from the staged .z64 file.
    archive = root / 'assets.zip'
    stamp = destination(root, '.extraction-tools')
    version = digest(archive)
    if not stamp.exists() or stamp.read_text() != version or not (root / 'assets/yaml').is_dir():
        with zipfile.ZipFile(archive) as assets:
            for info in assets.infolist():
                if info.is_dir():
                    continue
                if not info.filename.startswith('assets/'):
                    raise PortError('INVALID PORT EXTRACTOR')
                target = destination(root, info.filename)
                with assets.open(info) as src, target.open('wb') as dst:
                    shutil.copyfileobj(src, dst)
        stamp.write_text(version)
    name = port + '.cfg.json'
    config = json.loads((root / 'defaults' / name).read_text())
    config['Window'].update({'Width': 640, 'Height': 480, 'Fullscreen': {'Enabled': True}})
    config['CVars'].update({'gLowResMode': 1, 'gMSAAValue': 1, 'gInterpolationFPS': 30})
    seed(root, name, json.dumps(config, indent=2))


def prepare_zelda(root, rom):
    seed(root, 'zelda3.ini', (root / 'defaults/zelda3.ini').read_text())
    data = destination(root, 'zelda3_assets.dat')
    if verified(data, ZELDA_DATA_SHA):
        return
    tool = destination(root, 'tools/xdelta3')
    make_executable(tool)
    source = destination(root, '.headerless.sfc')
    output = destination(root, '.zelda3-assets.tmp')
    try:
        with rom.open('rb') as stream, source.open('wb') as target:
            if rom.stat().st_size % 1024 == 512:
                stream.seek(512)
            shutil.copyfileobj(stream, target)
        result = subprocess.run([tool, '-d', '-f', '-s', source, root / 'tools/zelda3_assets.xdelta', output],
                                stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL, timeout=60)
        if result.returncode or not verified(output, ZELDA_DATA_SHA):
            raise PortError('ZELDA3 NEEDS A LINK TO THE PAST USA 1.0 SFC OR SMC')
        output.replace(data)
    finally:
        source.unlink(missing_ok=True)
        output.unlink(missing_ok=True)


def prepare_halo(root, rom):
    seed(root, 'config.toml', '[display]\nscreen_width = 0\nrender_scale = 0.75\n'
         'interpolation = true\nfast_shaders = true\nfast_textures = true\n'
         'high_res_hud = false\nhigh_res_text = false\n[update]\nauto = false\n[network]\nonline = false\n')
    if all(destination(root, 'maps/' + name).is_file() for name in ('ui.map', 'a10.map')):
        return
    # The installer verified this version of the upstream XISO reader.
    extractor = runpy.run_path(str(root / 'halo_extract.py'))
    try:
        extractor['copy_maps'](str(rom), str(root), lambda f: report('EXTRACT', int(f * 100)))
    except extractor['Failure'] as error:
        if 'free space' in str(error):
            raise PortError('NOT ENOUGH SPACE FOR HALO MAPS AND CACHE') from None
        raise PortError('HALO NEEDS THE ORIGINAL XBOX USA OR EUROPE ISO OR XISO') from None


def prepare(port, root, rom, engine):
    install(root, engine)
    if port in ('paperboat', 'lighthouse'):
        prepare_harbour(root, port)
    elif port == 'zelda3':
        prepare_zelda(root, rom)
    elif port == 'sonic3air':
        seed(root, 'config.json', json.dumps({'StartPhase': '0', 'WindowSize': '640 x 480',
                                             'GameScreen': '400 x 224', 'Filtering': '0'}))
    elif port == 'halo':
        prepare_halo(root, rom)
    destination(root, '.tater-installed').write_text(engine['executable'])


def launch(port, root, rom, engine):
    binary = destination(root, engine['executable'])
    args = [str(binary)]
    env = os.environ.copy()
    env['HOME'] = str(root)
    env['SDL_JOYSTICK_ALLOW_BACKGROUND_EVENTS'] = '1'
    driver = env.get('TATER_TUBE_NATIVE_SDL_DRIVER')
    if driver is not None:
        if driver:
            env['SDL_VIDEODRIVER'] = driver
        else:
            env.pop('SDL_VIDEODRIVER', None)
        env.setdefault('SDL_AUDIODRIVER', 'alsa')
    env.pop('LD_LIBRARY_PATH', None)
    if port in ('paperboat', 'lighthouse'):
        env['LD_LIBRARY_PATH'] = str(root / 'libs')
        # Lighthouse accepts a positional ROM on first launch. PaperBoat's
        # Linux build adds the staged file itself after the setup prompt.
        archive = root / 'bk.o2r'
        if port == 'lighthouse' and (not archive.is_file() or not archive.stat().st_size):
            args.append(str(rom))
    elif port == 'perfectdark':
        env['LD_LIBRARY_PATH'] = str(root / 'gl4es')
        env['LIBGL_ES'] = '2'
        args += ['--basedir', str(root), '--savedir', str(root), '--rom-file', str(rom)]
    elif port == 'sonic3air' and driver:
        # Route the static SDL build through the firmware framebuffer driver.
        env['SDL_DYNAMIC_API'] = '/usr/lib/libSDL2-2.0.so.0'
    os.execve(binary, args, env)


def main():
    port = os.environ['TATER_TUBE_PORT_ID']
    root = Path(os.environ['TATER_TUBE_PORT_USER_ROOT']).resolve()
    rom = Path(os.environ['TATER_TUBE_PORT_ROM']).resolve()
    engine = json.loads(LOCK.read_text())[port]
    root.mkdir(parents=True, exist_ok=True)
    os.chdir(root)
    if sys.argv[1:] == ['--prepare']:
        prepare(port, root, rom, engine)
    elif sys.argv[1:] == ['--launch']:
        launch(port, root, rom, engine)
    else:
        raise PortError('UNKNOWN PORT ACTION')


if __name__ == '__main__':
    try:
        main()
    except PortError as error:
        report('ERROR', str(error))
        sys.exit(1)
    except (OSError, ValueError, KeyError, subprocess.SubprocessError, zipfile.BadZipFile) as error:
        print(type(error).__name__, file=sys.stderr)
        report('ERROR', 'PORT SETUP FAILED. CHECK YOUR GAME DATA AND FREE SPACE')
        sys.exit(1)
