#!/usr/bin/env python3
"""Build an ARM64 app and integrate it into a checksum-pinned ROCKNIX image.

Runs as root in the dedicated Linux packaging container. No loop devices,
mounts, SD cards, Docker volumes other than its own, or release publishing.
"""
import argparse
import fnmatch
import gzip
import hashlib
import importlib.util
import json
import os
from pathlib import Path
import platform
import re
import shutil
import struct
import subprocess
import tarfile


def run(*args, **kwargs):
    print('+', ' '.join(str(arg) for arg in args), flush=True)
    return subprocess.run([str(arg) for arg in args], check=True, **kwargs)


def capture(*args):
    return run(*args, stdout=subprocess.PIPE, text=True).stdout


def sha256(path):
    digest = hashlib.sha256()
    with Path(path).open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''):
            digest.update(block)
    return digest.hexdigest()


def bundle_runtime(binary, root, source, system_libraries=None):
    runtime = root / 'usr/share/240mp/runtime'
    library_dir = runtime / 'lib'
    library_dir.mkdir(parents=True)
    qt = Path('/usr/lib/aarch64-linux-gnu/qt6')
    for directory in ('plugins', 'qml'):
        shutil.copytree(qt / directory, runtime / directory)
    # Keep glibc, C++ runtime, graphics, input and compositor libraries supplied
    # by ROCKNIX. Load private Qt/dependencies only in this application process.
    if system_libraries is None:
        system_libraries = (
            'ld-linux*', 'libc.so*', 'libm.so*', 'libpthread.so*', 'libdl.so*',
            'librt.so*', 'libresolv.so*', 'libnss_*', 'libgcc_s.so*', 'libstdc++.so*',
            'libEGL.so*', 'libGL.so*', 'libGLX.so*', 'libGLdispatch.so*',
            'libGLES*.so*', 'libgbm.so*', 'libdrm*.so*', 'libvulkan.so*',
            'libudev.so*', 'libsystemd.so*', 'libSDL2*.so*', 'libwayland-*.so*',
            'libxkbcommon.so*',
        )
    queue = [binary, *runtime.glob('plugins/**/*.so'), *runtime.glob('qml/**/*.so')]
    visited, manifest, packages = set(), {}, set()
    while queue:
        path = Path(queue.pop()).resolve()
        if path in visited:
            continue
        visited.add(path)
        needed = re.findall(r'\(NEEDED\).*\[(.+?)\]', capture('readelf', '-d', path))
        if not needed:
            continue
        mappings = dict(re.findall(r'^\s*(\S+) => (\S+) \(', capture('ldd', path), re.M))
        for name in needed:
            if any(fnmatch.fnmatch(name, pattern) for pattern in system_libraries):
                continue
            # Prefer existing OS libraries for non-Qt dependencies. In
            # particular, fontconfig must match the OS's font configuration.
            # Versioned dependencies absent from ROCKNIX (e.g. ICU) are private.
            if not name.startswith('libQt6') and os.path.lexists(root / 'usr/lib' / name):
                continue
            if name not in mappings:
                raise RuntimeError(f'Unresolved build dependency: {path}: {name}')
            dependency = Path(mappings[name]).resolve()
            destination = library_dir / name
            if name in manifest:
                if manifest[name]['sha256'] != sha256(dependency):
                    raise RuntimeError(f'Conflicting runtime library: {name}')
                continue
            shutil.copy2(dependency, destination)
            manifest[name] = {'source': str(dependency), 'sha256': sha256(dependency)}
            query = subprocess.run(['dpkg-query', '-S', str(dependency)], text=True,
                                   stdout=subprocess.PIPE, stderr=subprocess.DEVNULL)
            if query.returncode == 0:
                packages.update(line.rsplit(': ', 1)[0].split(':')[0]
                                for line in query.stdout.splitlines())
            queue.append(dependency)
    # Preserve the notices for both libraries and QML/plugin packages.
    packages.update(capture('dpkg-query', '-W', '-f=${binary:Package}\n').splitlines())
    notices = runtime / 'licenses'
    notices.mkdir()
    for package in sorted(packages):
        package = package.split(':')[0]
        copyright_file = Path('/usr/share/doc') / package / 'copyright'
        if copyright_file.is_file():
            shutil.copyfile(copyright_file, notices / (package + '.txt'))
    shutil.copyfile(source / 'packaging/rg40xxh/Dockerfile.release', runtime / 'Dockerfile')
    (runtime / 'libraries.json').write_text(json.dumps(manifest, indent=2) + '\n')
    (runtime / 'packages.txt').write_text(capture('dpkg-query', '-W'))
    return runtime


