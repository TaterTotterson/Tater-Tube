# RG40XX H integration

Release **1.9.9** includes the RG40XX H and 13 additional muOS handhelds with
built-in Wi-Fi. Use the [current device and installation guide](HANDHELDS.md)
for images, OTA updates and build commands. The following records the original
RG40XX H bring-up and earlier development images.

## Development history

The **complete v11 test image** uses the working muOS 2606.0 Andromeda base and
includes Tater boot artwork, direct startup, YouTube/Deno, Moonlight SDL and a
RetroNAS SMB/FUSE adapter. It adds six experimental native game-port engines,
low-resolution defaults and asynchronous Public Access loading/cancellation.
V6 also repairs bumper/movie handoffs, Public Access retuning, Tape Deck
metadata crashes and generic HDHomeRun-address discovery.
V7 bounds the Tube TV schedule passed to QML and loads guide/teletext views on
demand to address the kernel's out-of-memory kill during TV startup.
V10 uses native PID-based display/sleep inhibitors during playback. A 135-second
no-input check retained brightness 90 and unmuted audio, beyond the configured
120-second display-idle timer.
The watcher uses the old-kernel-compatible detached launch path so Qt can
receive player exit notifications and show the menu again.
Game Center uses the installed native emulator cores
and device settings. The same integration has rebooted into Tater on the test
handheld; a fresh flash of v11 still needs testing.

On December 10–11, 2026, saved RetroNAS settings mounted successfully, the saved
YouTube playlist resolved and its stream played, a homebrew NES test launched
and returned to Tater, and Moonlight's native SDL renderer drew successfully.
Earlier versions used Device Settings to return to muOS. V12 adds native settings inside Tater and crash recovery; ARM64 checks and configured-card settings, crash recovery and direct-boot tests pass. Fresh flashing, peripheral pairing and sleep/wake checks remain. Actual Sunshine pairing/streaming
is deferred. The handheld UI now has larger text, tighter margins and
matching larger mascots; the user confirmed the text sizing on the device. The user reported that the earlier Apps loading delay was gone.

V13 removes the native-menu recovery entry, adds a live battery/charging
indicator to Home, and uses Tater UI for automatic first-boot preparation.
Choose the startup menu in Tater Device Settings → Power. The native storage
reset routine is retained unchanged. The user reported a successful fresh v13
flash and automatic setup. A display-only preview does not prepare storage.

V14 removes the separate early first-boot community popup and bundles matching
boot/reboot artwork with a small Powered by muOS footer. Tater splash assets
take precedence over saved muOS themes. It also fixes settings-command output
capture so background network services cannot turn a successful Wi-Fi
connection into a timeout. Written upstream/source notices remain included.

V15 requires first-run Wi-Fi setup before initializing app modules. The welcome
screen supports scanning, hidden networks, saved profiles and connection retry.
Continue requires an address and saved profile, enables reconnect at boot and
saves a completion marker. Later offline boots still open the app normally.
Recovery bypasses onboarding; its device settings remain available.

The user confirmed a clean v15 boot and Wi-Fi setup. V16 fixes the subsequent
slow Game Center scan: bundled ports match ROM filenames without MD5/SHA reads
or engine preflight. Real scan-stage text replaces the rotating placeholders.
Handheld port ROM copying runs asynchronously and can be cancelled with Home.

Build with `bash scripts/build-muos-image.sh --device rg40xxh`. Current local
images are written under `out/muos/images-complete/`; published release images
use `Tater-Tube-v1.9.9-rg40xxh-muos2606.img.gz`.
See [build, flash and recovery instructions](packaging/muos/README.md) for the
included modules, configuration and remaining hardware checks.

The earlier branded/v2 images failed boot tests. Native v3 subsequently booted
and installed; a launcher error caused by the native controller flag's missing
newline was reproduced and fixed. V4 keeps v3's normal Linux ext4 assembly
method, the native installer and hardware boot chain. Only the explicit startup
hook, logo and Tater payload change. The historical investigation follows.

## Hardware findings — December 8, 2026

- The experimental DDR4/original-panel release image produced no visible boot
  on the tested unit. The flashed kernel and system checksums matched.
- A compatibility check using the documented root-level `dtb.img` and
  `FDT /dtb.img` configuration also failed to produce a visible boot.
- The user then flashed the official `RG40XXH-V1.1.0-EN16GB-260521` firmware;
  it booted immediately on the same handheld/card.
