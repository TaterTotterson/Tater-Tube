# Building Tater Tube

Most users should use the ready-to-flash Raspberry Pi image for their display from the latest GitHub release.

This fork is built around appliance targets: Raspberry Pi 4 composite video to a CRT, and Raspberry Pi 5 HDMI auto-resolution.

Use this page when you want to customize the image, change the app, or do local development.

## macOS Local Testing

The macOS build is only for quick UI and backend checks while developing. It is not a release target.

### Prerequisites

```bash
brew install cmake mpv sdl2 qt@6
```

If Qt is installed somewhere custom, pass that path through `CMAKE_PREFIX_PATH`.

### Build

```bash
cmake -B build-macos-test -DCMAKE_PREFIX_PATH="$(brew --prefix qt@6)" .
cmake --build build-macos-test --parallel
```

### Run

```bash
APP_ROOT=$(pwd) ./build-macos-test/240mp.app/Contents/MacOS/240mp
```

macOS settings are stored in:

```text
~/Library/Application Support/240-MP/
```

## Raspberry Pi 4 Development Build

For muOS handheld builds, see [HANDHELDS.md](HANDHELDS.md). The 14 models with
built-in Wi-Fi share the app source and retain their own pinned muOS base and
native hardware integration. Build one with
`bash scripts/build-muos-image.sh --device <id>`. The RG40XX H hardware history
is retained in [RG40XXH.md](RG40XXH.md). Earlier ROCKNIX builds remain diagnostic
artifacts.

The release image is the normal install path. Build directly on a Pi only when you are debugging or developing.

Install dependencies on Raspberry Pi OS Trixie arm64:

```bash
sudo apt-get update
sudo apt-get install -y \
  build-essential cmake \
  qt6-base-dev qt6-declarative-dev \
  qml6-module-qtquick qml6-module-qtquick-controls \
  qml6-module-qtquick-window \
  libqt6svg6 qt6-svg-dev qt6-svg-plugins \
  libdrm-dev libxkbcommon-dev \
  libsdl2-dev \
  mpv
```

Build:

```bash
cmake -B build
cmake --build build --parallel
```

Run on Raspberry Pi OS Lite/EGLFS:

```bash
APP_ROOT=$(pwd) QT_QPA_PLATFORM=eglfs ./build/240mp
```

Pi settings are stored in:

```text
~/.local/share/240-MP/
```

## Build A Custom Pi Image

The image builder wraps Raspberry Pi's `pi-gen` arm64 branch, builds Tater Tube inside the rootfs, installs it under `/opt/240mp`, enables `240mp.service`, enables the boot screen, and applies the selected display profile plus Bluetooth controller and Argon IR defaults.

All three Pi profiles and the Linux ARM64 app update use the shared Game Center
code and port manifests. They include filename-only port matching without ROM
MD5/SHA scans, real scan-stage messages and a persistent game catalog. Selected
port ROM copies run outside the UI thread and Home cancels preparation. Port
engines and the pinned runtime bundle are unchanged; rebuild the app/update or
image to deliver the change. Previously published images retain their old app.
The ARM64 release workflow runs the app regression tests before packaging.

Requirements on your build machine:

- Docker
- Git
- Enough free disk space for a Raspberry Pi OS image build

Build the default Raspberry Pi 4 composite/Argon IR image:

```bash
./scripts/fetch-pi-runtime-bundle.sh out/pi-runtime
PI_RUNTIME_BUNDLE_DIR="$PWD/out/pi-runtime" ./scripts/build-pi-image.sh
```

Build a PAL composite image:

```bash
PI_IMAGE_PROFILE=crt-pal PI_IMAGE_NAME=tater-tube-pal ./scripts/build-pi-image.sh
```

Build a Pi 5 HDMI auto-resolution image:

```bash
PI_IMAGE_PROFILE=pi5-hdmi-auto PI_IMAGE_NAME=tater-tube-pi5-hdmi-auto ./scripts/build-pi-image.sh
```

Build with a stronger login password:

```bash
PI_FIRST_USER_PASS='change-this-password' ./scripts/build-pi-image.sh
```

Build with your SSH public key:

```bash
PI_FIRST_USER_PUBKEY=~/.ssh/id_ed25519.pub ./scripts/build-pi-image.sh
```

Output images are written to:

```text
.cache/pi-gen-arm64/deploy/
```

Tagged releases use the immutable ARM64 archive and SHA-256 pinned in
`packaging/pi/runtime-bundle.lock`. Build a new bundle only when a port engine,
Moonlight, its patch set, toolchain, or ABI changes:

```bash
./scripts/build-pi-runtimes.sh out/pi-runtime
./scripts/package-pi-runtime-bundle.sh
```

Publish the archive as a new, never-overwritten GitHub Release asset, then
update the lock file. Application-only releases reuse the pinned bundle across
the update tarball and all three image profiles.

## Steam Deck and Linux x86_64

Use Docker with x86_64 support and install curl, CMake and zstd on the
host. The Steam Runtime 3 SDK builds the same app with
`-DTATER_TUBE_STEAM=ON`. This target uses the desktop installer and its own
update feed. Handheld and Pi builds exclude the Steam installer.

```bash
./scripts/fetch-steam-runtime-bundle.sh
STEAM_REQUIRE_COMPLETE_RUNTIME=1 ./scripts/build-steam-sniper.sh
```

The build runs the tests, stages `out/steam/depot` and validates the bundled
libraries, emulators and ports. On Linux, run `out/steam/depot/launch-tater-tube.sh`.
Use GNU tar on Linux to package a versioned build into an empty directory.

