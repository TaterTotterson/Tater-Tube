#!/usr/bin/env python3
"""Package existing boot artwork for muOS; never accesses cards or devices."""

import argparse
import hashlib
import json
from pathlib import Path
import struct
import zipfile


def build(source, output):
    artwork_path = source / 'packaging/muos/branding/sunset-arcade-boot.png'
    artwork = artwork_path.read_bytes()
    if artwork[:16] != b'\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR':
        raise ValueError('Expected the existing PNG boot artwork')
    width, height = struct.unpack_from('>II', artwork, 16)
    if width * 3 != height * 4:
        raise ValueError('Expected 4:3 artwork for the RG40XX H')

    metadata = {
        'name': 'Tater Tube muOS boot artwork',
        'kind': 'artwork-only',
        'source': artwork_path.relative_to(source).as_posix(),
        'source_sha256': hashlib.sha256(artwork).hexdigest(),
        'dimensions': [width, height],
        'image_modified': False,
        'installed_muos_release': None,
        'requires': 'Installed muOS release with the MUOS/logo boot image picker',
        'documentation': 'https://muos.dev/tour/modules/muxlogo',
        'application_included': False,
        'flashable': False,
    }
    instructions = (
        'Tater Tube boot artwork for muOS\n\n'
        'This is an artwork package, not a flashable SD image or an installer.\n'
        'Check that your muOS release has the custom Boot Logo picker.\n'
        'Copy MUOS/logo/Tater Tube.png into MUOS/logo on your selected storage.\n'
        'Select it in Configuration > Customisation > Boot Logo.\n'
        'muOS converts the original 4:3 artwork for your screen.\n'
        'Installing a theme can replace your chosen boot logo.\n\n'
        'This package does not install Tater Tube, change startup/settings,\n'
        'or contain muOS firmware. It reuses the repository artwork unchanged.\n'
        'muOS documentation: https://muos.dev/tour/modules/muxlogo\n'
    )
    files = {
        'MUOS/logo/Tater Tube.png': artwork,
        'README.txt': instructions.encode(),
        'manifest.json': (json.dumps(metadata, indent=2) + '\n').encode(),
        'LICENSE': (source / 'LICENSE').read_bytes(),
    }
    files['SHA256SUMS'] = ''.join(
        f'{hashlib.sha256(data).hexdigest()}  {name}\n'
        for name, data in sorted(files.items())
    ).encode()
    output.mkdir(parents=True, exist_ok=True)
    archive = output / 'Tater-Tube-muos-boot-artwork.zip'
    temporary = output / (archive.name + '.partial')
    with zipfile.ZipFile(temporary, 'w', compression=zipfile.ZIP_DEFLATED) as writer:
        for name, data in sorted(files.items()):
            info = zipfile.ZipInfo(name, date_time=(1980, 1, 1, 0, 0, 0))
            info.compress_type = zipfile.ZIP_DEFLATED
            info.create_system = 3
            info.external_attr = 0o100644 << 16
            writer.writestr(info, data)
    with zipfile.ZipFile(temporary) as reader:
        if reader.testzip() is not None:
            raise RuntimeError('Archive integrity check failed')
        for name, data in files.items():
            if reader.read(name) != data:
                raise RuntimeError(f'Archive readback differs: {name}')
    temporary.replace(archive)
    checksum_path = output / (archive.name + '.sha256')
    checksum_path.write_text(
        f'{hashlib.sha256(archive.read_bytes()).hexdigest()}  {archive.name}\n'
    )
    print(archive)
    print('Verified unchanged 4:3 artwork, archive contents and checksums.')


if __name__ == '__main__':
    root = Path(__file__).resolve().parents[2]
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--output', type=Path, default=root / 'out/muos/branding')
    args = parser.parse_args()
    build(root, args.output.resolve())
