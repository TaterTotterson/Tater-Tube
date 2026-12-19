#!/usr/bin/env python3
"""Add Tater Tube to a pinned muOS image using filesystem tools, never disks."""

import argparse
import hashlib
import importlib.util
import json
import os
from pathlib import Path, PurePosixPath
import re
import shutil
import stat
import struct
import subprocess
import uuid
import zipfile
import zlib


def run(*args, **kwargs):
    print('+', ' '.join(map(str, args)), flush=True)
    return subprocess.run(list(map(str, args)), check=True, **kwargs)


def digest(path):
    result = hashlib.sha256()
    with Path(path).open('rb') as stream:
        for block in iter(lambda: stream.read(8 * 1048576), b''):
            result.update(block)
    return result.hexdigest()


def quote(value):
    text = str(value)
    if '\n' in text or '\r' in text or '\0' in text:
        raise ValueError('Invalid filesystem command path')
    return '"' + text.replace('\\', '\\\\').replace('"', '\\"') + '"'


def patch_startup(text):
    original = '\tFRONTEND start\n'
    if text.count(original) != 1:
        raise RuntimeError('Native startup launch point differs from the pinned release')
    text = replace_once(text, '\t\t/opt/muos/script/system/factory.sh\n',
                        '\t\tif ! /opt/muos/script/system/factory.sh; then\n\t\t\t/usr/bin/tater-muos-setup failure\n\t\t\t/opt/muos/script/system/halt.sh poweroff factory\n\t\t\texit 1\n\t\tfi\n')
    return text.replace(original, '''\tif /usr/bin/tater-muos-start prepare >/tmp/tater-start.log 2>&1; then
\t\t/usr/bin/tater-muos-start launch >>/tmp/tater-start.log 2>&1
\telse
\t\t/usr/bin/tater-muos-start recovery >>/tmp/tater-start.log 2>&1
\tfi
''')


def replace_once(text, old, new):
    if text.count(old) != 1:
        raise RuntimeError('Pinned first-boot script differs from the expected release')
    return text.replace(old, new)


def patch_factory(text):
    # Preserve native partition expansion, formatting, profile import and reset;
    # replace the interactive installer, audio and credits with Tater progress.
    begin = text.index('if [ -n "$AUTO_INSTALL_FS" ]; then')
    end = text.index('printf 0 >"/tmp/msg_progress"', begin)
    text = text[:begin] + 'SET_VAR "device" "storage/rom/type" "exfat"\nRESET_MIXER\n/usr/bin/tater-muos-setup start || LOG_WARN "$0" 0 "SETUP" "Tater setup display unavailable"\n\n' + text[end:]
    text = replace_once(text, '/opt/muos/frontend/muxmessage 0 "$MUOS_SHARE_DIR/message.txt" -d 5',
                        '/usr/bin/tater-muos-setup stage runtime')
    begin = text.index('FACTORY_AUDIO_PID=')
    end = text.index('LOG_INFO "$0" 0 "FACTORY RESET" "Setting ARMHF Requirements"', begin)
    text = text[:begin] + text[end:]
    text = replace_once(text, '/opt/muos/script/system/reset.sh',
                        'if ! /opt/muos/script/system/reset.sh; then\n    /usr/bin/tater-muos-setup failure\n    exit 1\nfi')
    begin = text.index('if [ -n "$FACTORY_AUDIO_PID" ]; then')
    end = text.index('if EXFAT_NATIVE_BUILTIN;', begin)
    text = text[:begin] + text[end:]
    begin = text.index('CREDITS_DIR=')
    end = text.index('SET_VAR_DURABLE "config" "boot/factory_reset" "0"', begin)
    text = text[:begin] + text[end:]
    text += '\n/usr/bin/tater-muos-setup stage complete\n'
    if '/opt/muos/frontend/' in text or '/opt/muos/script/mux/install.sh' in text:
        raise RuntimeError('Unexpected native factory UI path remains')
    return text


def patch_boot_progress(text):
    return replace_once(text, 'BOOT_PROGRESS_START() {',
                        'BOOT_PROGRESS_START() {\n    return 0 # The Tater boot artwork remains until Tater renders. ')


def patch_critical_failure(text):
    return replace_once(text, '/opt/muos/frontend/muxmessage 0 "$MESSAGE"',
                        '/usr/bin/tater-muos-setup failure')


def patch_first_boot_notice(text):
    return replace_once(text, '\t[ "$FACTORY_RESET" -eq 1 ] && /opt/muos/frontend/muwarn &',
                        '\t# Tater first-boot progress replaces the one-time community popup.')


