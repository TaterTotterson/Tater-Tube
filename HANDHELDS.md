# Tater Tube handheld images

The handheld build shares Tater's application, setup, recovery and OTA update
code. Each model uses its own checksum-pinned muOS 2606.0 Andromeda image and
native hardware configuration. The builder preserves that image's partition
layout, bootloader, kernel, device tree, GPU drivers and hardware services.
Normal startup and recovery use Tater's UI.

The release set includes the 14 models with built-in Wi-Fi from the
[official muOS device list](https://muos.dev/devices):

| Model | Image/build ID | Screen |
|---|---|---|
| Anbernic RG Vita Pro | `rg-vita-pro` | 1920 × 1080 |
| Anbernic RG34XX H | `rg34xx-h` | 720 × 480 |
| Anbernic RG34XX SP | `rg34xx-sp` | 720 × 480 |
| Anbernic RG35XX H | `rg35xx-h` | 640 × 480 |
| Anbernic RG35XX PLUS | `rg35xx-plus` | 640 × 480 |
| Anbernic RG35XX PRO | `rg35xx-pro` | 640 × 480 |
| Anbernic RG35XX SP | `rg35xx-sp` | 640 × 480 |
| Anbernic RG40XX H | `rg40xxh` | 640 × 480 |
| Anbernic RG40XX V | `rg40xx-v` | 640 × 480 |
| Anbernic RGCUBEXX | `rgcubexx-h` | 720 × 720 |
| Anbernic RG SP | `rgsp` | 720 × 480 |
| TrimUI Brick Pro | `tui-brick-pro` | 1024 × 768 |
| TrimUI Brick | `tui-brick` | 1024 × 768 |
| TrimUI Smart Pro | `tui-spoon` | 1280 × 720 |

RG28XX H, RG35XX 2024, BatleXP G350 and GKD Pixel 2 are excluded because they
require an external Wi-Fi adapter. Tater's first-run Wi-Fi setup remains
mandatory on the included devices.

## Install and update

Download the image matching your model from the repository release. Flash it
with Etcher or Raspberry Pi Imager, then use the system SD slot (TF1/INT on
dual-slot devices). Initial preparation shows Tater's setup screen and restarts
once. On first launch, connect to Wi-Fi, then [pair Tater Tube Server](README.md#connect-your-media)
or choose **Set up later**. User settings, saves, network profiles
and downloaded ROMs are not included in a fresh image.

Images larger than GitHub's individual file limit are supplied as numbered
parts plus a `.parts.json` description. Download every matching part and the
release's `join-images.py`, then run:

```sh
python3 join-images.py <your-image>.parts.json
```

The tool checks all parts and the complete image before creating the compressed
image to flash. Do not flash an individual part.

For later Tater updates, use **Settings → System → Check For Updates**. Each
model has its own update target and channel. The app and installer both reject
packages for a different model or firmware base. OTA updates preserve settings,
saves and ROM cache; they update Tater and private runtimes rather than replacing
the base firmware. A base OS change requires an explicit migration or fresh image.

### Startup

Fresh images show Tater leaning on a TV at sunset. Wide displays show more
of the skyline. Tater opens directly to setup or your home menu. The chime
plays when audio is ready.

Use **Settings → Menu Sounds → Sound Pack** to try **Sunset Arcade**,
**Channel 03**, **Star Cadet**, or one of the three original packs. New
installs use Sunset Arcade. The startup chime stays the same for every pack.
Turn off **Menu Sounds** to silence both the chime and navigation sounds.

An app update keeps the boot artwork already on your card.

### Volume

Press **Volume +** or **Volume −** to see the device volume at the top of
the screen. The pixel meter follows your theme and disappears after 1.5
seconds. It works in Tater menus, Tape Deck and video playback. Games
and PC Link control their own displays.

### Power and sleep

On battery, the default timers run from your last button press in the menu.

| Time idle | What happens |
| --- | --- |
| 2 minutes | The screen dims and theme lighting turns off. Press a direction to wake the screen. |
| 5 minutes total | The handheld sleeps. Tap Power to wake it. |
| 15 minutes total | After 10 minutes asleep, the handheld shuts down. |

Tap Power to sleep sooner. The 10-minute shutdown timer starts when the
handheld goes to sleep. While charging, the screen can still dim, but automatic
sleep and timed shutdown are disabled. Tater keeps the handheld awake during
media playback.

In **Device Settings**, use **Display → Dim After** and **Power → Sleep After**
to adjust the timers. If your timers still match the old defaults (2 minutes,
Off, 10 minutes), the update changes **Sleep After** to 5 minutes once. Other
timer combinations stay as configured. You can select **Off** again after
updating and Tater will remember that choice.

### Theme lighting

RGB-equipped models offer **Theme Lighting** and **LED Brightness** under
**Settings → Appearance**. Their ambient LEDs follow the active theme's highlight
color, including changes to Off Air's Highlight Color. Supported models are
TrimUI Brick, Brick Pro and Smart Pro, plus Anbernic RG40XX H, RG40XX V,
RGCUBEXX and RG Vita Pro. The controls appear when the model's RGB hardware is
available. The lights turn off when the display dims or the handheld sleeps.
When you wake the display, allow a couple of seconds for the theme color to
return. Power and charging indicators keep their normal behavior.

**Music Pulse** is on by default when Theme Lighting is on. During Tape Deck
playback, the theme color pulses with the music, up to your LED Brightness
setting. Pausing, muting or leaving the deck restores steady lighting. Turn
off **Music Pulse** in **Settings → Appearance** for a steady color throughout.
Turning off **Theme Lighting** disables both effects.

### Tape Deck

Play a track to open Mixtape. Press **A** to pause or resume, **X** to
open the queue and **Y** to shuffle the album. In the queue, **Y** cycles
through Repeat Off, All and One. Use up and down to browse, **A** to
choose a track, or **B** to return to the player without stopping the music.
Tap left or right to skip a track, or hold and release to seek. Button
labels follow your controller mapping.

## Build a model

Requirements: ARM64 Docker, internet for the pinned base/source downloads, and
at least 50 GiB free for a single image build. All writes target ordinary image
files; the scripts never open an SD card device.

```sh
bash scripts/build-muos-image.sh --device tui-brick
bash scripts/build-muos-image.sh --device rgcubexx-h
```

The legacy `rg40xxh` ID retains `out/muos/` outputs. Other targets write to
`out/muos/devices/<id>/`, with `images-complete/`, `app-complete/` and `ota/`
subdirectories. The `.muxapp` is an OTA/application package, not an SD image.
Native player libraries are recovered from each verified base. Portable feature
runtimes can be reused across builds:

```sh
MUOS_FEATURES_DIR="$PWD/out/muos/features/runtime" \
  bash scripts/build-muos-image.sh --device rg35xx-h
```

The same Linux SDK volume caches a verified Qt bundle for repeated local builds.
Image assembly checks native linking for the Qt application, display plugin,
player, Moonlight and six port engines inside that device's root filesystem.
It then verifies filesystem consistency, application readback, boot-artwork
readback, protected boot/kernel regions and compressed-image integrity.
These checks do not exercise a physical screen, controls, suspend or audio.

## Repository releases

A `vX.Y.Z` tag matching `CMakeLists.txt` builds all Pi profiles and the handheld
matrix in `packaging/release-targets.json`. Shared feature runtimes are built
once and transferred with executable permissions preserved in a checksummed tar.
Each device builds its own player and complete app/OTA package against its base.

Release notes in `packaging/release-notes.json` must match that application
version. The published `update-manifest.json` stays on the existing Pi release
until the new downloads pass verification and are published.

Build jobs stage large files directly in the draft release and upload small
SHA-256 inventories to Actions. The final publisher requires every configured
model, Pi profile and Steam package, verifies the uploaded assets, publishes the release,
then advances the separate stable OTA feeds. This avoids collecting tens of
Gigabytes of SD images on one runner. Prerelease tags leave stable feeds unchanged.

Pinned devices, capabilities, native controller maps, display backends, partition
numbers, official base hashes and torrent hashes are in
[`packaging/muos/devices.json`](packaging/muos/devices.json). The per-model
upstream configuration references pin the same muOS source revision as the base
images. Additional implementation notes and RG40XX H hardware history are in
[`packaging/muos/README.md`](packaging/muos/README.md) and
[`RG40XXH.md`](RG40XXH.md).
