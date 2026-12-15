#!/usr/bin/env python3
"""Produce an immutable handheld OTA package and its HTTPS update-channel manifest."""
import argparse
import hashlib
import importlib.util
import json
from pathlib import Path
import re
import shutil
import zipfile

SPEC = importlib.util.spec_from_file_location('ota', Path(__file__).with_name('ota-update.py'))
ota = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(ota)


def digest(path):
    value = hashlib.sha256()
    with path.open('rb') as stream:
        for block in iter(lambda: stream.read(1024 * 1024), b''): value.update(block)
    return value.hexdigest()


def build(application, output, repository, release_tag=None, source_archive=None):
    if not re.fullmatch(r'[A-Za-z0-9_.-]+/[A-Za-z0-9_.-]+', repository):
        raise ValueError('Invalid GitHub repository')
    with zipfile.ZipFile(application) as archive:
        files, checksums, unpacked = ota.package_files(archive)
        info = json.loads(archive.read(files['build-info.json']))
        release = info['ota']
        device_id = release.get('device_id', 'rg40xxh')
        if not re.fullmatch(r'[a-z0-9-]+', device_id) or release['target'] != device_id + '-muos2606-aarch64':
            raise ValueError('Invalid device identity in application metadata')
        tag = f'{device_id}-v{release["app_version"]}-r{release["revision"]}'
        if release_tag:
            # Normal repository releases carry both Pi and handheld assets.
            version_tag = 'v' + release['app_version']
            if release_tag != tag and not re.fullmatch(
                    re.escape(version_tag) + r'(?:-[0-9A-Za-z]+(?:[.-][0-9A-Za-z]+)*)?', release_tag):
                raise ValueError('Release tag must match the application version: ' + version_tag)
            tag = release_tag
        name = f'Tater-Tube-{release["app_version"]}-r{release["revision"]}-{device_id}-muos2606-ota.muxapp'
        manifest = {key: release[key] for key in ('schema_version', 'target', 'firmware',
                    'firmware_build', 'app_version', 'revision')}
        manifest.update({'release_tag': tag,
                         'archive_url': f'https://github.com/{repository}/releases/download/{tag}/{name}',
                         'archive_bytes': application.stat().st_size,
                         'archive_sha256': digest(application), 'unpacked_bytes': unpacked,
                         'source_sha256': info.get('application_source_sha256', ''),
                         'notes': release.get('notes', ['Updates Tater Tube for RG40XX H.'])})
        if source_archive:
            manifest['source_archive_sha256'] = digest(source_archive)
            manifest['source_archive_bytes'] = source_archive.stat().st_size
        ota.validate_manifest(manifest, release)
        ota.verify_release_metadata(archive, files, manifest)
        for path, expected in checksums.items():
            value = hashlib.sha256()
            with archive.open(files[path]) as stream:
                for block in iter(lambda: stream.read(1024 * 1024), b''): value.update(block)
            if value.hexdigest() != expected: raise ValueError('Package checksum mismatch: ' + path)
    output.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(application, output / name)
    manifest_path = output / (device_id + '-update-manifest.json')
    manifest_path.write_text(json.dumps(manifest, indent=2) + '\n')
    assets = [output / name, manifest_path]
    if source_archive:
        source_name = name.replace('-ota.muxapp', '-source.tar.gz')
        shutil.copyfile(source_archive, output / source_name)
        assets.append(output / source_name)
    (output / 'SHA256SUMS.txt').write_text(''.join(f'{digest(path)}  {path.name}\n' for path in assets))
    (output / 'release-notes.md').write_text(
        '# Tater Tube for ' + release.get('device_name', 'Anbernic RG40XX H') + '\n\n' + '\n'.join('- ' + note for note in manifest['notes'])
        + '\n\nInstall from **Settings → System → Check For Updates** on an OTA-enabled Tater image.\n'
        + 'Tater verifies the package, preserves settings, saves and cached ROMs, and restarts.\n'
        + 'This package requires the matching Tater muOS 2606.0 / db2a3bd0 device image.\n'
        + 'Existing images without OTA support need the one-time bootstrap or a fresh OTA-enabled image.\n')
    return manifest


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--application', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--repository', default='TaterTotterson/Tater-Tube-Retro')
    parser.add_argument('--release-tag')
    parser.add_argument('--source-archive', type=Path)
    args = parser.parse_args()
    result = build(args.application, args.output, args.repository, args.release_tag, args.source_archive)
    print(json.dumps({'release_tag': result['release_tag'], 'sha256': result['archive_sha256'],
                      'bytes': result['archive_bytes']}))
