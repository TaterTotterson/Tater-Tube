#!/usr/bin/env python3
"""Patch only logo slots in the Vita Pro's existing Rockchip resource image."""
import hashlib
import struct


def resource_entries(image, partition):
    start, length = partition['offset'], partition['bytes']
    with image.open('rb') as stream:
        stream.seek(start)
        header = stream.read(512)
        if header[:4] != b'RSCE' or not header[9] or not header[10]:
            raise ValueError('Unknown Rockchip resource image')
        result = []
        for index in range(128):
            offset = (header[9] + index * header[10]) * 512
            if offset + 512 > length:
                raise ValueError('Resource table exceeds its partition')
            stream.seek(start + offset)
            entry = stream.read(512)
            if entry[:4] != b'ENTR':
                break
            name = entry[4:224].split(b'\0', 1)[0].decode('ascii')
            hashed, block, size = struct.unpack_from('<III', entry, 256)
            if block * 512 < offset + 512 or block * 512 >= length:
                raise ValueError('Resource entry exceeds its slot')
            if block * 512 + size > length and name not in ('logo.bmp', 'logo_kernel.bmp'):
                raise ValueError('Non-logo resource entry exceeds its partition')
            result.append({'name': name, 'hashed': hashed, 'offset': start + block * 512,
                           'size': size, 'size_field': start + offset + 264})
    if len({entry['name'] for entry in result}) != len(result):
        raise ValueError('Duplicate resource entries')
    if len({entry['offset'] for entry in result}) != len(result):
        raise ValueError('Overlapping resource payloads')
    table_end = start + (header[9] + len(result) * header[10]) * 512
    if any(entry['offset'] < table_end for entry in result):
        raise ValueError('Resource payload overlaps its entry table')
    for entry in result:
        entry['capacity'] = min([other['offset'] for other in result if other['offset'] > entry['offset']]
                                + [start + length]) - entry['offset']
        # The pinned Vita resource records a 32-bit kernel logo extending past
        # its partition. Match the upstream updater: bound the replacement by
        # the actual slot, then replace the stale length with the new BMP size.
        # Never permit another resource (especially the DTB) to overlap a slot.
        if entry['size'] > entry['capacity'] and entry['name'] not in ('logo.bmp', 'logo_kernel.bmp'):
            raise ValueError('Overlapping resource entries')
    return result


def logo_slots(image, partition):
    entries = resource_entries(image, partition)
    logos = [entry for entry in entries if entry['name'] in ('logo.bmp', 'logo_kernel.bmp')]
    if len(logos) != 2 or any(entry['hashed'] for entry in logos):
        raise ValueError('Missing or hashed Rockchip logo slots')
    return logos


def mutable_logo_regions(image, partition):
    regions = []
    for entry in logo_slots(image, partition):
        regions.extend([(entry['offset'], entry['offset'] + entry['capacity']),
                        (entry['size_field'], entry['size_field'] + 4)])
    return regions


def install_resource_logos(image, partition, bitmap):
    data = bitmap.read_bytes()
    if data[:2] != b'BM':
        raise ValueError('Expected a BMP boot logo')
    entries = logo_slots(image, partition)
    if any(len(data) > entry['capacity'] for entry in entries):
        raise ValueError('Tater artwork does not fit the original boot logo slots')
    with image.open('r+b') as stream:
        for entry in entries:
            stream.seek(entry['offset'])
            stream.write(data)
            stream.seek(entry['size_field'])
            stream.write(struct.pack('<I', len(data)))
    with image.open('rb') as stream:
        for entry in logo_slots(image, partition):
            stream.seek(entry['offset'])
            if stream.read(entry['size']) != data:
                raise ValueError('Boot logo resource readback differs')
    return hashlib.sha256(data).hexdigest()
