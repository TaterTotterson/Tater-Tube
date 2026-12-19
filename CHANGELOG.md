# Changes

## 2.0.3 — December 19, 2026

- The Sunset Arcade skyline is back on the startup screen across all
  devices and in the README.

## 2.0.2 — December 19, 2026

- Movies, shows and games now display their regular artwork throughout
  Retro. Tater’s Picks still supports optional pixel illustrations.
- The spoken **Startup greeting** suggests a movie or show and a game when
  both are available. A games-only library gets a Play suggestion.
- Update Tater Tube Server to 2.8.3 and Tater Tube Core to 1.8.2 for the new
  greeting. Select **Make Fresh Picks** in Core to hear it on the next
  app launch, or wait for the scheduled refresh.

## 2.0.1 — December 19, 2026

- In **Game Center**, highlight a system or game and press **Controls**
  (X on Xbox or keyboard). Save a movement setting for the whole system or
  just that game. Choose **Use System Setting** to remove an exception.
- PlayStation and classic digital systems now accept both the D-pad and
  left stick by default. Choose **DualShock** for compatible PlayStation
  games or **Both as Stick** on systems with stick-only games.
- Emulators now follow the face-button positions in Controller Setup and
  refresh player assignments when a second controller disconnects.
- Fixed double button presses after opening Controller Setup on upgraded
  systems. Remap Buttons now starts on D-pad Up, with Test and Save above it.
- On 16:10 and wider screens, Home has larger menu entries and the movie
  shelf shows five covers per page. Widescreen TVs and Steam Deck also get
  smaller margins.
- The Tater Tube Retro logo now appears on a black background at startup
  on all devices. On handhelds, the app update installs the boot and
  restart artwork after the menu opens. The new logo appears on the next
  boot without reflashing the card.
- Startup is silent. Your menu sound preferences stay the same.

## 2.0.0 — December 19, 2026

Tater Tube Retro now brings the same menus, libraries and controls to
Raspberry Pi, 14 Wi-Fi handhelds, Steam Deck and Linux PCs.

### Before you update