def snapshot(source, output):
    spec = importlib.util.spec_from_file_location('prepare_rg40xxh', source / 'scripts/prepare-rg40xxh-build.py')
    prepare = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(prepare)
    files = subprocess.check_output(['git', '-c', f'safe.directory={source}', '-C', str(source),
                                     'ls-files', '-z', '--cached', '--others', '--exclude-standard']).split(b'\0')
    digest = hashlib.sha256()
    with (output / 'tater-tube-source.tar.gz').open('wb') as raw_archive:
        with gzip.GzipFile(filename='', mode='wb', fileobj=raw_archive, mtime=0) as compressed:
            with tarfile.open(fileobj=compressed, mode='w|') as archive:
                for raw in sorted(set(files)):
                    if not raw:
                        continue
                    relative = Path(raw.decode())
                    if relative.parts[0] not in prepare.SOURCE_ROOTS and str(relative) not in prepare.SOURCE_FILES:
                        continue
                    path = source / relative
                    if not path.exists():
                        continue
                    if path.is_symlink():
                        raise RuntimeError(f'Symlink in application source: {relative}')
                    executable = bool(path.stat().st_mode & 0o111)
                    digest.update(str(relative).encode() + b'\0' + bytes([executable]) + bytes.fromhex(sha256(path)))
                    info = archive.gettarinfo(str(path), 'tater-tube/' + str(relative))
                    info.uid = info.gid = info.mtime = 0
                    info.uname = info.gname = ''
                    info.mode = 0o755 if executable else 0o644
                    with path.open('rb') as stream:
                        archive.addfile(info, stream)
    return digest.hexdigest()


