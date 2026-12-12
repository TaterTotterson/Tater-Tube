#!/usr/bin/env python3
"""Select an RG40XX H panel in the official DDR3 image without changing its OS.

Runs in the release builder. Only image files are accessed, never physical disks.
"""
import argparse
import gzip
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import struct
import subprocess


def run(*args, **kwargs):
    print('+', ' '.join(str(arg) for arg in args), flush=True)
    return subprocess.run([str(arg) for arg in args], check=True, **kwargs)


def capture(*args):
    return run(*args, stdout=subprocess.PIPE, text=True).stdout


def digest(path, algorithm='sha256'):
    with path.open('rb') as stream:
        return hashlib.file_digest(stream, algorithm).hexdigest()


def prefix_digest(image, count):
    with image.open('rb') as stream:
        return hashlib.sha256(stream.read(count)).hexdigest()


def build(source, base, work, output, panel):
    lock = json.loads((source / 'packaging/rg40xxh/boot-test.lock.json').read_text())
    if digest(base) != lock['sha256']:
        raise RuntimeError('Official DDR3 download checksum mismatch')
    work.mkdir(parents=True, exist_ok=True)
    output.mkdir(parents=True, exist_ok=True)
    if shutil.disk_usage(work).free < 8 * 1024**3:
        raise RuntimeError('At least 8 GiB of packaging space is required')
    image = work / 'baseline.img'
    with gzip.open(base, 'rb') as reader, image.open('wb') as writer:
        shutil.copyfileobj(reader, writer, 1024 * 1024)
    with image.open('rb') as reader:
        mbr = reader.read(512)
    kind, first, sectors = struct.unpack_from('<B3xII', mbr, 450)
    offset, length = first * 512, sectors * 512
    if mbr[510:512] != b'\x55\xaa' or kind != 0x0c or offset != 16777216:
        raise RuntimeError('Unexpected official image partition layout')
    if offset + length > image.stat().st_size:
        raise RuntimeError('Truncated official image')
    bootloader_sha256 = prefix_digest(image, offset)
    disk = f'{image}@@{offset}'
    boot = capture('mtype', '-i', disk, '::extlinux/extlinux.conf')
    if len(re.findall(r'^\s*FDT\s+/dtb\.img\s*$', boot, re.M)) != 1:
        raise RuntimeError('Expected standard FDT /dtb.img boot selection')
    if not re.search(r'^\s*FDTOVERLAYS\s+.*ddr3', boot, re.M | re.I):
        raise RuntimeError('Expected DDR3 memory overlay')
    (output / 'extlinux.conf').write_text(boot)
    trees = {
        'standard': 'sun50i-h700-anbernic-rg40xx-h.dtb',
        'v2': 'sun50i-h700-anbernic-rg40xx-h-v2-panel.dtb',
    }
    for variant, name in trees.items():
        path = output / f'dtb-{variant}.img'
        run('mcopy', '-o', '-i', disk, f'::device_trees/{name}', path)
        data = path.read_bytes()
        if data[:4] != b'\xd0\x0d\xfe\xed' or struct.unpack_from('>I', data, 4)[0] != len(data):
            raise RuntimeError(f'Invalid {variant} device tree')
    selected = output / f'dtb-{panel}.img'
    run('mcopy', '-o', '-i', disk, selected, '::dtb.img')
    readback = work / 'dtb.readback'
    run('mcopy', '-o', '-i', disk, '::dtb.img', readback)
    if digest(selected) != digest(readback):
        raise RuntimeError('Selected root device tree readback differs')
    if capture('mtype', '-i', disk, '::extlinux/extlinux.conf') != boot:
        raise RuntimeError('Official boot configuration changed')
    checksums = {}
    for name in ('KERNEL', 'SYSTEM'):
        expected = capture('mtype', '-i', disk, f'::{name}.md5').split()[0].lower()
        payload = work / f'{name}.readback'
        run('mcopy', '-o', '-i', disk, f'::{name}', payload)
        if digest(payload, 'md5') != expected:
            raise RuntimeError(f'{name} differs from official checksum')
        checksums[name] = {'md5': expected, 'sha256': digest(payload)}
        payload.unlink()
    if prefix_digest(image, offset) != bootloader_sha256:
        raise RuntimeError('Official DDR3 bootloader/partition table changed')
    partition = work / 'fat-check.img'
    with image.open('rb') as reader, partition.open('wb') as writer:
        reader.seek(offset)
        remaining = length
        while remaining:
            block = reader.read(min(remaining, 1024 * 1024))
            if not block:
                raise RuntimeError('Truncated FAT partition')
            writer.write(block)
            remaining -= len(block)
    run('fsck.fat', '-n', partition)
    partition.unlink()
    name = f'ROCKNIX-rg40xxh-ddr3-{panel}-{lock["release"]}-boot-test.img.gz'
    result = output / name
    partial = output / (name + '.partial')
    with image.open('rb') as reader, partial.open('wb') as raw:
        with gzip.GzipFile(filename='', fileobj=raw, mode='wb', compresslevel=6, mtime=0) as writer:
            shutil.copyfileobj(reader, writer, 1024 * 1024)
    print('Checking compressed image integrity', flush=True)
    uncompressed_digest = hashlib.sha256()
    uncompressed_bytes = 0
    with gzip.open(partial, 'rb') as reader:
        for block in iter(lambda: reader.read(1024 * 1024), b''):
            uncompressed_digest.update(block)
            uncompressed_bytes += len(block)
    if uncompressed_digest.hexdigest() != digest(image) or uncompressed_bytes != image.stat().st_size:
        raise RuntimeError('Compressed image readback differs')
    partial.replace(result)
    metadata = {
        'purpose': 'Plain ROCKNIX hardware boot test before Tater Tube integration',
        'base_release': lock, 'device': 'rg40xxh', 'memory': 'LPDDR3', 'panel': panel,
        'panel_revision_confirmed': False, 'hardware_tested': False,
        'status': 'hardware-boot-test-pending', 'application_included': False,
        'image': name, 'compressed_bytes': result.stat().st_size,
        'uncompressed_bytes': uncompressed_bytes,
        'uncompressed_sha256': uncompressed_digest.hexdigest(),
        'image_sha256': digest(result), 'boot_prefix_sha256': bootloader_sha256,
        'selected_dtb_sha256': digest(selected), 'official_payloads': checksums,
        'validation': {
            'official_download_sha256': 'passed', 'official_ddr3_bootloader_preserved': 'passed',
            'official_kernel_and_system_md5': 'passed', 'root_dtb_readback': 'passed',
            'official_extlinux_and_ddr3_overlay_preserved': 'passed',
            'fat_filesystem': 'passed', 'gzip_crc_size_and_content': 'passed',
        },
    }
    info = output / 'build-info.json'
    info.write_text(json.dumps(metadata, indent=2) + '\n')
    artifacts = [result, info, output / 'extlinux.conf', output / 'dtb-standard.img', output / 'dtb-v2.img']
    sums = output / 'SHA256SUMS.txt'
    sums.write_text(''.join(f'{digest(path)}  {path.name}\n' for path in artifacts))
    if 'RG40XXH_OUTPUT_UID' in os.environ:
        for path in artifacts + [sums]:
            os.chown(path, int(os.environ['RG40XXH_OUTPUT_UID']), int(os.environ['RG40XXH_OUTPUT_GID']))
    image.unlink()
    readback.unlink()
    print('Prepared boot-test image:', result, flush=True)


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, required=True)
    parser.add_argument('--base-image', type=Path, required=True)
    parser.add_argument('--work', type=Path, required=True)
    parser.add_argument('--output', type=Path, required=True)
    parser.add_argument('--panel', choices=('standard', 'v2'), default='standard')
    args = parser.parse_args()
    build(args.source.resolve(), args.base_image.resolve(), args.work.resolve(), args.output.resolve(), args.panel)
