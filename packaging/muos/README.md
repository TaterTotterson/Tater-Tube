# Tater Tube handheld images

The builder now includes the 14 muOS models with built-in Wi-Fi, using a pinned
base, native display/controller configuration and separate OTA identity for each.
Models requiring an external Wi-Fi adapter are excluded. See
[HANDHELDS.md](../../HANDHELDS.md) for all models, image selection and build commands.

The following hardware history describes the original RG40XX H integration.
Release **1.9.9** uses shared app revision **20**. The earlier **complete v18 test image**
uses Tater for normal startup, recovery and first-boot progress on **Anbernic RG40XX H**. It is an unofficial build based on
muOS 2606.0 Andromeda (`db2a3bd0`); its Linux, hardware services and notices
remain. The shipped startup paths do not open the muOS menu or installer UI.

## First boot

Flash the image, insert it in **TF1/INT**, and turn on the handheld. A Tater
setup screen appears while the existing firmware storage routines expand the
fresh image's media partition, prepare its filesystem and install local
configuration/runtime files. It restarts once, then opens Tater. No interactive
installer or network download is needed for this preparation. On the first app
launch, **Welcome to Tater** requires Wi-Fi setup before application modules
start. Choose Find Networks or Add Hidden Network, enter the password, then
select Continue to Tater after an address appears. A failed connection stays
on setup for retry. Back cannot skip it; the physical Power button and Tater
Recovery still work. For saved networks, leave the password blank to reuse it,
or enter a replacement to correct a saved password.

