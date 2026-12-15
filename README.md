<p align="center">
  <img src="assets/images/tater-tube-readme.png" alt="Tater Tube" width="520">
</p>

<p align="center">
  <a href="https://tatertube.tv">
    <img src="https://img.shields.io/badge/Tater%20Tube-Website-F28C28?style=for-the-badge" alt="Visit the Tater Tube website" />
  </a>
  <a href="https://github.com/TaterTotterson/tater-tube-server">
    <img src="https://img.shields.io/badge/Tater%20Tube%20Server-2D333B?style=for-the-badge&amp;logo=github&amp;logoColor=white" alt="Tater Tube Server on GitHub" />
  </a>
</p>

<p align="center">
  <a href="https://taterassistant.com">
    <img alt="Visit Tater Assistant" src="https://img.shields.io/badge/Tater%20Assistant-Visit%20Website-F28C28?style=for-the-badge&logo=googlechrome&logoColor=white" />
  </a>
</p>

# Tater Tube Retro

A retro TV and media player for **Raspberry Pi and Linux handhelds**. Watch your
movies and shows, listen to music, tune into live TV, play retro games, or stream
your PC—all from a controller-friendly menu.

Tater boots straight into the app. Ready-to-flash images include the playback
and gaming tools, so you can start by connecting your media services.

**[Download the latest release](https://github.com/TaterTotterson/Tater-Tube-Retro/releases/latest)**
· [Raspberry Pi setup](INSTALL.md)
· [Handheld setup](HANDHELDS.md#install-and-update)
· [What's new](CHANGELOG.md)

Looking for Steam Deck or a Linux desktop? Visit the separate
[Steam edition](https://github.com/TaterTotterson/Tater-Tube-Steam).

## Choose your device

| Your setup | Image to choose |
|---|---|
| Raspberry Pi 4 connected to an NTSC CRT | `crt-ntsc` |
| Raspberry Pi 4 connected to a PAL CRT | `crt-pal` |
| Raspberry Pi 5 connected to an HDMI screen | `pi5-hdmi-auto` |
| Anbernic or TrimUI handheld listed below | The image for your exact model |

The handheld edition includes **14 models with built-in Wi-Fi**:

- **Anbernic:** RG Vita Pro, RG34XX H, RG34XX SP, RG35XX H, RG35XX PLUS,
  RG35XX PRO, RG35XX SP, RG40XX H, RG40XX V, RGCUBEXX, and RG SP.
- **TrimUI:** Brick, Brick Pro, and Smart Pro.

Handheld images are based on [muOS](https://muos.dev), with Tater's own startup,
setup, settings, and recovery screens. Models that need an external Wi-Fi
adapter are excluded. The [handheld guide](HANDHELDS.md) lists the image name
for each model.

## Get started

1. **Download your image** from the [release page](https://github.com/TaterTotterson/Tater-Tube-Retro/releases/latest).
   Use the download table to find your device or Pi display type.
   If it comes in numbered parts, [join them first](#if-the-image-is-split-into-parts).
2. **Flash the image** to an SD card with Raspberry Pi Imager or balenaEtcher.
   Back up anything you need from the card first.
3. **Insert the card and power on.** On dual-slot handhelds, use the system
   slot, usually labelled **TF1/INT**.
4. **Connect to your home network.** A new handheld install shows Tater's setup
   screen, prepares the card, and restarts once. Its first app launch then walks
   you through Wi-Fi. For Pi networking and display setup, follow the
   [Pi setup guide](INSTALL.md#flash-the-ready-to-flash-image).
5. **Connect your media** in Settings, then open the section you want to use.

### If the image is split into parts

Some images are too large for a single GitHub download. Download the image's
`.parts.json` file, **every matching numbered part**, and `join-images.py` into
one folder. From that folder, run:

```sh
python3 join-images.py "your-image.parts.json"
```

Replace `your-image.parts.json` with the name you downloaded. The tool checks
and joins the files into one `.img.gz` or `.img.xz` image for flashing.
**Flash the joined image, not an individual part.**

## Connect your media

Use the services you already have; you only need to set up the sections you
want to use.

| Section | What it's for |
|---|---|
| **The Tube** | Your Tater Tube Server library, streaming, and custom TV channels |
| **Video on Demand** | Movies and shows from Emby, Jellyfin, or Plex |
| **Tape Deck** | Music from your connected media server, with a cassette-style player |
| **Public Access** | Saved YouTube playlists and shuffled TV-style channels |
| **Over The Air** | Live TV from an HDHomeRun tuner on your network |
| **Game Center** | Retro games from RetroNAS or a local ROM folder, plus native game ports |
| **PC Link** | Games and apps streamed from a PC running Sunshine |
| **Local Files** | Videos and playlists stored on your device or attached storage |

[Tater Tube Server](https://github.com/TaterTotterson/tater-tube-server) runs
separately on your computer or NAS. Its repository has the server setup guide.
For other services, add the server address or account in Tater's settings.

On Pi, you can also use Web Setup from a phone or computer on the same network:
open `http://YOUR-PI-IP:24024/setup`, replacing `YOUR-PI-IP` with your Pi's address.
Handheld setup and device settings are available directly on the handheld.

## Everyday controls

- **D-pad:** move through menus.
- **Confirm (usually A):** open the selected item.
- **B / Back:** go back; from the main menu, open Settings.
- **Home:** exit a game or cancel a ROM download.

On handhelds, go to **Settings → System → Device Settings** for Wi-Fi,
Bluetooth, brightness, sound, power, time, storage, and SSH access. Battery level
and charging status appear at the top right of the main menu.

Pi images also support Bluetooth controllers and Argon IR remotes. Controller
mapping and Pi hardware options are covered in the [Pi guide](INSTALL.md).

## Games and storage

Game Center uses **your own game files**. Connect a RetroNAS library or choose
a local ROM folder in Game Center settings. Some systems also need BIOS files,
and native ports may require a particular game version; see the
[game-port guide](modules/retro/ports/README.md).

Games from your network library are downloaded when needed. A preparation
screen shows progress and download speed, and **Home** cancels the download.

Downloaded games have a storage limit: by default, up to half the data drive,
with a maximum of 128 GB. Change **ROM Download Cache Limit** in Game Center
settings if you want a different limit. When more room is needed, Tater removes
the downloaded games you have not played for the longest time. Your saves,
settings, and original library stay in place. Removed downloads can be fetched
again the next time you play.

## Keep Tater up to date

Open **Settings → System → Check For Updates**. Normal updates keep your
settings, saves, Wi-Fi profiles, and downloaded games. You do not need to flash
the SD card again for these app updates.

Updates are matched to your device. If a release needs a fresh image, follow its
release notes and back up your data before reflashing.

## Help and more information

- [Raspberry Pi installation and setup](INSTALL.md)
- [Handheld models, installation, and recovery](HANDHELDS.md)
- [Release notes](CHANGELOG.md)
- [Report a problem](https://github.com/TaterTotterson/Tater-Tube-Retro/issues)—include
  your device, Tater version, and what happened.
- [Build from source and developer notes](BUILDING.md)
- [Local control API](INSTALL.md#local-control-api)

## Credits and license

Tater Tube started as a fork of
[anthonycaccese/240-MP](https://github.com/anthonycaccese/240-MP). The handheld
edition builds on [muOS](https://muos.dev) and its device support.

Tater Tube is licensed under the **GNU General Public License v3.0**. See
[LICENSE](LICENSE) for the terms, including source-sharing requirements when
redistributing modified versions. The Tater name and logo are covered by the
[Tater Trademark Policy](TRADEMARKS.md).
