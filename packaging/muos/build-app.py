#!/usr/bin/env python3
"""Build the bounded muOS RG40XX H app test in the existing ARM64 Qt SDK."""

import argparse
import fcntl
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import re
import runpy
import shutil
import subprocess
import time
import zipfile
import profiles


def package_artwork(source, app, profile):
    # Use the same fitter as the SD image. No Pillow dependency on the handheld.
    render = runpy.run_path(str(source / 'packaging/muos/assemble-image.py'))['firmware_splash']
    size = tuple(profile['display'][key] for key in ('width', 'height'))
    folder = app / 'artwork'
    folder.mkdir()
    logo = render(source, size)
    logo.save(folder / 'bootlogo.png')
    logo.save(folder / 'bootlogo.bmp')
    render(source, size, reboot=True).save(folder / 'reboot.png')
    shutil.copyfile(source / 'packaging/muos/boot_sync.py', app / 'boot_sync.py')


def build(source, work, output, release=False, player=None, features=None, device='rg40xxh', repository='TaterTotterson/Tater-Tube-Retro'):
    profile = profiles.runtime_profile(source, device, repository)
    spec = importlib.util.spec_from_file_location(
        'app_packaging', source / 'packaging/rg40xxh/assemble-release-image.py')
    helper = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(helper)
    run, capture, sha256 = helper.run, helper.capture, helper.sha256
    if capture('uname', '-m').strip() != 'aarch64':
        raise RuntimeError('Use the ARM64 Linux Qt SDK')
    work.mkdir(parents=True, exist_ok=True)
    output.mkdir(parents=True, exist_ok=True)
    build_dir = work.parent / 'release-app-build'
    run('cmake', '-S', source, '-B', build_dir, '-G', 'Ninja',
        '-DCMAKE_BUILD_TYPE=Release', '-DTATER_TUBE_HANDHELD=ON')
    run('cmake', '--build', build_dir, '--parallel', '2')
    run('ctest', '--test-dir', build_dir, '--output-on-failure')
    run('python3', source / 'tests/MuosOtaTest.py')
    stage = work / 'stage'
    if stage.exists():
        shutil.rmtree(stage)
    app = stage / ('Tater Tube' if release else 'Tater Tube Test')
    app.mkdir(parents=True)
    run('cmake', '--install', build_dir, '--prefix', '/usr',
        env={**os.environ, 'DESTDIR': str(app)})
    binary = app / 'usr/bin/240mp'
    # muOS does not provide ROCKNIX's desktop dependency set (notably xkbcommon).
    # Keep its active SDL/graphics drivers; carry the other Qt dependencies.
    system_libraries = (
        'ld-linux*', 'libc.so*', 'libm.so*', 'libpthread.so*', 'libdl.so*',
        'librt.so*', 'libresolv.so*', 'libnss_*',
        'libEGL.so*', 'libGLES*.so*', 'libdrm*.so*', 'libSDL2*.so*',
    )
    # Device profiles share the same Qt SDK and dependency policy. Reuse a
    # checksum-verified bundle instead of rescanning every QML/plugin binary
    # when several device images are built in the same local Docker volume.
    needed = re.findall(r'NEEDED.*\[(.*?)\]', capture('readelf', '-d', binary))
    fingerprint = hashlib.sha256(json.dumps({
        'needed': sorted(needed), 'system': system_libraries,
        'sdk': capture('dpkg-query', '-W'),
        'packager': sha256(source / 'packaging/rg40xxh/assemble-release-image.py'),
        'dockerfile': sha256(source / 'packaging/rg40xxh/Dockerfile.release')}, sort_keys=True).encode()).hexdigest()
    cached = work.parent / 'muos-qt-runtime-cache' / fingerprint
    stamp = cached / 'checksums.json'
    runtime = app / 'usr/share/240mp/runtime'
    reusable = False
    if stamp.exists():
        try:
            sums = json.loads(stamp.read_text())
            paths = {p.relative_to(cached / 'runtime').as_posix() for p in (cached / 'runtime').rglob('*') if p.is_file()}
            reusable = paths == set(sums) and all(sha256(cached / 'runtime' / name) == value for name, value in sums.items())
        except (OSError, ValueError, TypeError, AttributeError):
            reusable = False
    if reusable:
        shutil.copytree(cached / 'runtime', runtime)
        print('Reused verified Qt runtime:', fingerprint, flush=True)
    else:
        runtime = helper.bundle_runtime(binary, app, source, system_libraries=system_libraries)
        if cached.exists(): shutil.rmtree(cached)
        cached.mkdir(parents=True)
        shutil.copytree(runtime, cached / 'runtime')
        temporary_stamp = stamp.with_suffix('.partial')
        temporary_stamp.write_text(json.dumps({p.relative_to(runtime).as_posix(): sha256(p)
                                               for p in runtime.rglob('*') if p.is_file()}, sort_keys=True))
        temporary_stamp.replace(stamp)
    launcher = app / 'mux_launch.sh'
    shutil.copyfile(source / 'packaging/muos/mux_launch.sh', launcher)
    launcher.chmod(0o755)
    for name in ('playback-power.py', 'device-settings.py', 'tater-session.py', 'tater-frontend.sh',
                 'ota-update.py', 'ota-recover.py', 'device-profile.py'):
        shutil.copyfile(source / 'packaging/muos' / name, app / name)
        (app / name).chmod(0o755)
    (app / 'device-profile.json').write_text(json.dumps(profile, indent=2) + '\n')
    if release:
        if player is None or not (player / 'bin/mpv.bin').is_file():
            raise RuntimeError('Release packaging requires the private Lua-enabled player')
        if features is None or not (features / 'moonlight-sdl/bin/moonlight').is_file():
            raise RuntimeError('Release packaging requires the complete handheld module runtimes')
        package_artwork(source, app, profile)
        shutil.copytree(player, app / 'player')
    else:
        (app / 'menu-test').write_text('20-second bounded test\n')
        if player is not None:
            shutil.copytree(player, app / 'player')
    if features is not None:
        for row in (features / 'SHA256SUMS').read_text().splitlines():
            expected, name = row.split('  ', 1)
            if sha256(features / name) != expected:
                raise RuntimeError('Feature runtime checksum differs: ' + name)
        vendor = app / 'usr/share/240mp/vendor'
        vendor.mkdir(parents=True, exist_ok=True)
        # Exclude the obsolete local YouTube and NAS runtimes in older OTA packages.
        shutil.copytree(features / 'moonlight-sdl', vendor / 'moonlight-sdl')
        if (features / 'ports').is_dir():
            shutil.copytree(features / 'ports', vendor / 'ports')
            shutil.copyfile(source / 'packaging/muos/port-launch.py', vendor / 'ports/launch.py')
            (vendor / 'ports/launch.py').chmod(0o755)
    shutil.copyfile(source / 'LICENSE', app / 'LICENSE')
    shutil.copyfile(source / 'packaging/muos/defaults.json', app / 'defaults.json')

    smoke = work / 'smoke'
    smoke.mkdir(exist_ok=True)
    (smoke / 'runtime').mkdir(exist_ok=True)
    (smoke / 'runtime').chmod(0o700)
    env = {**os.environ, 'APP_ROOT': str(app / 'usr/share/240mp'),
           'DATA_ROOT': str(smoke), 'XDG_RUNTIME_DIR': str(smoke / 'runtime'),
           'MP240_API_ENABLED': '0', 'MP240_PROBE_QUIT_AFTER_MS': '2000',
           'QT_QPA_PLATFORM': 'offscreen', 'QT_QUICK_BACKEND': 'software',
           'QT_QUICK_CONTROLS_STYLE': 'Basic', 'SDL_VIDEODRIVER': 'dummy',
           'QT_PLUGIN_PATH': str(runtime / 'plugins'),
           'QML2_IMPORT_PATH': str(runtime / 'qml')}
    ready = smoke / 'ui-ready'
    ready.unlink(missing_ok=True)
    env['TATER_TUBE_READY_FILE'] = str(ready)
    env['QSG_RENDER_LOOP'] = 'basic'
    with (output / 'startup-smoke.log').open('w') as log:
        process = subprocess.Popen(
            ['/lib/ld-linux-aarch64.so.1', '--library-path', str(runtime / 'lib'),
             str(binary)], env=env, stdout=log, stderr=subprocess.STDOUT)
        deadline = time.monotonic() + 10
        ready_seen = False
        while process.poll() is None and time.monotonic() < deadline:
            if ready.is_file() and ready.read_text().strip() == str(process.pid):
                ready_seen = True
            time.sleep(0.02)
        if process.poll() is None:
            process.kill()
            process.wait()
            raise RuntimeError('Offscreen startup timed out')
    startup = (output / 'startup-smoke.log').read_text()
    if process.returncode != 0 or '[ControlApi] disabled' not in startup:
        raise RuntimeError('Offscreen startup/graceful exit failed')
    if not ready_seen or ready.exists():
        raise RuntimeError('Rendered-screen readiness signal or exit cleanup failed')
    if 'QQmlApplicationEngine failed' in startup or 'QML engine failed' in startup:
        raise RuntimeError('QML startup failed')

    source_hash = helper.snapshot(source, output)
    metadata = {
        'purpose': 'Experimental muOS image application' if release else '20-second menu test',
        'target': profile['firmware'] + ' / ' + profile['name'],
        'measured_os_build': 'db2a3bd0',
        'application_source_sha256': source_hash,
        'application_binary_sha256': sha256(binary),
        'ota': {**profiles.release_info(source, device, repository),
                'app_version': re.search(r'project\(TaterTube VERSION ([\d.]+)',
                                         (source / 'CMakeLists.txt').read_text())[1]},
        'qt_version': capture('qmake6', '-query', 'QT_VERSION').strip(),
        'rendering': 'Qt linuxfb / software / native muOS framebuffer',
        'tests': {'ctest': 'passed', 'offscreen_graceful_startup': 'passed',
                  'ota_transaction_recovery': 'passed',
                  'rendered_screen_ready_and_cleanup': 'passed'},
        'module_runtimes': json.loads((features / 'build-info.json').read_text()) if features else None,
        'physical_display': 'not yet tested',
        'playback': 'not yet tested', 'flashable': False,
    }
    if release:
        metadata['artwork'] = {name: sha256(app / 'artwork' / name)
                               for name in ('bootlogo.png', 'bootlogo.bmp', 'reboot.png')}
    info = json.dumps(metadata, indent=2) + '\n'
    (output / 'build-info.json').write_text(info)
    (app / 'build-info.json').write_text(info)
    (app / 'README.txt').write_text(
        ('Tater Tube experimental muOS image application\n\n' if release
         else 'Tater Tube experimental muOS menu test\n\n') +
        'For muOS 2606.0 Andromeda on ' + profile['name'] + ' only.\n'
        + ('Open Tater Tube in Applications. Device Settings configures the handheld.\n' if release
           else 'Open Tater Tube Test in Applications. It exits after 20 seconds.\n') +
        'Tater restarts after a crash; repeated failures open Tater recovery.\n'
        'Device Settings > Tater Recovery opens Tater recovery; Power > Startup Menu selects its boot mode.\n'
        'This archive is an application package. Flash the separate image file.\n')
    files = sorted(path for path in app.rglob('*') if path.is_file())
    (app / 'SHA256SUMS').write_text(''.join(
        f'{sha256(path)}  {path.relative_to(app).as_posix()}\n' for path in files))
    result_path = output / (f'Tater-Tube-{profile["id"]}-muos.muxapp' if release
                            else f'Tater-Tube-{profile["id"]}-muos-menu-test.muxapp')
    temporary_package = result_path.with_name(result_path.name + '.partial')
    with zipfile.ZipFile(temporary_package, 'w', compression=zipfile.ZIP_DEFLATED) as bundle:
        for path in sorted(stage.rglob('*')):
            if path.is_file():
                bundle.write(path, path.relative_to(stage).as_posix())
    with zipfile.ZipFile(temporary_package) as bundle:
        if bundle.testzip() is not None:
            raise RuntimeError('Application archive integrity check failed')
    temporary_package.replace(result_path)
    artifacts = [result_path, output / 'build-info.json', output / 'tater-tube-source.tar.gz']
    sums = output / 'SHA256SUMS.txt'
    sums.write_text(''.join(f'{sha256(path)}  {path.name}\n' for path in artifacts))
    if 'RG40XXH_OUTPUT_UID' in os.environ:
        for path in artifacts + [sums, output / 'startup-smoke.log']:
            os.chown(path, int(os.environ['RG40XXH_OUTPUT_UID']), int(os.environ['RG40XXH_OUTPUT_GID']))
    print('Created muOS application package:', result_path, flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--release', action='store_true')
    parser.add_argument('--player', type=Path)
    parser.add_argument('--features', type=Path)
    parser.add_argument('--device', default='rg40xxh')
    parser.add_argument('--repository', default='TaterTotterson/Tater-Tube-Retro')
    args = parser.parse_args()
    args.work.parent.mkdir(parents=True, exist_ok=True)
    with (args.work.parent / '.muos-app-build.lock').open('a') as lock:
        fcntl.flock(lock, fcntl.LOCK_EX)
        build(args.source.resolve(), args.work.resolve(), args.output.resolve(),
              args.release, args.player.resolve() if args.player else None,
              args.features.resolve() if args.features else None, args.device, args.repository)
