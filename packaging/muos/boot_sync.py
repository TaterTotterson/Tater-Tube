"""Install the display artwork of a committed Tater OTA, including upgrades from 2.0.0."""
import fcntl
import hashlib
import json
import os
from pathlib import Path
import runpy
import shutil
import struct
import subprocess
import tempfile


def replace_file(path, contents, *, fat=False):
    """Keep the current file in place until a complete replacement is durable."""
    if path.is_symlink():
        raise ValueError('Unexpected artwork link: ' + str(path))
    if path.is_file() and path.read_bytes() == contents:
        return
    fd, name = tempfile.mkstemp(dir=path.parent, prefix='.tater-art-')
    try:
        with os.fdopen(fd, 'wb') as stream:
            if not fat:  # FAT permissions are fixed at mount time.
                os.fchmod(fd, 0o644)
            stream.write(contents)
            stream.flush()
            os.fsync(fd)
        if Path(name).read_bytes() != contents:
            raise IOError('Artwork readback failed: ' + str(path))
        os.replace(name, path)
        directory = os.open(path.parent, os.O_RDONLY | os.O_DIRECTORY)
        try:
            os.fsync(directory)
        finally:
            os.close(directory)
    finally:
        Path(name).unlink(missing_ok=True)


def pixels(bitmap, size):
    offset = struct.unpack_from('<I', bitmap, 10)[0]
    fields = struct.unpack_from('<iiHHI', bitmap, 18)
    if (bitmap[:2] != b'BM' or offset < 54 or fields != (*size, 1, 24, 0)
            or len(bitmap) - offset != size[0] * size[1] * 3):
        raise ValueError('Unexpected boot bitmap layout')
    return bitmap[offset:]


def apply_vita(logo):
    # Use the native 2606 helper. It backs up the resource partition and checks
    # the rotated bitmap against BOTH logo slots before writing either one.
    subprocess.run(['/opt/muos/script/device/rg-vita-pro/bootlogo.sh', 'apply', str(logo)],
                   check=True, timeout=90)


def install(app, profile, state, root):
    size = tuple(profile['display'][k] for k in ('width', 'height'))
    resolution = '%dx%d' % size
    muos = root / 'opt/muos'
    splash = root / 'opt/tater-tube/splash' / resolution
    boot = root / 'mnt/boot'
    vita = profile['board'] == 'rg-vita-pro'
    if not boot.is_mount() or boot.is_symlink():
        raise RuntimeError('Boot storage is not mounted')
    if not splash.is_dir() or splash.is_symlink():
        raise RuntimeError('Missing Tater firmware splash folder')
    folder = app / 'artwork'
    logo, restart = [(folder / name).read_bytes() for name in ('bootlogo.png', 'reboot.png')]
    for image in (logo, restart):
        if image[:8] != b'\x89PNG\r\n\x1a\n' or struct.unpack_from('>II', image, 16) != size:
            raise ValueError('Unexpected splash dimensions')
    bitmap = (folder / 'bootlogo.bmp').read_bytes()
    rgb = pixels(bitmap, size)
    default = muos / 'share/bootlogo' / resolution / 'bootlogo.bmp'
    theme = muos / 'share/theme/MustardOS' / resolution / 'image/bootlogo.png'
    if not default.is_file():
        raise RuntimeError('Missing native boot logo')
    if profile['board'] == 'rg40xx-h':
        # Preserve the vendor-specific DIB header, as in the SD image builder.
        template = default.read_bytes()
        pixels(template, size)
        bitmap = template[:-len(rgb)] + rgb

    # A firmware theme refresh can copy the default back to the boot volume.
    # Keep its source and the native Tater renderer in sync.
    active = boot / 'bootlogo.bmp'
    if not vita:
        original = active.read_bytes()
        pixels(original, size)
        if original != bitmap:
            if shutil.disk_usage(boot).free < len(bitmap) + 65536:
                raise RuntimeError('Insufficient room for a safe boot logo replacement')
            backup = state / 'original-bootlogo.bmp'
            if not backup.exists():
                replace_file(backup, original)
    replace_file(default, bitmap)
    if theme.is_file():
        replace_file(theme, logo)
    for role in ('bootlogo', 'load', 'reset', 'shutdown'):
        replace_file(splash / (role + '.png'), logo)
    replace_file(splash / 'reboot.png', restart)
    if vita:
        apply_vita(default)
    else:
        replace_file(active, bitmap, fat=True)


def after_update(app, run, root=Path('/')):
    """Return False while the old updater owns the transaction, True once done."""
    muos = root / 'opt/muos'
    state = muos / 'config/tater-ota'
    with (run / 'update.lock').open('a') as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            return False
        if (state / 'pending.json').exists():
            return False
        result = state / 'last-result.json'
        if not result.is_file():
            return True  # Fresh SD images already have the native artwork.
        installed = json.loads(result.read_text())
        info = json.loads((app / 'build-info.json').read_text())
        release = info['ota']
        if installed.get('status') != 'installed' or any(
                installed.get(k) != release[k] for k in ('app_version', 'revision')):
            return True
        marker = state / 'installed-artwork'
        art = info['artwork']
        stamp = json.dumps(art, sort_keys=True).encode()
        if marker.is_file() and marker.read_bytes() == stamp:
            return True
        device = runpy.run_path(str(app / 'device-profile.py'))
        profile = device['load'](app / 'device-profile.json')
        device['check'](profile, muos)
        if release['target'] != profile['target']:
            raise ValueError('Mismatched artwork target')
        for name in ('bootlogo.png', 'bootlogo.bmp', 'reboot.png'):
            if hashlib.sha256((app / 'artwork' / name).read_bytes()).hexdigest() != art[name]:
                raise ValueError('Invalid artwork checksum: ' + name)
        install(app, profile, state, root)
        replace_file(marker, stamp)
        return True