- **Set up your libraries and YouTube playlists on [Tater Tube Server](https://github.com/TaterTotterson/tater-tube-server#quick-start).**
  One pairing now covers movies, TV, music, games and Public Access. Existing
  pairings carry over. Add any playlists you saved on a player to the server.
- Retro replaces Video on Demand, Local Files and direct connections to Plex,
  Emby, Jellyfin and RetroNAS. **Over The Air and PC Link still work independently.**
- **Older local and RetroNAS saves stay in their original folders.** They
  won't transfer automatically to server games. See the
  [upgrade guide](README.md#upgrading-to-20) before switching.
- Use **Settings → System → Check For Updates** on an existing installation.
  If the original Steam app doesn't find 2.0, run the
  [Retro installer](docs/STEAM-DECK-INSTALL.md#upgrading-from-the-original-steam-edition)
  under the same Linux account. Future Steam and Linux updates come from Retro.

### Home screen and setup

- The new split home screen pairs each section with pixel art and shortcuts.
  Submenus use the full width when there's no artwork to show.
- Handhelds offer server pairing after Wi-Fi setup. You can skip it and
  return to **Settings → Tater Tube Server** to pair or check the connection.
  **Settings → Features** keeps the on/off switches and playback options together.
- Tater leans on a CRT in the new boot artwork, with a wider skyline on
  widescreen displays. Only the handheld images include the muOS credit.
- Choose **Sunset Arcade** (the new default), **Channel 03** or **Star Cadet**
  under **Settings → Menu Sounds → Sound Pack**. Your existing choice carries
  over and the startup chime stays the same.

### Movies, TV and Tater's Picks

- The Tube adds a movie shelf, a numbered Series Archive and episode progress.
  Jump straight to a channel from the Over The Air home screen shortcut.
- Tube TV follows the server's schedule and clock. The guide refreshes
  without restarting the current show. TaterText and Tater Guide stay on
  channels 100 and 999.
- Manage YouTube playlists on the server and watch them in **Public Access**.
  The server needs to stay online while you watch.
- Tater's Picks shows movies and TV alongside up to three compatible games
  based on playtime, recent games and favorites. Browse each list separately
  and press **X** to hear the suggestions. The welcome now waits for the
  library to load.
- Retro shows pixel art from Tater Tube Core and the server when available.
  Original artwork remains available while new images are being generated.

### Game Center

- Browse systems with game counts and see playtime beside the cover.
  The game list keeps its full height while you scroll.
- **Cartridge Link** shows when a library or system is loading. The dial-up
  download screen shows the title, progress, speed and time left. Turn on
  **Settings → Menu Sounds → ROM Download Dial-Up** for the modem sound.
- Get games, BIOS files, artwork and details from your server. Share favorites,
  recent games and playtime across players. Sync in-game saves and compatible
  save states. **Game Storage** lets you clear cached downloads.
- Adds 3DO, PC Engine CD, PC-FX, Neo Geo CD, Dreamcast, Sega Saturn,
  Nintendo DS, PSP, Atari Jaguar and six classic computers. Dreamcast GDI
  downloads include their tracks. **Super Famicom MSU-1** gets its own list
  with matching `.msu` and `.pcm` files. See
  [system folders and firmware](INSTALL.md#system-folders-and-firmware).
- New ports on Pi and muOS include Banjo-Kazooie, Paper Mario, Perfect Dark,
  A Link to the Past and Sonic 3 & Knuckles. Halo: Combat Evolved is available
  on RG35XX H, RG40XX H, RG34XX SP and RGCUBEXX. Supply your own game files.
  First launch shows engine download and extraction progress, then reuses
  the installed files. Port availability varies by device.

### Tape Deck

- The Mixtape player shows album art, a spinning cassette, a seek bar and a
  live visualizer with bass on the left and treble on the right.
- Browse the queue while listening, shuffle an album or repeat a track.
  Tap left or right to skip and hold to seek.
- On supported handhelds, **Settings → Appearance → Music Pulse** lets
  the LEDs follow the beat. It respects Theme Lighting and LED Brightness.

### Controls, handhelds and performance

- Save a profile for each controller. Test buttons, sticks and remaps before
  saving, with automatic recovery after 15 seconds. The controller that
  launches a game becomes player one in RetroArch. Back up and restore
  profiles separately for each paired player.
- Connection Checks and the Quick Controls Guide help with setup.
  Handhelds show Wi-Fi status beside the battery. Press a volume button
  for a pixel speaker, theme-colored bar and exact percentage in menus,
  music and video.
- Theme lighting responds faster on wake and when changing colors. Off Air's
  orange highlight is brighter on the TrimUI Brick Pro screen, with separate
  LED tuning to match.
- Menu sounds blend during fast scrolling and reconnect after sleep to
  reduce crackle. Off Air uses less CPU and pauses when dimmed or hidden.
  Retro sizes artwork for the screen and reuses the Game Center catalog
  for faster browsing.

## 1.9.11 — December 14, 2026

- Adds theme lighting on TrimUI Brick, Brick Pro and Smart Pro, plus Anbernic
  RG40XX H, RG40XX V, RGCUBEXX and RG Vita Pro. The LEDs follow the menu
  highlight, including live Off Air color changes. Adjust **Theme Lighting**
  and **LED Brightness** under **Settings → Appearance**.
- Restores menu speed and theme lighting after the screen dims or the handheld
  wakes from sleep.
- On battery, handhelds now dim after 2 minutes idle, sleep after 5 minutes
  total idle and shut down after 10 minutes asleep by default. Charging keeps
  automatic sleep and timed shutdown disabled.
- The update changes **Sleep After** to 5 minutes only when the timers match
  the old defaults (2 minutes, Off, 10 minutes). To turn automatic sleep off
  again, choose **Device Settings → Power → Sleep After → Off**.
- Keeps Game Center responsive while connecting to RetroNAS and reconnects
  after wake to prevent errors when launching games. Reduces CPU use while
  checking for media playback.
- Includes all three Raspberry Pi images and 14 Wi-Fi handheld images, with
  matching OTA updates for existing installations.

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
