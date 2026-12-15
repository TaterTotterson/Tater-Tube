# Changes

## Unreleased

- Handhelds on battery now dim after 2 minutes idle, sleep after 5 minutes
  total idle and shut down after 10 minutes asleep by default. The update
  changes only the previous default timer combination. Changes to Dim After
  and Sleep After take effect without rebooting.
- Reconnects handheld RetroNAS sessions after sleep before downloading a ROM,
  and avoids stale folder checks that incorrectly reject games after wake.
- Keeps Game Center responsive while connecting to RetroNAS and reduces the
  playback guard's CPU use.
- Fixes sluggish menus on wake when the handheld saved its idle CPU setting.
  Joystick rings and theme lighting return after the display dims and wakes.
- Adds theme lighting on TrimUI Brick, Brick Pro and Smart Pro, plus Anbernic
  RG40XX H, RG40XX V, RGCUBEXX and RG Vita Pro. Ambient LEDs follow the current
  theme's highlight color, including live Off Air highlight changes.
- Adds Theme Lighting and LED Brightness under Settings → Appearance. Lighting
  preferences are saved, and the theme color returns after native sleep.

## 1.9.10 — December 14, 2026

- Fixes cropped, zoomed or off-screen video on TrimUI handhelds by using the
  full screen for playback. The shared handheld fix applies across video sections
  and keeps the picture fitted when channels or video resolutions change.
- Keeps 4:3 and widescreen videos centered with the correct aspect ratio.
- Refreshes all three Pi images, all 14 Wi-Fi handheld images and their OTA
  packages. Existing handheld installs can update without reflashing.

## 1.9.9 — December 12, 2026

- Adds images for 14 muOS handhelds with built-in Wi-Fi. Each model keeps its
  own pinned firmware base, display configuration, controller mapping and OTA
  identity. Models that require external Wi-Fi adapters are excluded. See the
  [device list](HANDHELDS.md).
- Adds Tater boot/reboot artwork, automatic SD preparation, first-run Wi-Fi
  setup, device settings, battery/charging status and Tater recovery. App
  crashes restart Tater; repeated failures open recovery.
- Bundles native video playback, YouTube tools, Moonlight, RetroNAS and six
  game-port engines for the handheld images. Improves playback handoffs,
  Public Access retuning, Tube TV memory use, Tape Deck metering, HDHomeRun
  discovery and playback idle handling.
- Matches bundled port ROMs by filename without MD5/SHA scans. Shows the game
  title, downloaded bytes, percentage and speed while preparing games; Home
  cancels preparation and discards partial downloads.
- Bounds ROM downloads with a least-recently-played cache. The default uses
  50% of the data filesystem, capped at 128 GiB; settings offer fixed limits
  up to 256 GiB. Downloads reserve free space and preserve saves, settings,
  generated engine assets and source libraries.
- Builds the three Pi image profiles, Pi application package and all 14
  handheld image/OTA pairs from one version tag. Packages carry SHA-256
  checksums, handheld updates support recovery, and stable OTA feeds advance
  after all builds pass. Large SD images include numbered parts and a verified
  [join tool](scripts/join-images.py).

- Fixes draft-release lookup during asset uploads by finding drafts in the
  authenticated release listing when the tag endpoint returns 404.

Release preparation keeps the published Pi OTA manifest unchanged until the
new downloads are available. Release notes are read from
[packaging/release-notes.json](packaging/release-notes.json).
