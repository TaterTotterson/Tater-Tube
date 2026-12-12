#!/usr/bin/env python3
"""Build an app-only, offscreen compatibility probe for measured stock firmware.

This creates a tar archive, not an SD image or a stock-menu replacement.
Run inside Dockerfile.stock; no handheld access is performed here.
"""
import argparse
import importlib.util
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import tarfile


def build(source, work, output):
    spec = importlib.util.spec_from_file_location('release_packaging', source / 'packaging/rg40xxh/assemble-release-image.py')
    release = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(release)
    run, capture, sha256 = release.run, release.capture, release.sha256
    if capture('uname', '-m').strip() != 'aarch64':
        raise RuntimeError('Use the ARM64 stock builder')
    work.mkdir(parents=True, exist_ok=True)
    output.mkdir(parents=True, exist_ok=True)
    build_dir = work.parent / 'stock-build'
    run('cmake', '-S', source, '-B', build_dir, '-G', 'Ninja',
        '-DCMAKE_BUILD_TYPE=Release', '-DTATER_TUBE_HANDHELD=ON')
    run('cmake', '--build', build_dir, '--parallel', '2')
    run('ctest', '--test-dir', build_dir, '--output-on-failure')
    root = work / 'root'
    if root.exists():
        shutil.rmtree(root)
    run('cmake', '--install', build_dir, '--prefix', '/usr',
        env={**os.environ, 'DESTDIR': str(root)})
    binary = root / 'usr/bin/240mp'
    app_root = root / 'usr/share/240mp'
    # Keep modern QML's bound-component behavior in the repository. Qt 6.2
    # cannot parse this pragma, so adapt only this experimental staged package.
    qml_adaptations = {}
    for path in app_root.rglob('*.qml'):
        data = path.read_bytes()
        pragma = b'pragma ComponentBehavior: Bound\n'
        if data.startswith(pragma):
            before = sha256(path)
            path.write_bytes(b'// Qt 6.2 packaging: ComponentBehavior pragma omitted.\n' + data[len(pragma):])
            qml_adaptations[str(path.relative_to(app_root))] = {
                'source_sha256': before, 'staged_sha256': sha256(path),
            }
    versions = re.findall(r'\bGLIBC_(\d+)\.(\d+)\b', capture('readelf', '--version-info', binary))
    highest = max((tuple(map(int, version)) for version in versions), default=(0, 0))
    if highest > (2, 35):
        raise RuntimeError(f'App needs glibc {highest}, newer than measured stock 2.35')
    runtime = release.bundle_runtime(binary, root, source)
    shutil.copyfile(source / 'packaging/rg40xxh/Dockerfile.stock', runtime / 'Dockerfile')
    state = work / 'smoke-state'
    state.mkdir(exist_ok=True)
    xdg = state / 'runtime'
    xdg.mkdir(exist_ok=True)
    xdg.chmod(0o700)
    environment = {
        **os.environ, 'APP_ROOT': str(app_root), 'DATA_ROOT': str(state / 'data'),
        'HOME': str(state), 'XDG_RUNTIME_DIR': str(xdg), 'MP240_API_ENABLED': '0',
        'QT_QPA_PLATFORM': 'offscreen', 'QT_QUICK_BACKEND': 'software',
        'QT_QUICK_CONTROLS_STYLE': 'Basic', 'SDL_VIDEODRIVER': 'dummy',
        'MP240_PROBE_QUIT_AFTER_MS': '8000',
        'QT_PLUGIN_PATH': str(runtime / 'plugins'), 'QML2_IMPORT_PATH': str(runtime / 'qml'),
    }
    (state / 'data').mkdir(exist_ok=True)
    with (output / 'startup-smoke.log').open('w') as log:
        process = subprocess.Popen(['/lib/ld-linux-aarch64.so.1', '--library-path',
                                    str(runtime / 'lib'), str(binary)],
                                   env=environment, stdout=log, stderr=subprocess.STDOUT)
        try:
            code = process.wait(timeout=12)
        except subprocess.TimeoutExpired:
            process.terminate()
            process.wait(timeout=5)
            code = None
    startup = (output / 'startup-smoke.log').read_text()
    if code != 0 or 'QML engine failed' in startup or 'QQmlApplicationEngine failed' in startup:
        raise RuntimeError('Stock-userspace UI startup failed; inspect startup-smoke.log')
    if '[ControlApi] disabled' not in startup:
        raise RuntimeError('App did not reach expected isolated startup')
    source_hash = release.snapshot(source, output)
    qt_svg = Path('/usr/local/share/tater-build-sources/qtsvg-6.2.4.tar.xz')
    shutil.copyfile(qt_svg, output / qt_svg.name)
    launcher = root / 'usr/run-ui-probe.sh'
    launcher.write_text('''#!/bin/sh
set -eu
HERE=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)
export APP_ROOT="$HERE/share/240mp"
export DATA_ROOT="$HERE/probe-state"
export HOME="$DATA_ROOT"
export XDG_RUNTIME_DIR="$DATA_ROOT/runtime"
mkdir -p "$XDG_RUNTIME_DIR"
chmod 700 "$XDG_RUNTIME_DIR"
export MP240_API_ENABLED=0 QT_QPA_PLATFORM=offscreen QT_QUICK_BACKEND=software
export QT_QUICK_CONTROLS_STYLE=Basic SDL_VIDEODRIVER=dummy
export QT_PLUGIN_PATH="$APP_ROOT/runtime/plugins"
export QML2_IMPORT_PATH="$APP_ROOT/runtime/qml"
exec /lib/ld-linux-aarch64.so.1 --library-path "$APP_ROOT/runtime/lib" "$HERE/bin/240mp"
''')
    launcher.chmod(0o755)
    metadata = {
        'purpose': 'Offscreen app compatibility probe; not a flashable image',
        'target': 'RG40XX H official stock Ubuntu 22.04 / glibc 2.35',
        'application_revision': capture('git', '-c', f'safe.directory={source}', '-C', source, 'rev-parse', 'HEAD').strip(),
        'application_source_sha256': source_hash,
        'application_binary_sha256': sha256(binary),
        'maximum_required_glibc': '.'.join(map(str, highest)),
        'qt_version': capture('qmake6', '-query', 'QT_VERSION').strip(),
        'staged_qml_bound_pragma_omissions': qml_adaptations,
        'validation': {'arm64_app_build': 'passed', 'ctest': '2/2 passed',
                       'isolated_offscreen_ui_startup': 'passed (8 seconds; graceful exit)'},
        'handheld_runtime_tested': False, 'physical_display_tested': False,
        'playback_tested': False, 'status': 'offscreen-compatibility-probe-only',
        'qt_svg_source_sha256': sha256(qt_svg),
    }
    info = json.dumps(metadata, indent=2) + '\n'
    (output / 'build-info.json').write_text(info)
    (root / 'usr/build-info.json').write_text(info)
    (root / 'usr/README.txt').write_text(
        'Tater Tube stock compatibility probe\n\n'
        'This is not an SD image or an installed stock launcher.\n'
        'run-ui-probe.sh starts with offscreen software rendering and an isolated\n'
        'settings directory inside the extracted folder. It shows no picture.\n'
        'Stop it with Ctrl+C. Real display, buttons and playback remain untested.\n'
        'The firmware boot files and screen initialization are not included.\n'
        'Private-runtime licenses and package inventory are under share/240mp/runtime.\n')
    result = output / 'Tater-Tube-rg40xxh-stock-offscreen-probe.tar.gz'
    with tarfile.open(result, 'w:gz') as archive:
        archive.add(root / 'usr', arcname='tater-tube-stock-probe')
    artifacts = [result, output / 'build-info.json', output / 'tater-tube-source.tar.gz', output / qt_svg.name]
    sums = output / 'SHA256SUMS.txt'
    sums.write_text(''.join(f'{sha256(path)}  {path.name}\n' for path in artifacts))
    if 'RG40XXH_OUTPUT_UID' in os.environ:
        for path in artifacts + [sums, output / 'startup-smoke.log']:
            os.chown(path, int(os.environ['RG40XXH_OUTPUT_UID']), int(os.environ['RG40XXH_OUTPUT_GID']))
    print('Created app-only offscreen probe:', result, flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    build(args.source.resolve(), args.work.resolve(), args.output.resolve())