def build(source, base, work, output):
    if os.geteuid() != 0 or platform.machine() != 'aarch64':
        raise RuntimeError('Use the ARM64 Linux release-packaging container as root.')
    lock = json.loads((source / 'packaging/rg40xxh/release.lock.json').read_text())
    if sha256(base) != lock['sha256']:
        raise RuntimeError('Official base image SHA-256 does not match release.lock.json')
    work.mkdir(parents=True, exist_ok=True)
    output.mkdir(parents=True, exist_ok=True)
    if shutil.disk_usage(work).free < 12 * 1024**3:
        raise RuntimeError('At least 12 GiB free space is required in the packaging volume.')
    root = work / 'release-root'
    if root.exists():
        shutil.rmtree(root)
    image = work / 'test.img'
    with gzip.open(base, 'rb') as reader, image.open('wb') as writer:
        shutil.copyfileobj(reader, writer, 1024 * 1024)
    with image.open('rb') as stream:
        mbr = stream.read(512)
    kind, first, sectors = struct.unpack_from('<B3xII', mbr, 450)
    if mbr[510:512] != b'\x55\xaa' or kind != 0x0c or first * 512 != 16777216:
        raise RuntimeError('Unexpected official image partition layout')
    disk = f'{image}@@{first * 512}'
    system = work / 'SYSTEM.base'
    system.unlink(missing_ok=True)
    run('mcopy', '-i', disk, '::SYSTEM', system)
    summary = capture('unsquashfs', '-s', system)
    if 'Compression zstd' not in summary or 'Block size 1048576' not in summary:
        raise RuntimeError('Unexpected base SquashFS format')
    run('unsquashfs', '-processors', '2', '-d', root, system)
    required = ['usr/bin/mpv', 'usr/lib/systemd/system/essway.service', 'etc/os-release']
    if any(not (root / name).is_file() for name in required):
        raise RuntimeError('Missing expected ROCKNIX runtime/service')
    if lock['revision'] not in (root / 'etc/os-release').read_text():
        raise RuntimeError('Unexpected official OS build revision')
    build_dir = work / 'release-app-build'
    run('cmake', '-S', source, '-B', build_dir, '-G', 'Ninja',
        '-DCMAKE_BUILD_TYPE=Release', '-DTATER_TUBE_HANDHELD=ON')
    run('cmake', '--build', build_dir, '--parallel', '2')
    run('ctest', '--test-dir', build_dir, '--output-on-failure')
    run('cmake', '--install', build_dir, '--prefix', '/usr', env={**os.environ, 'DESTDIR': str(root)})
    overlay = source / 'packaging/rg40xxh/files'
    shutil.copytree(overlay / 'usr', root / 'usr', dirs_exist_ok=True)
    for directory in ('usr/bin', 'usr/config/modules'):
        for path in (overlay / directory).iterdir():
            (root / directory / path.name).chmod(0o755)
    dropins = root / 'usr/lib/systemd/system/essway.service.d'
    dropins.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(overlay / 'tater-tube-session.conf', dropins / '50-tater-tube.conf')
    runtime = bundle_runtime(root / 'usr/bin/240mp', root, source)
    app_hash = snapshot(source, output)
    version = re.search(r'project\(TaterTube VERSION ([\d.]+)', (source / 'CMakeLists.txt').read_text())[1]
    metadata = {
        'application_version': version,
        'application_revision': capture('git', '-c', f'safe.directory={source}', '-C', source, 'rev-parse', 'HEAD').strip(),
        'application_source_sha256': app_hash, 'application_binary_sha256': sha256(root / 'usr/bin/240mp'),
        'base_release': lock, 'build_method': 'official-base-with-private-qt',
        'device': 'rg40xxh', 'memory': 'DDR4', 'panel': 'standard',
        'hardware_tested': False, 'status': 'experimental-unverified-hardware',
    }
    target_runtime = '/usr/share/240mp/runtime'
    loader = ['chroot', str(root), '/lib/ld-linux-aarch64.so.1',
              '--library-path', target_runtime + '/lib']
    dependencies = capture(*loader, '--list', '/usr/bin/240mp')
    (output / 'dependency-check.txt').write_text(dependencies)
    # Check Qt plugin dependencies too; the Wayland display itself needs hardware.
    for plugin in ('platforms/libqwayland-egl.so', 'platforms/libqoffscreen.so', 'imageformats/libqsvg.so'):
        capture(*loader, '--list', target_runtime + '/plugins/' + plugin)
    (root / 'storage/.tater-smoke/runtime').mkdir(parents=True)
    (root / 'storage/.tater-smoke/runtime').chmod(0o700)
    (root / 'storage/.tater-smoke/data').mkdir()
    smoke_env = ['chroot', str(root), '/usr/bin/env', '-i', 'PATH=/usr/bin:/bin',
                 'HOME=/storage/.tater-smoke', 'LANG=C.UTF-8', 'APP_ROOT=/usr/share/240mp',
                 'DATA_ROOT=/storage/.tater-smoke/data', 'XDG_RUNTIME_DIR=/storage/.tater-smoke/runtime',
                 'MP240_API_ENABLED=0', 'QT_QPA_PLATFORM=offscreen', 'QT_QUICK_BACKEND=software',
                 'QT_QUICK_CONTROLS_STYLE=Basic', 'QT_PLUGIN_PATH=' + target_runtime + '/plugins',
                 'QML2_IMPORT_PATH=' + target_runtime + '/qml', *loader[2:], '/usr/bin/240mp']
    with (output / 'startup-smoke.log').open('w') as log:
        process = subprocess.Popen(smoke_env, stdout=log, stderr=subprocess.STDOUT)
        try:
            code = process.wait(timeout=8)
        except subprocess.TimeoutExpired:
            process.terminate()
            process.wait(timeout=5)
            code = None
    smoke_log = (output / 'startup-smoke.log').read_text()
    if code is not None or 'QML engine failed' in smoke_log or 'QQmlApplicationEngine failed' in smoke_log:
        raise RuntimeError('Target-root UI smoke test failed; inspect startup-smoke.log')
    if '[ControlApi] disabled' not in smoke_log:
        raise RuntimeError('Target-root smoke did not reach application startup')
    if '[main] dataRoot = /storage/.tater-smoke/data' not in smoke_log:
        raise RuntimeError('Target-root smoke did not use its isolated settings directory')
    shutil.rmtree(root / 'storage/.tater-smoke')
    metadata['validation'] = {'ctest': '2/2 passed', 'target_dependencies': 'passed', 'target_root_offscreen_startup': 'passed'}
    info = json.dumps(metadata, indent=2) + '\n'
    (root / 'usr/share/240mp/handheld-build.json').write_text(info)
    (output / 'build-info.json').write_text(info)
    new_system = work / 'SYSTEM.new'
    new_system.unlink(missing_ok=True)
    run('mksquashfs', root, new_system, '-comp', 'zstd', '-Xcompression-level', '15',
        '-b', '1048576', '-noappend', '-no-progress', '-no-xattrs', '-processors', '2')
    # Verify the resulting filesystem metadata and application content before copying.
    run('unsquashfs', '-s', new_system)
    embedded = capture('unsquashfs', '-cat', new_system, 'usr/share/240mp/handheld-build.json')
    if json.loads(embedded) != metadata:
        raise RuntimeError('Repacked filesystem metadata mismatch')
    boot = capture('mtype', '-i', disk, '::extlinux/extlinux.conf')
    boot, replacements = re.subn(r'(?m)^(\s*FDT\s+)\S+\s*$',
        r'\1/device_trees/sun50i-h700-anbernic-rg40xx-h.dtb', boot)
    if replacements != 1:
        raise RuntimeError('Unexpected base boot configuration')
    boot_file = work / 'extlinux.conf'
    boot_file.write_text(boot.rstrip() + '\n')
    checksum = work / 'SYSTEM.md5'
    with new_system.open('rb') as stream:
        checksum.write_text(hashlib.file_digest(stream, 'md5').hexdigest() + '  SYSTEM\n')
    notice = work / 'TATER-TUBE.txt'
    notice.write_text('Experimental community Tater Tube image; modified from ROCKNIX ' + lock['release'] +
                      '.\nNot tested on hardware. See RG40XXH.md and /usr/share/240mp/handheld-build.json.\n')
    for path, destination in ((new_system, '::SYSTEM'), (checksum, '::SYSTEM.md5'),
                              (boot_file, '::extlinux/extlinux.conf'), (notice, '::TATER-TUBE.txt')):
        run('mcopy', '-o', '-i', disk, path, destination)
    if capture('mtype', '-i', disk, '::extlinux/extlinux.conf') != boot_file.read_text():
        raise RuntimeError('Boot configuration readback differs')
    if capture('mtype', '-i', disk, '::SYSTEM.md5') != checksum.read_text():
        raise RuntimeError('System checksum readback differs')
    selected_dtb = work / 'selected-device.dtb'
    selected_dtb.unlink(missing_ok=True)
    run('mcopy', '-i', disk, '::device_trees/sun50i-h700-anbernic-rg40xx-h.dtb', selected_dtb)
    if selected_dtb.read_bytes()[:4] != b'\xd0\x0d\xfe\xed':
        raise RuntimeError('Selected device tree is invalid')
    # Read back all bytes from FAT, not just its directory metadata.
    readback = work / 'SYSTEM.readback'
    readback.unlink(missing_ok=True)
    run('mcopy', '-i', disk, '::SYSTEM', readback)
    if sha256(readback) != sha256(new_system):
        raise RuntimeError('Image filesystem readback differs')
    boot_partition = work / 'boot-validation.img'
    with image.open('rb') as reader, boot_partition.open('wb') as writer:
        reader.seek(first * 512)
        remaining = sectors * 512
        while remaining:
            block = reader.read(min(remaining, 1024 * 1024))
            if not block:
                raise RuntimeError('Truncated boot partition')
            writer.write(block)
            remaining -= len(block)
    run('fsck.fat', '-n', boot_partition)
    name = f'Tater-Tube-{version}-ddr4-standard-rg40xxh-experimental-release.img.gz'
    result = output / name
    with image.open('rb') as reader, result.open('wb') as raw_output:
        with gzip.GzipFile(filename='', mode='wb', fileobj=raw_output, compresslevel=6, mtime=0) as writer:
            shutil.copyfileobj(reader, writer, 1024 * 1024)
    artifacts = [result, output / 'tater-tube-source.tar.gz', output / 'build-info.json']
    (output / 'SHA256SUMS.txt').write_text(''.join(sha256(path) + '  ' + path.name + '\n' for path in artifacts))
    if 'RG40XXH_OUTPUT_UID' in os.environ:
        uid = int(os.environ['RG40XXH_OUTPUT_UID'])
        gid = int(os.environ['RG40XXH_OUTPUT_GID'])
        for path in artifacts + [output / name for name in ('SHA256SUMS.txt', 'dependency-check.txt', 'startup-smoke.log')]:
            os.chown(path, uid, gid)
    print('Created experimental image:', result, flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--base-image', type=Path, required=True)
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    args = parser.parse_args()
    build(args.source.resolve(), args.base_image.resolve(), args.work.resolve(), args.output.resolve())