```bash
./scripts/package-steam-release.sh v2.0.0 out/steam-artifacts
```

The release publisher adds the checksums and Steam manifest after verifying
all build inventories. See [desktop installation](docs/STEAM-DECK-INSTALL.md)
for the end-user steps.

## Tagged releases and OTA updates

Push a `vX.Y.Z` tag matching `project(TaterTube VERSION ...)` in
`CMakeLists.txt`. The Release workflow builds the three Pi display images
and 14 Wi-Fi muOS images listed in `packaging/release-targets.json` along
with the Pi ARM64 app update, the handheld OTA packages and corresponding
sources, and the Linux x86_64 Steam archive, artwork and installers. Models requiring external
Wi-Fi adapters are excluded. See [HANDHELDS.md](HANDHELDS.md) for the model list.

All configured jobs must succeed before publication. The workflow checks the
OTA target, release version, package sizes and checksums. Each build stages its
large files directly in the draft release and passes a small checksum inventory
to the publisher. The final job checks every configured target and uploaded
asset before publication; it does not download every SD image onto one runner.
Stable releases advance the `pi-stable` and per-device manifests. Steam reads
`steam-update-manifest.json` from the latest stable release. The workflow updates only
`update-manifest.json` on the default branch so older Pi clients using the raw
GitHub feed can discover the same release. The workflow token needs permission
to update that file. Application OTA updates preserve the existing base OS;
a base firmware change requires a compatible image or an explicit migration.

Tags such as `vX.Y.Z-rc.1` build the same assets as a GitHub prerelease and leave
stable update feeds unchanged. Manually running Release requires selecting a
version tag. The separate Handheld OTA package check workflow only produces
build artifacts; numbered repository releases own public update feeds.

GitHub limits individual release assets to less than 2 GiB. Larger compressed
SD images are split into numbered parts, with a `.parts.json` description.
Download all parts, the description and `join-images.py` from the same release,
then run `python3 join-images.py <image>.parts.json`. The tool verifies every
part and the complete image before producing the `.img.gz` or `.img.xz` file
to flash with Etcher or Raspberry Pi Imager. OTA packages remain single files
and require no manual joining. `SHA256SUMS.txt` covers all release assets.

## One-time upgrade for the original Steam edition

The original 1.9.9 installer always downloads its checksums and archives from
the old project. Once Retro v2.0.0 is published as stable, generate a matching
set of files for the old release page. The helper checks the manifest, archive
size and hashes, then names the desktop feed `update-manifest.json` for the
old updater. It never publishes anything.

```bash
python3 scripts/prepare-steam-migration.py --output out/steam-migration
```

For the one-time publication, review those files and use a tag outside the
old workflow's `v*` pattern. The target is the final Steam 1.9.9 commit.

```bash
gh release create retro-2.0.0 --repo TaterTotterson/Tater-Tube-Steam \
  --target 579add427ee2034aa108b86cf8e693f7b393fbf1 --latest \
  --title "Tater Tube Retro 2.0.0" \
  --notes "Steam Deck and Linux updates have moved to https://github.com/TaterTotterson/Tater-Tube-Retro. Set up your libraries on Tater Tube Server before upgrading." \
  out/steam-migration/*
```

Keep that release accessible for existing users. The v7 runtime in
`packaging/steam/runtime-bundle.lock` also uses the old repository for its
immutable build input. Keep the asset available until a new verified bundle
is hosted under Retro. All later app updates use Retro directly.

### Rebuilding the desktop runtime

For changes to the x86_64 emulators, engines, mpv or Moonlight, use a fresh
output directory. Ordinary app builds reuse the locked bundle.

```bash
./scripts/build-steam-runtimes.sh out/steam-runtime-next
./scripts/package-steam-runtime-bundle.sh out/steam-runtime-next
```

Publish the resulting archive on Retro under a new immutable runtime tag.
Update the repository, tag, filename and SHA-256 together in
`packaging/steam/runtime-bundle.lock`, then run the normal Steam build.

## Playback Tuning

The release images default to Pi 4 composite playback. The NTSC image forces `720x480i`; the PAL image forces `720x576i`. The app launches `mpv` as a subprocess and chooses Pi 4-safe video and audio flags automatically.

If you need to override mpv video output for debugging, add `mpv_video_args` under `"app"` in `config.json`:

```json
{
  "app": {
    "mpv_video_args": "--vo=drm --hwdec=v4l2m2m-copy"
  }
}
```

For custom audio setups, `mpv_audio_args` can be added beside it. The default composite image uses the Pi analog `Headphones` ALSA card when present.

## Debugging

### Service Logs

The ready-to-flash image runs Tater Tube through `240mp.service`.

```bash
journalctl -u 240mp -b
journalctl -u 240mp -f
```

### Recovery Console

The image leaves `tty2` available as a recovery console. Press `Ctrl+Alt+F2`, log in, and inspect logs from there.

To return to the app:

```bash
sudo systemctl start 240mp
```

### Run By Hand

For debugging without the service:

```bash
sudo systemctl stop 240mp
240mp
```

### mpv Logs

During playback, mpv writes its own log beside the IPC socket:

```text
/tmp/240mp-mpv.log
/tmp/240mp-mpv.sock
```

### Qt / QML Debugging

```bash
QT_LOGGING_RULES="qt.qml.*=true"
QML_IMPORT_TRACE=1
QT_QPA_EGLFS_DEBUG=1
```
