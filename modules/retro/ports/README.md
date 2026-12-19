# Game Center ports

Port manifests describe allowlisted native game engines. Approved engines can
be bundled, but no ROM, disc image, BIOS, user-generated game archive, extracted
game asset, or credential is shipped. Bundled ports match game filenames and
extensions without reading ROM contents for MD5/SHA checks. Game names ignore
case, spaces and punctuation, and canonical `baserom` filenames are recognized.
The selected engine handles ROM-version compatibility at launch. Cartridge
ports copy the selected ROM into their private writable directory. Disc ports
can read the image directly or cache it locally. Other manifests may still
opt into the legacy hash or engine-validation modes.

Pi and handheld builds prepare cartridge copies outside the UI thread. Home
cancels preparation and discards a partial copy.

Add your games to the ROM folder indexed by Tater Tube Server. Check the
system assignments on the server so Game Center can match games to ports.

## Ports that install on first play

On a 64-bit Pi or muOS image, put your **uncompressed** game file in one of
the folders below, relative to the ROM folder on your server.
Keep the game name in the filename. You can leave the region and revision
in the name. Rescan on the server, then select **Refresh games** in Game Center and open
**Game Center → Ports**.

| Game and engine | Example folder | Game file |
| --- | --- | --- |
| [Banjo-Kazooie · Lighthouse](https://github.com/HarbourMasters/Lighthouse) | `nintendo/nintendo64` or `N64` | US 1.0 or 1.1, PAL or Japan, `.z64` |
| [Paper Mario · PaperBoat](https://github.com/HarbourMasters/PaperBoat) | `nintendo/nintendo64` or `N64` | USA, `.z64` |
| [Perfect Dark](https://github.com/perfect-dark-pc-port/perfect_dark) | `nintendo/nintendo64` or `N64` | USA Rev 1, `.z64` |
| [Zelda · A Link to the Past](https://github.com/snesrev/zelda3) | `nintendo/snes` or `SNES` | USA 1.0, `.sfc` or `.smc` |
| [Sonic 3 & Knuckles · A.I.R.](https://sonic3air.org/) | `sega/megadrive` or `Genesis` | One combined original ROM, `.bin`, `.md` or `.gen` |
| [Halo · Combat Evolved](https://github.com/kirklandsig/halo-ce-anbernic-rg35xx) | `microsoft/xbox` or `Xbox` | Original Xbox USA or Europe, `.iso` or `.xiso`. See devices below. |

**Install on Play** means the first launch needs internet access to fetch
the engine from GitHub. Tater checks the downloads before running them and
reuses them on later launches. You still need access to your game library.
The engine may ask to generate game files from your ROM. For PaperBoat, choose
**Yes** to generate the archive and confirm the ROM it finds. Lighthouse may
ask to run after extraction. Allow a few minutes and use **Home** to cancel.

**Halo** appears on the RG35XX H, RG40XX H, RG34XX SP and RGCUBEXX. Allow
about 3 GB of free space for maps and the game's own cache, separate from the
ROM download limit. Leave space for the downloaded disc image as well.
Keep the original image in your Xbox folder. PC game files are incompatible with this port.

The [engine list](../../../scripts/arm64-ports/engines.json) pins the
[RHH-Ports](https://github.com/JeodC/RHH-Ports),
[PortMaster](https://github.com/PortsMaster/PortMaster-New) and
[Halo](https://github.com/kirklandsig/halo-ce-anbernic-rg35xx/releases/tag/v2026.11.15)
downloads by version and SHA-256. Tater uses filenames for game discovery.
Each engine checks its own supported versions when it loads the game.

## Bundled ports

The sm64coopdx integration is built from pinned v1.5.1 source and applies the
small patch under
`packaging/ports/sm64coopdx` to add **Exit to Tater Tube** at the bottom of the
pause menu. No ROM or extracted Nintendo game data is included. Place a supported
original ROM under `nintendo/nintendo64` or a flat `N64` folder in the
configured game library, then refresh the Game Center list.

Developers can rebuild the engine with `scripts/build-sm64coopdx-port.sh`. The
SteamOS release uses its Ubuntu 22.04 builder, while Raspberry Pi releases build
the same pinned source natively for arm64.

The 2 Ship 2 Harkinian integration is built from pinned 4.0.2 source. Its patch
automatically imports the ROM selected by Game Center, avoiding
desktop file-picker dialogs on a controller-only system, and labels the normal
quit command **Exit to Tater Tube**. The generated `mm.o2r` remains in the port's
private user directory and is never part of a release. Developers can rebuild
the engine with `scripts/build-2ship2harkinian-port.sh`.

The Ship of Harkinian integration is built from pinned 9.2.3 source. It accepts
the upstream-supported Ocarina of Time ROM hashes, automatically processes the
ROM selected by Game Center, and changes the normal quit action to
**Exit to Tater Tube**. The user-generated `oot.o2r` or `oot-mq.o2r` remains in
the port's private user directory. Only the engine and its port-owned `soh.o2r`
are bundled. Developers can rebuild it with `scripts/build-shipwright-port.sh`.

The SpaghettiKart integration is built from pinned 1.0.0 source. It accepts the
upstream-supported Mario Kart 64 (USA) ROM, automatically processes the ROM
selected by Game Center, enables controller navigation, and provides
**Exit to Tater Tube** in its settings menu. The user-generated `mk64.o2r`
remains in the port's private user directory. Only the engine and its port-owned
`spaghetti.o2r` are bundled. Developers can rebuild it with
`scripts/build-spaghettikart-port.sh`.

The Starship integration is built from pinned 2.0.0 source. It accepts the
upstream-supported Star Fox 64 USA 1.0 and 1.1 ROMs, automatically processes the
ROM selected by Game Center, enables controller navigation, and labels
the normal quit action **Exit to Tater Tube**. The user-generated `sf64.o2r`
remains in the port's private user directory. Only the CC0 engine and its
port-owned `starship.o2r` are bundled. Developers can rebuild it with
`scripts/build-starship-port.sh`.

The Dusklight integration is built from pinned 1.4.1 CC0 source. It accepts the
upstream-supported GameCube USA and EUR releases in ISO/GCM, CISO, GCZ, NFS,
RVZ, WBFS, WIA, or TGC form. Game Center also recognizes legacy `.nkit.iso`
images and uses them directly when Dusklight's disc loader can open their data
partition and filesystem. The engine checks compatibility at launch. Game
Center caches network disc images for Dusklight and opens local images
directly. Flat `GameCube` folders and the grouped `nintendo/gamecube` layout are
both supported. Its normal quit menu is labelled **Exit to Tater Tube**. Developers
can rebuild it with `scripts/build-dusklight-port.sh`. Linux requires Vulkan;
Raspberry Pi support therefore depends on a working Mesa V3DV driver and
suitable performance.

For development, `TATER_TUBE_SM64COOPDX` may point directly to the executable or
its containing directory.

`TATER_TUBE_2SHIP2HARKINIAN` provides the same override for the 2Ship launcher.

`TATER_TUBE_SHIPWRIGHT` provides the same override for the Shipwright launcher.

`TATER_TUBE_SPAGHETTIKART` provides the same override for the SpaghettiKart
launcher.

`TATER_TUBE_STARSHIP` provides the same override for the Starship launcher.

`TATER_TUBE_DUSKLIGHT` provides the same override for the Dusklight launcher.
