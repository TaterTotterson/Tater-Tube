#!/usr/bin/env python3
"""Exercise the packaged Linux installer and render a frame in an isolated home."""
import argparse
import json
import os
from pathlib import Path
import subprocess
import tempfile
import time


def check(assets, legacy, home):
    launcher = home / '.local/bin/tater-tube'
    base = home / '.local/share/tater-tube'
    app = base / 'app/usr/share/240mp'
    user = home / '.local/share/240-MP'
    env = {'HOME': str(home), 'PATH': os.environ['PATH'], 'LANG': 'C.UTF-8'}
    archive, = assets.glob('Tater-Tube-Steam-v*-linux-x86_64.tar.zst')
    # Build jobs run before the publisher writes the combined SHA256SUMS.txt.
    # A local feed exercises curl and checksum selection without touching GitHub.
    local = home / 'feed'
    local.mkdir()
    for path in (archive, assets / 'Tater-Tube-Steam-Artwork.tar.gz'):
        (local / path.name).symlink_to(path)
    if (assets / 'SHA256SUMS.txt').is_file():
        (local / 'SHA256SUMS.txt').symlink_to(assets / 'SHA256SUMS.txt')
    else:
        sums = subprocess.check_output(['sha256sum', archive.name, 'Tater-Tube-Steam-Artwork.tar.gz'],
                                       cwd=local, env=env)
        (local / 'SHA256SUMS.txt').write_bytes(sums)
    flags = ['--no-add-to-steam']
    if legacy:
        flags = ['--in-app-update']
        (base / 'app').mkdir(parents=True)
        (base / 'app/old').touch()
        user.mkdir()
        (user / 'save-test').write_bytes(b'preserved')
    subprocess.run(['bash', legacy or assets / 'install-steam-deck.sh', *flags],
                   env={**env, 'TATER_TUBE_RELEASE_ASSET_BASE': local.as_uri()}, check=True)
    if legacy:
        assert not (base / 'app/old').exists()
        assert (user / 'save-test').read_bytes() == b'preserved'
    feed = json.loads((app / 'update-manifest.json').read_text())
    assert feed['target'] == 'linux-x86_64'
    assert feed['manifest_url'].endswith('/Tater-Tube-Retro/releases/latest/download/steam-update-manifest.json')
    assert archive.name.startswith(f'Tater-Tube-Steam-{feed["version"]}-')
    assert (base / 'steam-artwork/hero.png').is_file()
    assert (app / 'modules/retro/views/CartridgeLink.qml').is_file()
    assert 'TaterTotterson/Tater-Tube-Retro' in (app / 'scripts/install-steam-deck.sh').read_text()
    ready = home / 'first-frame'
    env.update(QT_QPA_PLATFORM='xcb', QT_QUICK_BACKEND='software', QSG_RENDER_LOOP='basic',
               SDL_VIDEODRIVER='dummy', SDL_AUDIODRIVER='dummy', TATER_TUBE_READY_FILE=str(ready),
               MP240_PROBE_QUIT_AFTER_MS='3500')
    # Exercise the bundled X11 plugin at Deck resolution without an SDK Qt path.
    command = ['xvfb-run', '-a', '-s', '-screen 0 1280x800x24', launcher]
    with subprocess.Popen(command, env=env, cwd=home) as process:
        try:
            deadline = time.monotonic() + 30
            while not ready.exists() and process.poll() is None and time.monotonic() < deadline:
                time.sleep(0.05)
            assert ready.exists(), 'The installed app did not render a frame'
            assert process.wait(timeout=15) == 0
            assert not ready.exists()
        finally:
            if process.poll() is None:
                process.kill()
    print('Verified Steam install, update feed, artwork and first frame.')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('assets', type=Path)
    parser.add_argument('--legacy-installer', type=Path, help='Also simulate an existing Steam installation')
    args = parser.parse_args()
    with tempfile.TemporaryDirectory() as tmp:
        check(args.assets.resolve(), args.legacy_installer, Path(tmp))