- A read-only SSH probe of running stock firmware confirmed **LPDDR3 RAM**:
  active `/proc/device-tree/dram/dram_type` is `7`, its clock is 672 MHz, and
  `axp2202-dcdc3` supplies 1,200,000 microvolts. The other `dram_para*` nodes are
  candidate profiles, not the active RAM selection. U-Boot defines type 7 as
  [LPDDR3](https://github.com/u-boot/u-boot/blob/v2026.01/arch/arm/include/asm/arch-sunxi/dram_sun50i_h616.h).
  The DDR4 bootloader in the first image therefore did not match this unit.
  This is consistent with the early boot failure; a successful matching-image
  test is still required to establish that it resolves the failure.
- Stock reports LCD driver `fog_fj035fhd05_v1` and `lcd_type=1`. Their mapping to
  ROCKNIX's original/v2 panel trees remains unconfirmed; the driver's `_v1`
  suffix alone does not identify the ROCKNIX panel revision.
- The plain DDR3 base with the original panel tree powered on, but the user
  reported brightening lines/colors and apparent restarts, followed by the
  device remaining powered on. A readable display and completed OS boot were
  not established. The existing v2 panel tree was tested next; the symptom
  alone does not confirm the panel revision or a kernel
  reboot loop. The original tree is backed up under
  `out/rg40xxh/panel-repair/`, with checksums and the card identity recorded.
- The v2 panel test then produced no power light or screen activity (user
  report). Stock firmware still booted normally afterward. Neither ROCKNIX
  panel selection has established a working boot on this unit. Stop repeating
  those hardware tests; inspect the working stock display/media runtime before
  choosing the next base. `scripts/collect-rg40xxh-stock-runtime.sh` collects
  read-only device nodes, framebuffer properties, library/package versions and
  display process names without their arguments.
- The Ubuntu 22.04 / Qt 6.2.4 app probe passed a ten-second **offscreen run on
  the actual handheld**, with 93 private-library hashes verified. It detected
  `ANBERNIC-keys`, loaded ten bindings and routed button input into QML. The
  stock menu held the ALSA device, so sound remains untested.
- A short stock-firmware `linuxfb` display test produced a black screen.
  `/dev/fb0` reports 1280×1024, 16 bpp and zero color-channel fields; its sampled
  buffers were entirely zero even while stock was visible. Qt's framebuffer
  painter failed. The stock menu was resumed and the user confirmed it was
  visible again. This path has not produced a usable app menu.
- Stock's ARM64 EGL initializes as ARM Bifrost r20p0, but all measured EGL
  configurations lack `EGL_WINDOW_BIT`. A candidate Qt Mali window integration
  therefore failed its capability check before a screen test. Stock's ARM64
  SDL2 `mali` backend also failed before drawing: it could not create an EGL
  window surface. The user saw the stock menu throughout. The unusable Qt
  adapter was removed from the build; its diagnostic artifacts remain in `out/`.
- The actual `dmenu.bin` and its vendor SDL1.2 library are **ARMhf/32-bit**, with
  loader `/lib/ld-linux-armhf.so.3`. A small ARMhf helper matching that ABI now
  builds and loads on stock without initializing video. Its standalone SDL1.2
  color test produced no visible pattern and exited with SIGHUP; the stock menu
  resumed. ABI compatibility alone did not establish a working display path.
  No readable Tater Tube menu or playback has been established.
- Keep the working stock card intact and use the spare for image experiments.
  Raw readings and their
  interpretation are saved locally under `out/rg40xxh/stock/`; the handheld's
  incorrect system clock is not used as the date of the probe.
- `scripts/collect-rg40xxh-stock-info.sh` collects device-tree properties,
  regulator readings and relevant kernel messages through an available shell.
  It prints to stdout and changes no device settings. ROCKNIX's own H700 updater
  distinguishes DDR3/DDR4 using the DRAM regulator voltage, but stock firmware
  may expose different regulator names; retain raw readings for interpretation.
- Stock uses seven GPT partitions (two mounted by macOS); this ROCKNIX base uses
  two MBR partitions (one mounted by macOS). Different partition layouts alone
  do not identify the boot failure.

## Current direction: Tater Tube on muOS

On December 9, 2026, the user reported a successful unmodified muOS boot and
first-run installation, then connected it to Wi-Fi and enabled SSH. A read-only
inventory confirmed Andromeda 2606.0 (`db2a3bd0`), aarch64, kernel 4.9.170,
glibc 2.44, and a correct 640×480 32-bit framebuffer. The app's private Qt 6.8.2
runtime now includes the missing keyboard library and matching C++ runtime.
It passed offscreen startup and normal exit on the handheld. The native muOS
app launch hook then displayed the Tater Tube menu; the user confirmed both
picture and controls. The bounded test exited and restored muOS.

The original custom image added artwork and automatic startup, but failed its
fresh-card boot test. Readback ruled out a bad write in the boot/system
regions. The working muOS card had been overwritten, so no byte comparison
with that earlier installation is available.

The complete v4 build now adds the module runtimes, custom artwork and guarded
direct startup to that working baseline. Current instructions and limitations
are in [packaging/muos/README.md](packaging/muos/README.md).

## Earlier ROCKNIX image design

- Base: [ROCKNIX H700](https://rocknix.org/devices/anbernic/rg40xx-h/), pinned by
  commit in `packaging/rg40xxh/rocknix.lock.json`.
- App: this working tree, built as ARM64 with `TATER_TUBE_HANDHELD=ON` and with
  Qt 6, SDL2, libdrm, and mpv. The full source build uses one OS toolchain. The
  official-base test build carries private Qt libraries and uses ROCKNIX's
  graphics/input drivers and mpv. Pi runtime bundles are not reused.
- Display: the upstream Wayland session; native Wayland for Qt and mpv. The
  current pinned source uses KWin; the pinned official release uses Sway.
- Storage: application settings under `/storage/.local/share/240-MP`, cache
  under `/storage/.cache/tater-tube`.
- First boot: ROCKNIX setup frontend for Wi-Fi, Bluetooth, volume, brightness,
  and recovery. Open Tools → Tater Tube to launch the app.
- Optional direct boot: Tools → Tater Tube - Start at boot. Quitting the app
  returns to setup; Tools → Tater Tube - Setup at boot restores setup-first boot.
- Initial scope: media UI and streaming. Emulator cores, native game ports,
  Moonlight, battery UI, and suspend integration still need device-specific work.
  The full source build omits the emulator collection. The official-base test
  image retains the stock OS packages; those are outside the app's initial scope.

The build keeps ROCKNIX's attribution and identifies the application image as an
experimental community build. Full source builds include the modified ROCKNIX
source archive. Official-base builds include the app source, private-runtime
notices/package inventory, and the exact upstream release/source reference.
Both include checksums and provenance metadata. Preserve these when distributing
a build, along with the upstream licenses/source offers. A stock ROCKNIX OS
update replaces the system filesystem and can remove Tater Tube; rebuild this
image for OS updates during testing.

## Earlier stock app compatibility work

### Reference implementations reviewed

Review the existing H700 integration and validate an unmodified firmware base
before another custom graphics adapter or image test:

- [muOS RG40XX H device configuration](https://github.com/MustardOS/internal/tree/main/device/rg40xx-h)
  and [frontend](https://github.com/MustardOS/frontend): public device profiles,
  controls, screen settings and an ARM64 frontend/toolchain workflow. This is
  the selected alternative base: the user now reports a successful unmodified
  boot on this exact LPDDR3/panel unit. App integration is now established.
- [KNULLI RG40XX H developer documentation](https://knulli.org/devices/anbernic/rg40xx-h/):
  documents the Allwinner 4.9.170 BSP and reuse of stock bootloader, u-boot and
  kernel binaries. Its approach is directly relevant to preserving a working
  boot chain. The complete vendor boot/graphics stack is not all open source.
- [MinUI H700 platform](https://github.com/shauninman/MinUI/tree/main/workspace/rg35xxplus):
  includes a separate SDL1.2 initialization step, an ARMhf SDL2 frontend and
  a launcher that supplies its own library path. Its repository is archived;
  use it as implementation evidence, not proof of support for a new revision.
- [XMPlayer](https://github.com/atalaygrgn/XMPlayer): a handheld media application
  with muOS packaging and mpv/ffplay playback integration. Its UI uses LÖVE,
  so the launch/runtime and playback configuration are the relevant references.
  Its current README targets muOS Jacaranda and lists Andromeda support as
  upcoming; do not assume its launcher can be copied unchanged to a newer OS.

The muOS baseline and Tater Tube menu/controls are now established on the spare
card. In-app video and ALSA initialization have since passed; the whole-card image
is ready for its first fresh-card hardware test.
Existing ROCKNIX experiments remain failed
diagnostic artifacts, not ready-to-use images.

### App probe built so far

The working stock firmware is Ubuntu 22.04 with glibc 2.35, a vendor framebuffer
display (`/dev/fb0`, `/dev/disp`), Mali libraries and mpv 0.34.1. The read-only
probe did not find `/dev/dri` or a running Wayland compositor. The existing
Debian 13 app/runtime package is unsuitable for this older userspace.

```sh
./scripts/build-rg40xxh-stock-probe.sh
```

This separate Docker builder targets ARM64 Ubuntu 22.04 / Qt 6.2.4. It builds
Qt's checksum-pinned matching SVG module, compiles the app, runs its two CTests,
and checks eight seconds of isolated offscreen software UI startup. The app's
icon tint effect loads only where supported; older/software renderers show
the original icon. The stock package also omits unsupported
`ComponentBehavior: Bound` pragmas in its staged QML files, recording their
source/output hashes; the repository's modern QML retains those pragmas.

The output under `out/rg40xxh/stock-probe/` is an **offscreen app probe, not a
flashable image or a usable stock launcher**. It includes private Qt libraries,
notices/package inventory, app source, the original Qt SVG source archive,
checksums, and build metadata. Its `run-ui-probe.sh` uses isolated settings,
disables the control API and does not display a picture. Actual stock runtime
startup and controller detection passed. The physical menu failed with
`linuxfb`; video playback and sound remain unvalidated.
The build script does not access the handheld or change firmware/card files.

Keep the working stock boot chain as the reference. Establish runtime loading
and a readable app menu on that base before preparing another whole-card image.

The builder cross-compiles `packaging/rg40xxh/stock-sdl12/renderer.c` as a small
ARMhf probe for the vendor SDL1.2 interface actually used by stock. The current
helper presents a bounded color pattern only; it is not yet an app renderer.
It does not require rebuilding Qt as 32-bit. Its startup ABI check passed on
the handheld, and a RAM-only test bundle is under
`out/rg40xxh/stock-probe-sdl12/`. Its standalone color test failed with SIGHUP
and no visible output. The stock frontend resumed. Further initialization and
launcher behavior must be learned from the existing implementations above.
Device tests include an independent resume watchdog.

The handheld-only `MP240_PROBE_QUIT_AFTER_MS` environment variable (1–60000 ms)
enables normal Qt shutdown for bounded graphics tests. The updated Qt probe
passed its eight-second startup/graceful-exit check, with a Qt 6.8 regression
check also passing. A historical copy under `out/rg40xxh/stock-probe-mali/`
includes the rejected graphics candidate; do not treat it as a usable launcher.

## Earlier image builds

### Plain DDR3 diagnostic (failed on tested unit)

The tested unit has LPDDR3. Reproduce the failed plain ROCKNIX diagnostic
using the separate checksum pin in `packaging/rg40xxh/boot-test.lock.json`:

```sh
./scripts/build-rg40xxh-boot-test.sh
```

The output is
`out/rg40xxh/boot-baseline/ROCKNIX-rg40xxh-ddr3-standard-20261202-boot-test.img.gz`.
Both panel selections failed on the tested unit. Keep this as a diagnostic
artifact; it is not ready for use. Tater Tube is not included in this image.

This preparation preserves the official DDR3 bootloader, kernel, system,
`extlinux.conf`, and DDR3 overlay. It only adds the selected RG40XX H tree as
root-level `dtb.img`, following the
[H700 installation instructions](https://rocknix.org/configure/h700-installation/).
It verifies the official download hash, kernel/system checksums, bootloader and
configuration preservation, selected tree readback, FAT integrity, and compressed
image integrity. These file checks do not establish hardware boot.

The default selects the original panel while its revision remains unconfirmed.
That selection failed the first physical DDR3 test with display corruption;
the v2 selection also failed with no visible activity. Both are failed
diagnostic artifacts for this unit; do not treat either as a usable image.
The output retains `dtb-standard.img` and `dtb-v2.img` for reproducibility.
These small DTB files are boot configuration files, not whole SD images.
`RG40XXH_PANEL=v2` selects the other diagnostic tree; a separate output
directory can be supplied via `RG40XXH_BOOT_TEST_OUTPUT_DIR`.

### Earlier app-integrated DDR4 test

The faster path uses the checksum-pinned official ROCKNIX H700 release in
`packaging/rg40xxh/release.lock.json`. It builds/tests the ARM64 app, bundles its
Qt runtime privately, and validates dependencies and display-free UI startup
inside the actual OS root. Only the app loader receives the private library
search path; external mpv keeps the OS libraries. Hardware acceleration, physical
display/input, sound, and boot still require the real handheld.

Requirements: Docker with an ARM64 Linux engine (including Apple Silicon Macs),
Git, Python 3, curl, and at least 12 GiB free inside Docker. Allow extra headroom.
The official compressed image download is about 1.3 GB.

```sh
./scripts/build-rg40xxh-release-image.sh --build
```

Outputs are under `out/rg40xxh/images/release/`: the `.img.gz`, `SHA256SUMS.txt`,
`build-info.json`, app source archive, dependency report, and startup log. The
builder selects the RG40XX H device tree, updates `SYSTEM.md5`, reads back the
system and boot files, and checks the FAT filesystem before compressing it.
It does not flash an SD card or publish anything.

This earlier test image supports **DDR4 RAM and the original panel only** and
failed to boot on the measured LPDDR3 unit. Do not flash it to that unit again.
The source-build path below also supports alternative RAM/panel selections;
the app-integrated release path needs updating after the DDR3 base boots.

## Prepare a full source build without the handheld

Requirements: Git and Python 3. No Docker or OS compilation is needed for this step.

```sh
./scripts/build-rg40xxh-image.sh --prepare-only
```

This creates a dedicated checkout under `.cache/rocknix-rg40xxh`, selects the
RG40XX H device tree, installs the app package recipe, and snapshots local app
changes into `out/rg40xxh/input/rocknix-source.tar.gz`. It never changes the Pi
image configuration. Repeated preparation is supported; unrelated changes in
the dedicated upstream checkout are rejected.

## Validate or build the image

Docker runs the upstream build environment and uses a named Linux volume for
the build filesystem, including on macOS. The first run builds the upstream
builder container. A full OS/Qt build is substantial: allow hours, plenty of
free disk space (roughly 100 GB of headroom), and at least 8 GB of build RAM.
The hardware's 1 GB RAM is unrelated to build-machine memory requirements.
The wrapper checks free space inside Docker's VM before building; free space on
the macOS host alone does not establish that the Docker disk has room.
Preparation also corrects the pinned source's x86-only host compiler flags on
ARM64 build machines. The configuration check compiles and runs a host program.

```sh
# Check host build dependencies and upstream package resolution, without an OS build.
./scripts/build-rg40xxh-image.sh --check

# Compile the kernel, OS, Qt, media dependencies, and app.
RG40XXH_JOBS=4 ./scripts/build-rg40xxh-image.sh --build
```

Generated images and checksums are written under `out/rg40xxh/images/` and have
`rg40xxh-experimental` in their filenames. No script flashes an SD card or
publishes a release. The GitHub workflow builds/tests the ARM64 app and prepares
sources; it does not claim to have built or tested a complete handheld image.

## RAM and panel revisions

The full-source build's current default is LPDDR4 RAM and the original panel.
The tested unit is LPDDR3 and needs an explicit `RG40XXH_MEMORY=DDR3` selection.
The pinned upstream also has an RG40XX H v2 panel device tree. Check each unit's
revision; the model name and release date alone do not identify its RAM/panel.
Use matching variants when testing:

```sh
RG40XXH_MEMORY=DDR4 RG40XXH_PANEL=v2 ./scripts/build-rg40xxh-image.sh --build
RG40XXH_MEMORY=DDR3 RG40XXH_PANEL=standard ./scripts/build-rg40xxh-image.sh --build
```

Boot configuration selects the device tree directly, so the generated image
does not require copying `dtb.img` by hand. The upstream memory overlay is
preserved for DDR3. Keep the supplied stock SD card as a reference while testing
with a separate card.

## Hardware acceptance work

Before calling this supported, verify on the actual unit:

1. Correct RAM/panel variant boots to a readable 640×480 display.
2. Built-in D-pad/buttons navigate the menu and control fullscreen mpv without
   double actions; controller mapping persists.
3. Speakers, headphone switching, volume keys, brightness, and Wi-Fi setup work.
4. Pair with Tater Tube Server and run a sustained streaming session. Start with
   a server-transcoded H.264/AAC 480p stream; record dropped frames and memory
   before increasing resolution/bitrate. `--hwdec=auto-safe` permits software
   fallback and does not establish that H700 hardware decoding is working.
5. Repeated playback start/stop returns cleanly to the menu; live channel changes,
   subtitles, audio tracks, and server reconnects behave correctly.
6. Check battery drain, power button, suspend/resume, and Wi-Fi recovery. These
   are not validated by an app compile or by upstream emulation support.

Run `tater-tube-diagnostics` over SSH for device/build information and the mpv
driver list. It omits app settings and network credentials. Inspect playback
logs locally before sharing them because upstream mpv logs may contain URLs.

## Checks available now

```sh
python3 -m unittest discover -s tests -p 'Rg40xxhBuildTest.py' -v
cmake -S . -B build-rg40xxh-check -DTATER_TUBE_HANDHELD=ON
cmake --build build-rg40xxh-check --parallel
ctest --test-dir build-rg40xxh-check --output-on-failure
```

On macOS this last sequence is a native development build, not an ARM64 Linux
image. The runtime tests cover Wayland display inheritance and controller routing
while preserving the Pi EGLFS/Xwayland behavior.
