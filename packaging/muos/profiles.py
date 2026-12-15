#!/usr/bin/env python3
"""Pinned muOS device profiles shared by the image, app and release builders."""
import argparse
import json
from pathlib import Path
import re


def catalog(source):
    value = json.loads((Path(source) / 'packaging/muos/devices.json').read_text())
    if value.get('schema_version') != 1:
        raise ValueError('Unknown muOS device catalog version')
    return value


def device(source, name='rg40xxh'):
    data = catalog(source)
    matches = [p for p in data['devices'] if name in (p['id'], p['board'])]
    if len(matches) != 1:
        raise ValueError('Unknown or excluded muOS device: ' + name)
    profile = matches[0]
    if not profile['builtin_wifi'] or profile['architecture'] != 'aarch64':
        raise ValueError('This image target requires built-in Wi-Fi and ARM64')
    for key in ('id', 'board'):
        if not re.fullmatch(r'[a-z0-9-]+', profile[key]):
            raise ValueError('Invalid muOS device ID')
    return {**profile, 'source_revision': data['source_revision'], 'source_url': data['source_url']}


def runtime_profile(source, name='rg40xxh', repository='TaterTotterson/Tater-Tube-Retro'):
    value = device(source, name)
    return {key: value[key] for key in ('id', 'name', 'board', 'architecture', 'firmware',
            'firmware_build', 'display', 'builtin_wifi', 'bluetooth', 'sticks', 'clamshell',
            'controller_mapping', 'rgb_lighting')} | {
                'schema_version': 1, 'base_sha256': value['base']['sha256'],
                'sdl_video_driver': 'mali' if value['board'].startswith('rg') and value['board'] != 'rg-vita-pro' else '',
                'target': value['id'] + '-muos2606-aarch64',
                'manifest_url': f'https://github.com/{repository}/releases/download/{value["id"]}-stable/{value["id"]}-update-manifest.json'}


def release_info(source, name='rg40xxh', repository='TaterTotterson/Tater-Tube-Retro'):
    value = runtime_profile(source, name, repository)
    common = json.loads((Path(source) / 'packaging/muos/ota-release.json').read_text())
    return {**common, **{key: value[key] for key in ('target', 'firmware', 'firmware_build', 'manifest_url')},
            'device_id': value['id'], 'device_name': value['name'], 'board': value['board']}


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=Path(__file__).resolve().parents[2])
    parser.add_argument('--device', default='rg40xxh')
    parser.add_argument('--runtime', action='store_true')
    args = parser.parse_args()
    print(json.dumps((runtime_profile if args.runtime else device)(args.source, args.device), indent=2))
