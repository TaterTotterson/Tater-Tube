#!/usr/bin/env python3
"""Publish complete tagged assets, then advance stable device update feeds."""
import argparse
import base64
import importlib.util
import json
import os
from pathlib import Path
import re
import subprocess

SPEC = importlib.util.spec_from_file_location('release_artifacts', Path(__file__).with_name('release-artifacts.py'))
release = importlib.util.module_from_spec(SPEC)
SPEC.loader.exec_module(release)


def gh(*arguments, data=None):
    return subprocess.check_output(['gh', *arguments], input=data)


def api_optional(path):
    result = subprocess.run(['gh', 'api', path], capture_output=True)
    if result.returncode:
        if b'HTTP 404' in result.stderr:
            return None
        raise RuntimeError(result.stderr.decode(errors='replace'))
    return json.loads(result.stdout)


def release_by_tag(repository, tag):
    metadata = api_optional(f'repos/{repository}/releases/tags/{tag}')
    if metadata is not None:
        return metadata
    # GitHub's by-tag endpoint does not return draft releases. The authenticated
    # release listing does; inspect every page and retain the numeric REST ID.
    pages = json.loads(gh('api', '--paginate', '--slurp',
                         f'repos/{repository}/releases?per_page=100'))
    matches = [item for page in pages for item in page if item['tag_name'] == tag]
    if len(matches) > 1:
        raise ValueError('Multiple releases have the same tag: ' + tag)
    return matches[0] if matches else None


def version(value):
    match = re.fullmatch(r'v?([0-9]+)\.([0-9]+)\.([0-9]+)', value)
    if not match:
        raise ValueError('Invalid stable feed version: ' + str(value))
    return tuple(int(n) for n in match.groups())


def feed_is_newer(incoming, existing, handheld=False):
    key = 'app_version' if handheld else 'version'
    left, right = version(incoming[key]), version(existing[key])
    if handheld:
        if incoming['target'] != existing['target']:
            raise ValueError('Cannot change an OTA channel to a different device target')
        left += (incoming['revision'],)
        right += (existing['revision'],)
    return left >= right


def channel_manifest(repository, channel, filename):
    metadata = release_by_tag(repository, channel)
    if metadata is None:
        return None
    if not any(asset['name'] == filename for asset in metadata['assets']):
        return None
    return json.loads(gh('release', 'download', channel, '--repo', repository,
                         '--pattern', filename, '--output', '-'))


def update_channel(repository, commit, channel, path, handheld=False):
    incoming = json.loads(path.read_text())
    existing = channel_manifest(repository, channel, path.name)
    if existing and not feed_is_newer(incoming, existing, handheld):
        print('Keeping newer OTA feed: ' + channel)
        return
    if release_by_tag(repository, channel) is None:
        gh('release', 'create', channel, '--repo', repository, '--target', commit,
           '--latest=false', '--title', channel + ' update channel',
           '--notes', 'OTA manifest only. Download flashable images from the numbered Tater Tube release.')
    gh('release', 'upload', channel, str(path), '--repo', repository, '--clobber')


def update_legacy_pi_feed(repository, path):
    # Older Pi clients read raw main rather than the new pi-stable release asset.
    # Update only this file using its API SHA; never push or rewrite branch history.
    repo = json.loads(gh('api', f'repos/{repository}'))
    branch = repo['default_branch']
    current = json.loads(gh('api', '--method', 'GET', f'repos/{repository}/contents/update-manifest.json', '-f', 'ref=' + branch))
    data = path.read_bytes()
    old_data = base64.b64decode(current['content'])
    if old_data == data:
        return
    if not feed_is_newer(json.loads(data), json.loads(old_data)):
        print('Keeping newer legacy Pi feed')
        return
    body = {'message': 'Update Pi OTA feed for ' + json.loads(data)['version'],
            'branch': branch, 'sha': current['sha'], 'content': base64.b64encode(data).decode()}
    gh('api', '--method', 'PUT', f'repos/{repository}/contents/update-manifest.json',
       '--input', '-', data=json.dumps(body).encode())


def publish(config, assets, notes, commit):
    repository, tag = config['repository'], config['tag']
    existing = release_by_tag(repository, tag)
    checksums = (assets / 'SHA256SUMS.txt').read_bytes()
    if existing and not existing['draft']:
        remote = gh('release', 'download', tag, '--repo', repository,
                    '--pattern', 'SHA256SUMS.txt', '--output', '-')
        if remote != checksums:
            raise ValueError('Published releases are immutable; use a new version tag')
        expected = {path.name: path.stat().st_size for path in assets.iterdir()}
        actual = {item['name']: item['size'] for item in existing['assets']}
        if expected != actual:
            raise ValueError('Published release assets do not match the verified build')
        print('Release already published; resuming OTA feed publication')
    else:
        if not existing:
            gh('release', 'create', tag, '--repo', repository, '--verify-tag', '--draft',
               '--latest=false', '--title', 'Tater Tube Retro ' + tag, '--notes-file', str(notes))
        # Upload everything while draft; incomplete builds never become an update feed.
        for path in sorted(assets.iterdir()):
            gh('release', 'upload', tag, str(path), '--repo', repository, '--clobber')
        stable = not config['prerelease']
        old_pi = channel_manifest(repository, 'pi-stable', 'update-manifest.json') if stable else None
        newest = stable and (old_pi is None or feed_is_newer(config['pi_manifest'], old_pi))
        gh('release', 'edit', tag, '--repo', repository, '--draft=false',
           '--prerelease=' + str(not stable).lower(), '--latest=' + str(newest).lower(),
           '--notes-file', str(notes))
    if config['prerelease']:
        print('Prerelease published; stable OTA feeds are unchanged')
        return
    update_channel(repository, commit, 'pi-stable', assets / 'update-manifest.json')
    for target in config['handhelds']:
        update_channel(repository, commit, target['ota_channel'], assets / target['ota_manifest'], handheld=True)
    update_legacy_pi_feed(repository, assets / 'update-manifest.json')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--assets', type=Path, required=True)
    parser.add_argument('--notes', type=Path, required=True)
    parser.add_argument('--tag', default=os.environ.get('GITHUB_REF_NAME', ''))
    parser.add_argument('--repository', default=os.environ.get('GITHUB_REPOSITORY', 'TaterTotterson/Tater-Tube-Retro'))
    parser.add_argument('--commit', default=os.environ.get('GITHUB_SHA', ''))
    args = parser.parse_args()
    publish(release.plan(args.tag, args.repository), args.assets, args.notes, args.commit)