def patch_splash_theme(text):
    anchor = '\tBACKGROUND_COLOUR="000000"'
    preferred = '\t# Tater artwork takes priority over theme/language images and recolouring.\n\tTATER_SRC="/opt/tater-tube/splash/$RES_DIR/$ROLE.png"\n\tif [ -f "$TATER_SRC" ]; then\n\t\tset -- -r "$ROTATE" -s 0 -g "000000:000000" -l "$MUOS_LOG_DIR/musplash.trace"\n\t\t[ -z "$READY_PATH" ] || set -- "$@" -n "$READY_PATH"\n\t\tFBCON_DISABLE\n\t\t[ "$EXEC_MODE" -eq 1 ] && exec "$SPLASH_BIN" -i "$TATER_SRC" -w "$@"\n\t\t"$SPLASH_BIN" -i "$TATER_SRC" "$@"\n\t\treturn $?\n\tfi\n\n'
    start = text.index('SHOW_SPLASH() {')
    text = text[:start] + replace_once(text[start:], anchor, preferred + anchor)
    return replace_once(text, 'if UPDATE_IMAGE_ROLE "bootlogo" "bootlogo.bmp"; then',
                        'if [ -f "/opt/tater-tube/splash/$RES_DIR/bootlogo.png" ] && [ -f "$DEFAULT_LOGO" ]; then\n'
                        '\t\tcp -f "$DEFAULT_LOGO" "$BOOT_MOUNT/bootlogo.bmp"\n'
                        '\t\tRUN_DEVICE_SCRIPT bootlogo.sh apply "$BOOT_MOUNT/bootlogo.bmp"\n'
                        '\telif UPDATE_IMAGE_ROLE "bootlogo" "bootlogo.bmp"; then')


def validate_module_runtimes(app):
    vendor = app / 'usr/share/240mp/vendor'
    required = ('moonlight-sdl/bin/moonlight',
                'moonlight-sdl/bin/moonlight.bin', 'ports/sm64coopdx/sm64coopdx',
                'ports/shipwright/soh.elf', 'ports/2ship2harkinian/2s2h.elf',
                'ports/starship/starship', 'ports/spaghettikart/Spaghettify',
                'ports/dusklight/dusklight', 'ports/launch.py', 'ports/libtater-egl-fb.so')
    missing = [name for name in required if not (vendor / name).is_file()]
    if missing:
        raise RuntimeError('Missing handheld module runtimes: ' + ', '.join(missing))


def partitions(path):
    with path.open('rb') as image:
        mbr = image.read(512)
        if mbr[510:512] != b'\x55\xaa' or mbr[450] != 0xee:
            raise RuntimeError('Expected protective GPT MBR')
        header = bytearray(image.read(512))
        if header[:8] != b'EFI PART':
            raise RuntimeError('Expected GPT header')
        size, expected = struct.unpack_from('<II', header, 12)
        if not 92 <= size <= 512:
            raise RuntimeError('Invalid GPT header size')
        header[16:20] = b'\0' * 4
        if zlib.crc32(header[:size]) != expected:
            raise RuntimeError('GPT header CRC mismatch')
        lba, count, entry_size, expected = struct.unpack_from('<QIII', header, 72)
        if count > 128 or entry_size != 128:
            raise RuntimeError('Unexpected GPT entry array')
        image.seek(lba * 512)
        entries = image.read(count * entry_size)
        if zlib.crc32(entries) != expected:
            raise RuntimeError('GPT entry CRC mismatch')
    result = {}
    for index in range(count):
        entry = entries[index * entry_size:(index + 1) * entry_size]
        if entry[:16] == b'\0' * 16:
            continue
        first, last = struct.unpack_from('<QQ', entry, 32)
        result[index + 1] = {'offset': first * 512, 'bytes': (last - first + 1) * 512,
                             'name': entry[56:128].decode('utf-16le').rstrip('\0')}
    return result


def copy_region(source, destination, offset, length, destination_offset=0):
    with source.open('rb') as reader, destination.open('r+b' if destination.exists() else 'wb') as writer:
        reader.seek(offset)
        writer.seek(destination_offset)
        remaining = length
        while remaining:
            block = reader.read(min(8 * 1048576, remaining))
            if not block:
                raise RuntimeError('Truncated image region')
            writer.write(block)
            remaining -= len(block)