Continue verifies a connected, saved network, enables Connect at Boot and
atomically saves `MUOS/tater-tube/data/wifi-setup-complete`. Tater then restarts
into [server pairing](../../README.md#connect-your-media). Pair once or choose
**Set up later**. Paired players go straight to the menu. Later boots can
access cached games and Device Settings even when Wi-Fi is unavailable. An updated existing
card with working Wi-Fi only needs Continue once. The setup display uses the
existing PID-based idle guard so it cannot dim or sleep while configuring Wi-Fi.
No public Internet check is required; a working local Wi-Fi address is enough.

V13 retains the native storage reset script unchanged. The factory wrapper
uses the default exFAT format automatically and replaces installer selection,
factory music, progress messages and credits playback with Tater progress.
It clears the first-boot flag only after storage preparation succeeds.
A failure shows Tater's error screen. The usual native loading-message UI is
also disabled, leaving Tater's boot artwork visible until Tater renders.
Written source/license notices are retained.

V14 also disables the early `muwarn` first-boot community popup, which was
launched before the factory wrapper. Boot and reboot use matching Tater artwork
with a small **Powered by muOS** footer. The native splash renderer selects
Tater's bundled assets before the active SD theme, without theme recolouring.
The original hardware initialization and shutdown/reboot sequence remain.
The image and OTA builders select the 4:3 or widescreen Sunset Arcade
artwork in `packaging/muos/branding/` to keep the logo and muOS credit
visible. The standalone artwork package uses the 4:3 version. The restart
illustration comes from `assets/images/startup/`. The app opens the menu
or first-time setup directly without playing a startup cue.

The setup display can be previewed independently of storage preparation.
Previewing its storage/runtime/complete states never invokes the reset script.
A PID-based idle guard keeps the display awake and releases its leases when
the setup display closes. Full first-boot preparation still needs a fresh-card
hardware test; a preview or an existing-card reboot does not replace that test.
The user reported that a fresh v13 flash completed setup and booted successfully.
The user also confirmed a successful fresh v15 boot and Wi-Fi setup.

## Game Center scanning

V16 discovers bundled port ROMs by filename. Catalog scans and port staging do
not calculate MD5/SHA hashes or invoke an engine preflight validator. Each port
matches its game-name aliases and supported filename extensions; canonical
`baserom` names remain recognized. ROM version compatibility is left to the
engine at launch. Package/image integrity checks remain independent.

The scan screen reports the system being read rather than cycling through
placeholder messages. A completed catalog is saved atomically and reused.
When a handheld port needs a local ROM copy, copying runs outside the UI thread;
Home cancels it and a partial copy is discarded.

## Device settings and recovery

Press **B → System → Device Settings** for Wi-Fi, Bluetooth, display, sound,
power, time, storage and SSH. Network connections use native saved profiles;
Bluetooth uses the native pairing/audio helpers. Storage is informational.
V14 captures native service output in anonymous files: network background
services can inherit output descriptors without making a successful Wi-Fi
connection time out in the settings UI. Connection errors still propagate.
The home menu shows live battery percentage and a charging icon at the top
right, with a low-battery color. Sensor reads refresh every 15 seconds without
launching a settings process. Recovery and setup show battery status too.

**Tater Recovery** opens Tater's own small recovery screen. It offers Restart
Tater, Device Settings, Restart Handheld and Power Off; it has no native-menu
entry. Under **Device Settings → Power → Startup Menu**, choose Tater or Recovery
for the next boot. The SD `MUOS/tater-tube/no-autostart.txt` marker and native
safe-mode detection select Tater Recovery as well. Earlier `native-recovery`
requests are translated to Tater Recovery for compatibility.

Unexpected exits restart Tater. Three failures within 60 seconds open Recovery,
which loads without application-module initialization. The first cold launch
has 30 seconds to render; subsequent launches have 10 seconds. The supervisor
cleans the app's process session, preserves settings, and rotates its logs.
Native service commands retain their independent sessions. Physical power and
Tater's sleep timer continue using the firmware's power handling.

Validation includes Linux service/session tests and eight Qt CTest targets.
The first-boot tests execute a disposable factory fixture with stubbed commands;
no host or working-card partitioning is performed. Qt tests cover isolated
setup/recovery rendering, settings navigation, the keyboard and battery sensors.
V12 hardware checks covered display/audio changes, wireless scans, Bluetooth
power, forced-crash recovery and configured-card boot. V13's new UI, recovery
boot and setup-preview results are recorded in `rg40xxh-validation.json`.
New-network setup, peripheral pairing, manual clock changes, SSH disable/enable,
sleep/wake and a fresh v18 flash remain hands-on checks.

## Flashing

Use the spare 16 GB or larger card and retain a working card. Flash:

Download `Tater-Tube-v1.9.9-rg40xxh-muos2606.img.gz` from the numbered repository
release. If it is split into parts, follow the [joining instructions](../../HANDHELDS.md#install-and-update)
before flashing. Local builds without a release tag use a `complete-v20-test` suffix.

The `.muxapp` file is an application archive, not an SD image. The
[upstream flashing guide](https://muos.dev/installation/install) describes custom
image flashing; leave OS customisation disabled. Allow Tater's automatic
preparation and restart to finish, and keep the handheld charged.

The image has clean factory settings: no saved Wi-Fi profiles, NAS passwords,
server logins or PC pairing. An in-place app update preserves the test card's
settings; reflashing starts a new installation. Configure servers in Tater's
settings and use 480p video initially; playback uses software decoding.

## Playback compatibility fixes — December 12, 2026

V6 detects the running player's `loadfile` command schema. The muOS player is
mpv 0.35, while newer desktop/Pi versions may use the index argument added in
mpv 0.38. Selecting the matching command restores bumper-to-movie transitions
and Public Access retuning; command failures now produce a playback error.
See the [upstream command documentation](https://github.com/mpv-player/mpv/blob/master/DOCS/man/input.rst).

Tape Deck reads the audio-filter metadata map instead of nested properties.
The nested lookup crashed the native player; the corrected meter produced
live levels while an MP3 played through ALSA.

If the generic `hdhomerun.local` address fails, Over The Air now performs bounded,
asynchronous local UDP discovery. A unique tuner is used by its responding IP
without overwriting the saved hostname. Multiple tuners require an explicit
address. The [SiliconDust protocol](https://github.com/Silicondust/libhdhomerun/blob/master/hdhomerun_pkt.h)
is used locally; no external discovery service or account is involved. A live
MPEG-2/AC-3 broadcast played on the handheld. A channel for which the tuner
returns HTTP 503 can still show No Signal.

## Tube TV memory use — December 12, 2026

The test server's lineup contains about 73,000 schedule entries in a 54 MB JSON
response. Expanding that full schedule into QML exhausted the handheld's 1 GB
RAM and the kernel killed Tater, returning to muOS. The handheld backend now
passes at most 128 entries per channel to QML, retaining the current item,
upcoming items and the server's original timeline. It releases the wire JSON
before constructing the UI and avoids duplicating all channels in metadata.

The guide and teletext views load when tuned, and the scrolling guide creates
only its visible rows. A four-minute refresh updates the schedule window while
preserving the tuned channel and active player. Pi and desktop builds retain
the full schedule. The server still sends its full JSON response; reducing
that transfer would require a server API change.

V10 also prevents the native idle timer from dimming the display and muting
audio during video or music playback. A watcher holds muOS's PID-based
`idle_game_inhibit` and `idle_sleep_inhibit` leases while Tater's mpv child is
running, then releases them when playback stops or Tater exits. Existing live
leases are preserved; stale leases are reclaimed. Native hotkey code validates
the lease PID, so a crashed watcher cannot keep the device awake. See the
[muOS idle handler](https://github.com/MustardOS/frontend/blob/main/module/muhotkey.c).

The watcher uses a regular fork for detached startup on this target. With Qt
6.8 and the handheld's pre-pidfd kernel, the default detached vfork path can
leave later player processes as zombies without delivering `finished` to Qt.
That left the Tater window hidden after exiting video. The compatible launch
path passed an isolated on-device reproduction; the regression test starts a
detached helper and verifies that a subsequent tracked child finishes.

## Public Access TV channels

Public Access assigns one TV channel to each saved playlist. V11 leaves the
current stream or pending lookup alone when channel up/down wraps to that same
channel. This avoids a black tuning screen and another YouTube extraction when
only one playlist is saved. Videos still advance normally within the channel.
On the charged handheld, four up/down presses preserved the player, stream
and advancing playback without launching another resolver. Advancing the
video to its end started the next video automatically; Home stopped playback
and returned to Tater.

## Handheld layout

The handheld layout uses narrow margins to give the menu more room.
The home screen shows pixel art beside each section. Submenus use
full-width rows until a poster or cover is ready. The Pi and desktop
layouts keep their wider margins for TVs.

The original layout test backed up the previous QML files under
`MUOS/tater-tube/backups/ui-layout-v1-before`. Screenshots and
layout checks are saved under `out/muos/validation-ui`. The app package for
the UI-only revision is `out/muos/app-ui`; subsequent module fixes are in
`out/muos/app-modules`, playback fixes in `out/muos/app-playback`, and the
Tube TV memory revision in `out/muos/app-tubetv`.

## Included modules

- **PC Link:** privately packaged Moonlight Embedded SDL client, controller
  database and required libraries. Enter the Sunshine PC's IP in PC Link
  settings and pair when ready. Actual PC pairing/streaming is deferred.
- **Public Access** loads YouTube playlists and video streams from the paired
  Tater Tube Server. The handheld uses mpv for playback and keeps its TV Mode
  controls. Best quality is capped at 480p on handhelds.
- **Game Center:** the installed muOS RetroArch and ARM64 cores, native BIOS
  location and device controls. Tater restores its framebuffer after a game.
  Cores being present does not establish that every system runs well.
- **Game Center** downloads games and BIOS files from the paired Tater Tube
  Server. Saves and states use the player's local data folder and can sync
  with the server.
- **Video player:** private Lua-enabled mpv with the OS's SDL/Mali and ALSA
  libraries. Pi-specific updates and services remain disabled on this target.

The kit includes SM64 Coop Deluxe, Ship of Harkinian, 2 Ship 2 Harkinian,
Starship, SpaghettiKart and Dusklight as **experimental options**. The N64
engines use GLES and native muOS SDL2; Dusklight's SDL3 offscreen backend uses a
private adapter to present native Mali GLES frames to the framebuffer. No
system graphics driver is replaced. Defaults favour N64 320×240 rendering and
original/30 fps targets; saved preferences are preserved. SM64 requests a
320×240 window and a 30 fps limit, though the native driver can expose the full
physical display size. Dusklight requests a 320×240 surface and half internal
resolution. These settings do not guarantee playable speed on the H700.

Game Center can also install Lighthouse, PaperBoat, Perfect Dark, Zelda3
and Sonic 3 A.I.R. on first play. The dual-stick RG35XX H, RG40XX H,
RG34XX SP and RGCUBEXX profiles also offer Halo from an original Xbox disc
image. See the [game-port guide](../../modules/retro/ports/README.md) for
server folders and game versions. The app and OTA include the installer and
its pinned engine list. The downloads stay in each port's writable directory.

Original supported ROMs must come from the user's library; no ROM or generated
game archive is in the image. First launches may spend several minutes making
local assets. Home stops both the engine and its extraction helpers. Installing
an engine updates its cached catalog status without a full NAS rescan; use
Refresh Library after adding or changing ROMs. Other server modules still
need their normal server configuration; their presence in the menu does not
mean every provider has been tested on this device.

## OTA updates

OTA-enabled installations use **Settings → System → Check For Updates**. Tater
checks the installed model's channel, downloads the complete app and bundled
runtimes over HTTPS, verifies the package and every installed file, then restarts.
Updates preserve the data directory: Wi-Fi setup, device preferences, server
settings, saves, states, generated port assets and cached ROMs. The updater holds
the native display/sleep leases and requires connected power or at least 25%
battery. It checks both SD download space and app-partition installation space.

Each installed profile accepts only its matching handheld / muOS 2606.0
Andromeda (`db2a3bd0`) package. Packages for other handhelds, Pi or Steam are
rejected. The previous app remains available until the new
normal UI has rendered and stayed alive for eight seconds. A failed start rolls
back automatically. A persistent, fsynced transaction journal and an independent
boot recovery helper also restore the previous app after interrupted activation.
Orphan extraction/download folders are reclaimed on boot or the next attempt.
After the updater commits the new app, the normal session checks the device
profile and artwork checksums before refreshing the native splash files.
It keeps a copy of the original boot bitmap before replacing it. RG Vita Pro
uses the firmware's own resource logo installer and backup instead. If the
storage is unavailable, the session logs `artwork-deferred` and retries on the
next launch. Base OS changes still require an image.

Older images need the one-time bootstrap (app, startup hook and standalone
`/usr/bin/tater-muos-update-recover`) or a fresh v18+ image. App packages alone
cannot bootstrap the boot recovery hook. The current development handheld can
receive that bootstrap over SSH without reflashing.

Each device has its own update manifest, published alongside the Pi assets.
RG40XX H retains its original channel:
`https://github.com/TaterTotterson/Tater-Tube-Retro/releases/download/rg40xxh-stable/rg40xxh-update-manifest.json`.
Until a handheld release is published there, Check For Updates reports that no
handheld update has been published. Building files locally does not publish them.

To build with the already prepared native runtimes:

```sh
bash scripts/build-muos-ota.sh --device rg40xxh
bash scripts/build-muos-ota.sh --device tui-brick
```

This creates a complete model-specific `.muxapp`, source archive, SHA-256
checksums and `<device>-update-manifest.json`. RG40XX H retains `out/muos/ota`;
other models use `out/muos/devices/<device>/ota`. Increment `revision` in
`ota-release.json` for each handheld release, including fixes with the same app
version. A newer app version takes precedence over the handheld revision.
Repository releases use a fresh `v<app_version>` tag, shared with the Pi
images and app update. The local OTA-only builder also supports
`rg40xxh-v<app_version>-r<revision>` package tags for development.

For later builds, a previous published OTA package can supply checksum-pinned
native runtimes via `MUOS_OTA_RUNTIME_PACKAGE` and `MUOS_OTA_RUNTIME_SHA256`.
The current source adapters, Qt app and settings are rebuilt. Changes to native
engines require rebuilding those runtimes instead of reusing the old package.

The **Release** workflow builds all configured Wi-Fi device images and their
matching OTA packages from pinned sources when a repository version tag is pushed. It publishes
the Pi and handheld assets in the same release, then advances their separate
stable update manifests. Prerelease tags leave those feeds unchanged. Larger SD
images are split to fit GitHub's file limit and include a verified join tool.
See [BUILDING.md](../../BUILDING.md#tagged-releases-and-ota-updates).

The separate **Handheld OTA package check** workflow only uploads reviewable
build artifacts. It needs the HTTPS URL and SHA-256 of a previous complete OTA
package to reuse native runtimes; it does not publish releases or update feeds.
No network credentials are bundled.

## Downloaded ROM storage

Downloaded ROMs use a shared least-recently-played cache. The default budget is
50% of the filesystem containing Tater's data, capped at 128 GiB. **Game Center →
More options → Download limit** also offers fixed limits up to 256 GiB. Every download
leaves 5% of the filesystem free (at least 512 MiB, at most 2 GiB), even when the
selected cache limit is larger. If a game cannot fit, Tater explains the problem
before launching; existing saves are preserved.

The preparation screen shows the game title, transferred bytes, percentage and
speed; Home cancels. Network games are prepared locally before the emulator
starts, including CUE/BIN and M3U companions. Missing cache files are downloaded
again on the next selection. Only registered ROM copies are evicted, in order
of recent use; source libraries, saves, states, settings and generated port
assets are retained. Port ROM copies
share the same budget. No ROM checksums are calculated for these downloads.

Preparation
holds the native display and sleep leases until the game starts or is cancelled.

## Recovery files and backups

`MUOS/tater-tube/no-autostart.txt` selects Tater Recovery on the next boot.
Remove it, or choose Tater under Device Settings → Power → Startup Menu, to
restore normal startup. Device Settings → Tater Recovery enters recovery
immediately. The muOS menu is not a recovery destination in this build.

Settings and logs live in `MUOS/tater-tube/data`. Update backups are under
`MUOS/tater-tube/backups`, including `tater-shell-v13-before` for this revision.
For a damaged app installation, use the retained backup over SSH or reflash a
working spare card. Updating the underlying firmware can replace integration
scripts and artwork; rebuild against the pinned base rather than mixing versions.

## Validation

On December 10–11, 2026, actual RG40XX H tests established:

- Saved RetroNAS credentials mounted the configured SMB share read-only;
  ROM folders were visible through the userspace mount.
- The configured YouTube playlist listed, its first stream resolved using Deno,
  and that network stream played through Tater's mpv/SDL output. H.264 frames,
  ALSA initialization and return to the Tater menu were observed.
  A full Public Access menu launch also passed; Back stopped video and restored
  its video list after correcting input delivery while the Qt window is hidden.
- Game Center launched an original homebrew NES test through the installed
  `fceumm` core, drew its expected solid colour and restored Tater on exit.
- The pinned Moonlight renderer initialized native `mali / opengles2` and drew
  its colour test; the installed client also passed its command-line check.
- The completed app rendered after a native reboot, wrote its first-frame
  readiness marker, and passed the native boot guard. An input-driven
  Settings → Device Settings action returned to the native menu.
- Playlist and TV Mode playback passed through the actual Public Access menu;
  Back cancelled pending resolution and stopped active playback. A playlist
  launch opened in about 21 seconds; cold extraction can take longer.
- The private SDL3 presentation probe rendered a native GLES 3.2/Mali-G31
  colour frame at 320×240, scaled to the 640×480 framebuffer.
- SM64 rendered its interactive first-run scene through Game Center; Starship
  rendered its intro and main menu after asset extraction. Virtual Start/A
  advanced Starship to its menu, and Home returned both engines to Tater.
  SpaghettiKart's preparation screen and cancellation passed. This does not
  establish long-session game performance for these ports or validate the
  remaining engines' gameplay.
- ARM64 app tests and graceful offscreen startup passed. The muOS packaging,
  startup, launcher, mount and port-default tests also passed. Desktop core tests passed.
- Tube TV startup, channel changes, guide and teletext rendered with the large
  server lineup. A five-minute playback check included an automatic schedule
  refresh without an out-of-memory kill. The native display/sleep PID leases
  held brightness at 90 and audio unmuted throughout a separate 135-second
  no-input test against the configured 120-second idle timer.
- The final v10 app passed seven controller-driven TV launches and Back exits.
  Peak app memory was 454 MiB and settled around 372 MiB across the later
  cycles. The regression test for detached-helper startup also passed on the
  actual handheld, and normal idle inhibition was released after each exit.

The user previously confirmed the physical D-pad and repaired normal app
launch, and subsequently reported that the slow Apps loading was gone.
Evidence is under `out/muos/validation-complete` and
`packaging/muos/rg40xxh-validation.json`.

Those early v11 checks did not cover fresh-card startup, Sunshine
pairing/streaming, suspend/resume, HDMI or every media provider. The current
[14-model build matrix](../../HANDHELDS.md) provides separate pinned bases and
native display/input profiles for the included Wi-Fi handhelds.

## Build

```sh
bash scripts/build-muos-image.sh
```

Use Docker with ARM64 Linux support, initial internet access and at least
50 GiB free. The wrapper obtains the checksum-pinned official base and runtime
sources, builds the Lua player, Moonlight and application, then assembles the
image. Later builds can reuse cached inputs and SDK images.

The final container runs with networking disabled and privileged mode for
Linux loop mounts of ordinary image files. No Mac SD device is passed to it.
The build retains the upstream partition layout, bootloader, kernel,
environment, clean userdata and native storage preparation routines. Normal ext4 kernel
writes install the payload and guarded Tater startup/first-boot wrappers; there are no offline
metadata repairs. Only `bootlogo.bmp` is replaced in the boot-resource FAT.
Payload readback, filesystem identity/consistency, GPT CRC/layout, protected
regions and gzip integrity must pass before an image is delivered.

Build records:

- `base.lock.json`: official release, source revision and partition offsets.
- `runtime.lock.json`: Moonlight source and build information.
- `player.lock.json` / `native-media-abi.json`: player sources and native ABI.
- `out/muos/features/runtime`: private module tools and notices.
- `out/muos/app-ui`: current app package, source archive, metadata and checksums.
- `out/muos/app-complete`: earlier v4 app package before the larger UI.
- `out/muos/images-complete`: flashable image, metadata and filesystem logs.

Earlier v1/v2 images failed their boot tests; native v3 subsequently booted and
installed. Its launcher needed the native helper EOF/`set -e` correction. Those
artifacts and the separate ROCKNIX experiments remain historical diagnostics.
See [RG40XXH.md](../../RG40XXH.md) for the hardware investigation.

### Controller and connection tools

The shared settings screens include **Gamepad → Controller Setup** and
**System → Connection Checks / Game Storage / Quick Controls Guide**. Controller
profiles preserve the built-in layout when an external pad is configured. A
15-second preview restores the saved map if the user cannot confirm it. The
stick threshold affects menu navigation only; native engines retain their own
input settings. The main menu shows wireless connection status beside battery
information. Storage clearing removes only tracked disposable ROM copies and
is unavailable during game preparation or gameplay.