def protected_digest(image, mutable):
    result = hashlib.sha256()
    cursor = 0
    with image.open('rb') as reader:
        for start, end in [*sorted(mutable), (image.stat().st_size, image.stat().st_size)]:
            reader.seek(cursor)
            remaining = start - cursor
            result.update(struct.pack('<QQ', cursor, remaining))
            while remaining:
                block = reader.read(min(8 * 1048576, remaining))
                if not block:
                    raise RuntimeError('Truncated protected region')
                result.update(block)
                remaining -= len(block)
            cursor = end
    return result.hexdigest()


def mutable_regions(table, boot_mode, root_partition=5, boot_partition=2):
    if boot_mode not in ('native', 'tater'):
        raise ValueError('Unknown boot mode')
    indexes = (root_partition,) if boot_mode == 'native' or boot_partition is None else (boot_partition, root_partition)
    return [(table[index]['offset'], table[index]['offset'] + table[index]['bytes'])
            for index in indexes]


def validate_native_payload(paths):
    for path in paths:
        if not (path.startswith('opt/muos/share/application/Tater Tube/')
                or path.startswith('opt/tater-tube/') or path == 'etc/tater-tube-release'):
            raise RuntimeError('Native boot image contains an unexpected change: ' + path)


def ext4_identity(path):
    with path.open('rb') as stream:
        stream.seek(1024)
        block = stream.read(1024)
    if len(block) != 1024 or struct.unpack_from('<H', block, 56)[0] != 0xef53:
        raise RuntimeError('Expected an ext4 superblock')
    return {
        'uuid': str(uuid.UUID(bytes=block[104:120])),
        'block_size': 1024 << struct.unpack_from('<I', block, 24)[0],
        'inode_size': struct.unpack_from('<H', block, 88)[0],
        'features': [hex(value) for value in struct.unpack_from('<III', block, 92)],
    }


def audit_runtimes(root, log):
    app = '/opt/muos/share/application/Tater Tube'
    vendor = app + '/usr/share/240mp/vendor'
    entries = [(app + '/usr/bin/240mp', app + '/usr/share/240mp/runtime/lib'),
               (app + '/usr/share/240mp/runtime/plugins/platforms/libqlinuxfb.so', app + '/usr/share/240mp/runtime/lib'),
               (app + '/player/bin/mpv.bin', app + '/player/lib'),
               (vendor + '/moonlight-sdl/bin/moonlight.bin', vendor + '/moonlight-sdl/lib')]
    for port, binary in (('sm64coopdx', 'sm64coopdx.native'), ('shipwright', 'soh.elf.native'),
                         ('2ship2harkinian', '2s2h.elf.native'), ('starship', 'starship-bin'),
                         ('spaghettikart', 'Spaghettify.native'), ('dusklight', 'dusklight-bin')):
        entries.append((f'{vendor}/ports/{port}/{binary}', f'{vendor}/ports/{port}/lib'))
    results = []
    for program, libraries in entries:
        path = root / program.lstrip('/')
        if not path.is_file():
            raise RuntimeError('Missing native application for ABI verification: ' + program)
        with path.open('rb') as executable:
            if executable.read(4) != b'\x7fELF':
                raise RuntimeError('Invalid native executable for ABI verification: ' + program)
        result = subprocess.run(['chroot', str(root), '/lib/ld-linux-aarch64.so.1',
                                 '--library-path', libraries, '--list', program],
                                capture_output=True, text=True,
                                env={key: value for key, value in os.environ.items()
                                     if key not in ('LD_LIBRARY_PATH', 'LD_PRELOAD')})
        results.append(program + '\n' + result.stdout + result.stderr)
        log.write_text('\n'.join(results))
        if result.returncode or 'not found' in result.stdout or 'not found' in result.stderr:
            raise RuntimeError('Packaged runtime is incompatible with the native userspace: ' + program)
    return len(entries)


def install_through_kernel(rootfs, overlay, work, audit=False):
    if rootfs.is_symlink() or not stat.S_ISREG(rootfs.stat().st_mode):
        raise RuntimeError('Only an ordinary filesystem image may be mounted')
    mountpoint = work / 'mounted-rootfs'
    mountpoint.mkdir(exist_ok=True)
    if os.path.ismount(mountpoint) or any(mountpoint.iterdir()):
        raise RuntimeError('Filesystem mount directory must be empty and unused')
    device = subprocess.check_output(
        ['losetup', '--find', '--show', str(rootfs)], text=True).strip()
    mounted = False
    count = 0
    try:
        run('mount', '-t', 'ext4', '-o', 'rw,noatime', device, mountpoint)
        mounted = True
        # Keep every existing directory's attributes. cp -a on the entire
        # overlay would overwrite attributes on native parent directories.
        for folder in sorted((p for p in overlay.rglob('*') if p.is_dir()),
                             key=lambda p: len(p.parts)):
            target = mountpoint / folder.relative_to(overlay)
            if target.is_symlink():
                raise RuntimeError('Unexpected native directory symlink: ' + str(target))
            if not target.exists():
                target.mkdir(mode=0o755)
                os.chown(target, 0, 0)
        for source in sorted(p for p in overlay.rglob('*') if p.is_file()):
            target = mountpoint / source.relative_to(overlay)
            if source.is_symlink() or target.is_symlink():
                raise RuntimeError('Unexpected payload symlink')
            shutil.copyfile(source, target)
            target.chmod(0o755 if source.stat().st_mode & 0o111 else 0o644)
            os.chown(target, 0, 0)
            count += 1
        if audit:
            audit_runtimes(mountpoint, work / 'runtime-abi.log')
    finally:
        try:
            if mounted:
                # A successful unmount commits the filesystem's own journal and
                # metadata. Do not repair or optimise it with offline tools.
                run('umount', mountpoint)
        finally:
            run('losetup', '-d', device)
    return count


BOOT_LOGO = 'assets/images/startup/tater-tube-retro.png'


def firmware_splash(source, size, *, reboot=False):
    """Render the shared logo on black for the firmware's opaque PNG and BMP slots."""
    from PIL import Image, ImageDraw, ImageFont, ImageOps

    if reboot:
        with Image.open(source / 'assets/images/startup/sunset-arcade-reboot.png') as image:
            return ImageOps.pad(image.convert('RGB'), size, Image.Resampling.LANCZOS, color='black')

    width, height = size
    frame = Image.new('RGB', size, 'black')
    # Match StartupScreen.qml, including the transparent margins on the master.
    h = min(height, round(width * 3 / 4))
    w = round(h * 16 / 9)
    with Image.open(source / BOOT_LOGO) as image:
        logo = image.resize((w, h), Image.Resampling.LANCZOS)
    frame.paste(logo, (round(width / 2 - w * 0.48), round(height / 2 - h * 0.45)), logo)
    font = ImageFont.truetype(str(source / 'assets/fonts/VCR_OSD_MONO_1.001.ttf'), round(h / 30))
    ImageDraw.Draw(frame).text((width // 2, round(height * 0.94)), 'Powered by muOS',
                               font=font, fill='#cccccc', anchor='mm')
    return frame


def build(source, base, application, work, output, boot_mode='native', filesystem_writer='kernel', release_tag=None, device='rg40xxh', base_layout=None):

    profile_spec = importlib.util.spec_from_file_location('muos_profiles', source / 'packaging/muos/profiles.py')
    profiles = importlib.util.module_from_spec(profile_spec)
    profile_spec.loader.exec_module(profiles)
    profile = profiles.device(source, device)
    lock = json.loads((base_layout or source / 'packaging/muos/base.lock.json').read_text())
    if lock['sha256'] != profile['base']['sha256']:
        raise RuntimeError('Base image does not match the selected device profile')
    root_partition, boot_partition = profile['root_partition'], profile['boot_partition']
    resolution = f'{profile["display"]["width"]}x{profile["display"]["height"]}'
    resource_partition = None
    resource = None
    if profile['board'] == 'rg-vita-pro':
        resource_spec = importlib.util.spec_from_file_location('boot_artwork', source / 'packaging/muos/boot-artwork.py')
        resource = importlib.util.module_from_spec(resource_spec)
        resource_spec.loader.exec_module(resource)

    if not stat.S_ISREG(base.stat().st_mode):
        raise RuntimeError('Input must be an ordinary image file')
    if base.stat().st_size != lock['uncompressed_bytes'] or digest(base) != lock['uncompressed_sha256']:
        raise RuntimeError('Uncompressed official base checksum differs')
    table = partitions(base)
    for name in ('rootfs', 'boot_resource'):
        item = lock[name]
        actual = table[item['partition']]
        if any(actual[key] != item[key] for key in ('offset', 'bytes')):
            raise RuntimeError(f'Unexpected {name} layout')
    if resource is not None and boot_mode == 'tater':
        matches = [item for item in table.values() if item['name'] == 'resource']
        if len(matches) != 1:
            raise RuntimeError('Expected the original Vita Pro resource partition')
        resource_partition = matches[0]
    mutable = mutable_regions(table, boot_mode, root_partition, None if resource else boot_partition)
    if resource_partition:
        mutable += resource.mutable_logo_regions(base, resource_partition)
    original_protected = protected_digest(base, mutable)
    work.mkdir(parents=True, exist_ok=True)
    output.mkdir(parents=True, exist_ok=True)
    if shutil.disk_usage(work).free < 24 * 1024**3:
        raise RuntimeError('At least 24 GiB free is required for image assembly')
    rootfs = work / 'rootfs.img'
    copy_region(base, rootfs, table[root_partition]['offset'], table[root_partition]['bytes'])
    run('e2fsck', '-f', '-n', rootfs)
    original_identity = ext4_identity(rootfs)
    native_paths = (
        '/opt/muos/script/init/S99muos.sh', '/opt/muos/script/init/sysinit',
        '/opt/muos/config/boot/factory_reset', '/opt/muos/script/system/reset.sh',
    ) + ((
        f'/opt/muos/share/bootlogo/{resolution}/bootlogo.bmp',
        f'/opt/muos/share/theme/MustardOS/{resolution}/image/bootlogo.png',
    ) if boot_mode == 'native' else ())
    native_hashes = {}
    for path in native_paths:
        check = work / 'native-file.readback'
        check.unlink(missing_ok=True)
        run('debugfs', '-R', f'dump {quote(path)} {quote(check)}', rootfs)
        native_hashes[path] = digest(check)

    overlay = work / 'overlay'
    if overlay.exists():
        shutil.rmtree(overlay)
    apps = overlay / 'opt/muos/share/application'
    apps.mkdir(parents=True)
    with zipfile.ZipFile(application) as archive:
        # Keep the exact opened package identity if a local developer replaces
        # the pathname atomically while a separate image is being assembled.
        position = archive.fp.tell()
        archive.fp.seek(0)
        package_hash = hashlib.sha256()
        for block in iter(lambda: archive.fp.read(8 * 1048576), b''):
            package_hash.update(block)
        archive.fp.seek(position)
        application_sha256 = package_hash.hexdigest()
        for item in archive.infolist():
            parts = PurePosixPath(item.filename).parts
            if not parts or parts[0] != 'Tater Tube' or '..' in parts or item.filename.startswith('/'):
                raise RuntimeError('Unexpected application package path')
            if (item.external_attr >> 16) & 0o170000 not in (0, 0o100000):
                raise RuntimeError('Expected regular application files')
        archive.extractall(apps)
        for item in archive.infolist():
            (apps / item.filename).chmod((item.external_attr >> 16) & 0o777)
    app = apps / 'Tater Tube'
    app_release = json.loads((app / 'build-info.json').read_text())['ota']
    if (app_release['target'] != profile['id'] + '-muos2606-aarch64'
            or app_release['firmware'] != profile['firmware']
            or app_release['firmware_build'] != profile['firmware_build']):
        raise RuntimeError('Application package does not match the selected device')
    if (app / 'menu-test').exists() or not (app / 'player/bin/mpv.bin').is_file():
        raise RuntimeError('Use the production application with its private player')
    if boot_mode == 'tater':
        validate_module_runtimes(app)
    for row in (app / 'SHA256SUMS').read_text().splitlines():
        expected, name = row.split('  ', 1)
        if digest(app / name) != expected:
            raise RuntimeError(f'Application file checksum differs: {name}')

    def install(local, target, executable=False):
        destination = overlay / target.lstrip('/')
        destination.parent.mkdir(parents=True, exist_ok=True)
        shutil.copyfile(local, destination)
        destination.chmod(0o755 if executable else 0o644)

    if boot_mode == 'tater':
        install(source / 'packaging/muos/tater-start.sh', '/usr/bin/tater-muos-start', True)
        install(source / 'packaging/muos/ota-recover.py', '/usr/bin/tater-muos-update-recover', True)
        original_startup = work / 'S99muos-original.sh'
        run('debugfs', '-R', f'dump /opt/muos/script/init/S99muos.sh {quote(original_startup)}', rootfs)
        startup = overlay / 'opt/muos/script/init/S99muos.sh'
        startup.parent.mkdir(parents=True, exist_ok=True)
        startup.write_text(patch_startup(original_startup.read_text()))
        startup.chmod(0o755)
        install(source / 'packaging/muos/setup-screen.py', '/usr/bin/tater-muos-setup', True)
        for native_path, patch in (
            ('/opt/muos/script/system/factory.sh', patch_factory),
            ('/opt/muos/script/var/boot.sh', patch_boot_progress),
            ('/opt/muos/script/var/log.sh', patch_critical_failure),
            ('/opt/muos/script/init/async/S01init.sh', patch_first_boot_notice),
            ('/opt/muos/script/var/theme.sh', patch_splash_theme),
        ):
            original = work / ('original-' + Path(native_path).name)
            run('debugfs', '-R', f'dump {quote(native_path)} {quote(original)}', rootfs)
            destination = overlay / native_path.lstrip('/')
            destination.parent.mkdir(parents=True, exist_ok=True)
            destination.write_text(patch(original.read_text()))
            destination.chmod(0o755)
        startup_patch = {'before': digest(original_startup), 'after': digest(startup)}
        native_hashes['/opt/muos/script/init/S99muos.sh'] = startup_patch['after']
        for title, mode in [('Start Tater at Boot', '1'), ('Start Tater Recovery at Boot', '0')]:
            folder = apps / title
            folder.mkdir()
            shutil.copyfile(source / 'packaging/muos/boot-mode.sh', folder / 'mux_launch.sh')
            (folder / 'mux_launch.sh').chmod(0o755)
            (folder / 'boot-mode').write_text(mode + '\n')
    notice = overlay / 'opt/tater-tube'
    notice.mkdir(parents=True)
    (notice / 'NOTICE.txt').write_text(
        'Tater Tube experimental community image for Anbernic RG40XX H\n'
        'Based on muOS 2606.0 Andromeda db2a3bd0. This is an unofficial build.\n'
        'The original muOS device support and notices remain. First-boot preparation has Tater UI.\n'
        + ('Changes: Tater Tube app/private runtime/player only; native muOS startup.\n'
           if boot_mode == 'native' else
           'Changes: Tater Tube app/private runtime/player, boot artwork and startup.\n') +
        'Use Device Settings > Tater Recovery for the Tater recovery screen.\n'
        + ('Launch Tater Tube from muOS Applications.\n' if boot_mode == 'native' else
           'Choose Startup Menu under Tater Device Settings > Power.\n'
           'Add MUOS/tater-tube/no-autostart.txt on SD1 to start Tater Recovery.\n') +
        'Matching application/player source archives accompany this image.\n'
        'muOS source: ' + lock['source_url'] + '\n')
    base_reference = overlay / 'opt/tater-tube/base.lock.json'
    base_reference.parent.mkdir(parents=True, exist_ok=True)
    base_reference.write_text(json.dumps(lock, indent=2) + '\n')
    install(app / 'build-info.json', '/opt/tater-tube/application-build.json')
    version = re.search(r'project\(TaterTube VERSION ([\d.]+)', (source / 'CMakeLists.txt').read_text())[1]
    release = overlay / 'etc/tater-tube-release'
    release.parent.mkdir(exist_ok=True)
    release.write_text(f'TATER_TUBE_VERSION={version}\nBASE=muOS_2606.0_ANDROMEDA\nDEVICE={profile["board"]}\n')

    if boot_mode == 'tater':
        from PIL import Image

        width, height = profile['display']['width'], profile['display']['height']
        size = (width, height)
        artwork = firmware_splash(source, size)
        bootlogo = work / 'tater-bootlogo.bmp'
        if profile['id'] == 'rg40xxh':
            # Preserve the working RG40XX H's exact boot bitmap header/format.
            template = work / 'original-bootlogo.bmp'
            run('debugfs', '-R', f'dump /opt/muos/share/bootlogo/{resolution}/bootlogo.bmp {quote(template)}', rootfs)
            bitmap = bytearray(template.read_bytes())
            offset = struct.unpack_from('<I', bitmap, 10)[0]
            w, h, planes, depth = struct.unpack_from('<iiHH', bitmap, 18)
            compression = struct.unpack_from('<I', bitmap, 30)[0]
            if bitmap[:2] != b'BM' or (w, h, planes, depth, compression) != (width, height, 1, 24, 0):
                raise RuntimeError('Unexpected upstream boot bitmap format')
            pixels = artwork.transpose(Image.Transpose.FLIP_TOP_BOTTOM).tobytes('raw', 'BGR')
            if len(bitmap) - offset != len(pixels):
                raise RuntimeError('Unexpected bitmap pixel layout')
            bitmap[offset:] = pixels
            bootlogo.write_bytes(bitmap)
        else:
            artwork.save(bootlogo, format='BMP')
        install(bootlogo, f'/opt/muos/share/bootlogo/{resolution}/bootlogo.bmp')
        theme_logo = overlay / f'opt/muos/share/theme/MustardOS/{resolution}/image/bootlogo.png'
        theme_logo.parent.mkdir(parents=True, exist_ok=True)
        artwork.save(theme_logo)
        splash_dir = overlay / f'opt/tater-tube/splash/{resolution}'
        splash_dir.mkdir(parents=True, exist_ok=True)
        for role in ('bootlogo', 'shutdown', 'reset', 'load'):
            artwork.save(splash_dir / (role + '.png'))
        firmware_splash(source, size, reboot=True).save(splash_dir / 'reboot.png')
        if resource_partition:
            resource_logo = work / 'tater-resource-logo.bmp'
            artwork.transpose(Image.Transpose.ROTATE_90).save(resource_logo, format='BMP')

    new_roots = ('opt/tater-tube', 'opt/muos/share/application/Tater Tube',
                 'opt/muos/share/application/Start Tater at Boot',
                 'opt/muos/share/application/Start muOS at Boot')
    commands = []
    for folder in sorted((p for p in overlay.rglob('*') if p.is_dir()), key=lambda p: len(p.parts)):
        relative = folder.relative_to(overlay).as_posix()
        if any(relative == prefix or relative.startswith(prefix + '/') for prefix in new_roots):
            commands.append(f'mkdir {quote("/" + relative)}')
    existing = {f'opt/muos/share/bootlogo/{resolution}/bootlogo.bmp',
                f'opt/muos/share/theme/MustardOS/{resolution}/image/bootlogo.png'}
    payload = {}
    for file in sorted(p for p in overlay.rglob('*') if p.is_file()):
        relative = file.relative_to(overlay).as_posix()
        destination = '/' + relative
        if relative in existing:
            commands.append(f'rm {quote(destination)}')
        commands.append(f'write {quote(file)} {quote(destination)}')
        mode = 0o100755 if file.stat().st_mode & 0o111 else 0o100644
        commands.append(f'sif {quote(destination)} mode 0{mode:o}')
        payload[relative] = digest(file)
    if boot_mode == 'native':
        validate_native_payload(payload)
    batch = work / 'overlay.debugfs'
    batch.write_text('\n'.join(commands) + '\n')
    if filesystem_writer == 'kernel':
        count = install_through_kernel(rootfs, overlay, work, audit=boot_mode == 'tater')
        if boot_mode == 'tater':
            shutil.copyfile(work / 'runtime-abi.log', output / 'runtime-abi.log')
        (output / 'filesystem-write.log').write_text(
            f'Installed {count} files through a mounted Linux ext4 filesystem.\n'
            'Unmount completed. No offline metadata writes or automatic repairs performed.\n')
    elif filesystem_writer == 'debugfs':
        with (output / 'filesystem-write.log').open('w') as log:
            run('debugfs', '-w', '-f', batch, rootfs, stdout=log, stderr=subprocess.STDOUT)
        repair = subprocess.run(['e2fsck', '-f', '-y', str(rootfs)], capture_output=True, text=True)
        if repair.returncode not in (0, 1):
            raise RuntimeError('Legacy filesystem repair failed')
    else:
        raise ValueError('Unknown filesystem writer')
    check = subprocess.run(['e2fsck', '-f', '-n', str(rootfs)], capture_output=True, text=True)
    (output / 'filesystem-check.log').write_text(check.stdout + check.stderr)
    if check.returncode != 0:
        raise RuntimeError('Read-only filesystem consistency check failed')
    if ext4_identity(rootfs) != original_identity:
        raise RuntimeError('Filesystem format, feature bits or UUID changed')
    readback = work / 'readback'
    if readback.exists():
        shutil.rmtree(readback)
    readback.mkdir()
    run('debugfs', '-R', f'rdump {quote("/opt/muos/share/application/Tater Tube")} {quote(readback)}', rootfs)
    for file in app.rglob('*'):
        if file.is_file() and digest(readback / 'Tater Tube' / file.relative_to(app)) != digest(file):
            raise RuntimeError('Application filesystem readback differs')
    for relative in payload:
        if relative.startswith('opt/muos/share/application/Tater Tube/'):
            continue
        check = work / 'file.readback'
        check.unlink(missing_ok=True)
        run('debugfs', '-R', f'dump {quote("/" + relative)} {quote(check)}', rootfs)
        if digest(check) != payload[relative]:
            raise RuntimeError(f'Filesystem payload readback differs: {relative}')
    for path, expected in native_hashes.items():
        check = work / 'native-file.readback'
        check.unlink(missing_ok=True)
        run('debugfs', '-R', f'dump {quote(path)} {quote(check)}', rootfs)
        if digest(check) != expected:
            raise RuntimeError('Native boot file changed: ' + path)

    if boot_mode == 'native':
        suffix = 'native-v3-launch-fix-test' if filesystem_writer == 'kernel' else 'native-v2-test'
    else:
        revision = json.loads((app / 'build-info.json').read_text())['ota']['revision']
        suffix = f'complete-v{revision}-test' if filesystem_writer == 'kernel' else 'test'
    if release_tag:
        if not re.fullmatch(re.escape('v' + version) + r'(?:-[0-9A-Za-z]+(?:[.-][0-9A-Za-z]+)*)?', release_tag):
            raise ValueError('Release tag must match the application version')
        candidate = output / f'Tater-Tube-{release_tag}-{profile["id"]}-muos2606.img'
    else:
        candidate = output / f'Tater-Tube-{version}-{profile["id"]}-muos2606-{suffix}.img'
    shutil.copyfile(base, candidate)
    copy_region(rootfs, candidate, 0, table[root_partition]['bytes'], table[root_partition]['offset'])
    if resource_partition:
        resource.install_resource_logos(candidate, resource_partition, resource_logo)
    elif boot_mode == 'tater':
        run('mcopy', '-o', '-i', f'{candidate}@@{table[boot_partition]["offset"]}', bootlogo, '::bootlogo.bmp')
        boot_check = work / 'boot.readback.bmp'
        run('mcopy', '-o', '-i', f'{candidate}@@{table[boot_partition]["offset"]}', '::bootlogo.bmp', boot_check)
        if digest(boot_check) != digest(bootlogo):
            raise RuntimeError('Boot artwork readback differs')
    boot_image = work / 'boot-resource.img'
    copy_region(candidate, boot_image, table[boot_partition]['offset'], table[boot_partition]['bytes'])
    run('fsck.fat', '-n', boot_image)
    if partitions(candidate) != table or protected_digest(candidate, mutable) != original_protected:
        raise RuntimeError('Bootloader, environment, kernel, partition table or clean userdata changed')
    raw_hash = digest(candidate)
    run('pigz', '-k', '-f', '-n', '-6', '-p', '4', candidate)
    compressed = candidate.with_suffix('.img.gz')
    run('pigz', '-t', compressed)
    metadata = {
        'name': 'Tater Tube muOS image', 'version': version,
        'target': profile['name'], 'device_id': profile['id'], 'base': lock,
        'boot_mode': boot_mode, 'custom_boot_artwork': boot_mode == 'tater',
        'application_archive_sha256': application_sha256,
        'filesystem_writer': filesystem_writer,
        'filesystem_identity': original_identity,
        'native_boot_file_sha256': native_hashes,
        'native_startup_patch': startup_patch if boot_mode == 'tater' else None,
        'bytes': candidate.stat().st_size, 'sha256': raw_hash,
        'compressed_bytes': compressed.stat().st_size, 'compressed_sha256': digest(compressed),
        'partition_layout': table, 'protected_regions_sha256': original_protected,
        'validation': {'source_base_hash': 'passed', 'gpt_crc_and_layout': 'passed',
                       'native_runtime_linking': 'passed' if boot_mode == 'tater' and filesystem_writer == 'kernel' else 'not run',
                       'bootloader_environment_kernel_userdata_preserved': 'passed',
                       'application_file_readback': 'passed', 'ext4_and_fat_checks': 'passed',
                       'filesystem_format_preserved': 'passed',
                       'gzip_integrity': 'passed', 'fresh_card_hardware_boot': 'pending user test'},
        'rootfs_payload': payload,
    }
    (output / 'build-info.json').write_text(json.dumps(metadata, indent=2) + '\n')
    (output / 'SHA256SUMS.txt').write_text(''.join(
        f'{digest(p)}  {p.name}\n' for p in (candidate, compressed, output / 'build-info.json')))
    if 'RG40XXH_OUTPUT_UID' in os.environ:
        for file in output.iterdir():
            if file.is_file():
                os.chown(file, int(os.environ['RG40XXH_OUTPUT_UID']), int(os.environ['RG40XXH_OUTPUT_GID']))
    print('Created flashable test image:', compressed, flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    for name in ('source', 'base', 'application', 'work', 'output'):
        parser.add_argument('--' + name, type=Path, required=True)
    parser.add_argument('--boot-mode', choices=('native', 'tater'), default='native',
                        help='Keep native muOS boot by default; tater reproduces the failed custom boot variant')
    parser.add_argument('--filesystem-writer', choices=('kernel', 'debugfs'), default='kernel',
                        help='Use normal Linux filesystem writes; debugfs reproduces legacy builds')
    parser.add_argument('--release-tag')
    parser.add_argument('--device', default='rg40xxh')
    parser.add_argument('--base-layout', type=Path)
    args = parser.parse_args()
    build(args.source.resolve(), args.base.resolve(), args.application.resolve(),
          args.work.resolve(), args.output.resolve(), args.boot_mode, args.filesystem_writer, args.release_tag, args.device, args.base_layout)
