# Install Tater Tube Retro on Steam Deck or Linux

Use the desktop installer for Steam Deck or a 64-bit x86 Linux computer.
It installs the app, media player, RetroArch, compatible game engines and
PC Link under your own account. Keep at least 4 GB free during installation.

## Steam Deck

1. Switch to **Desktop Mode**.
2. Download **Install-Tater-Tube.desktop** from the
   [Retro release](https://github.com/TaterTotterson/Tater-Tube-Retro/releases/latest)
   for version 2.0 or later.
3. Open the file, allow it to run and keep the Deck awake until the installer
   confirms the download and installation.
4. Return to **Gaming Mode → Library → Non-Steam → Tater Tube**.
5. Follow the pairing prompt to connect to Tater Tube Server.

If the shortcut is missing, open Steam in Desktop Mode and choose
**Games → Add a Non-Steam Game to My Library**. Select **Tater Tube** or
browse to `~/.local/bin/tater-tube`. Run the installer again to attach the
library artwork. For unresponsive buttons, select **Controller Settings →
Templates → Gamepad** in Steam.

## Linux PC

Download **install-steam-deck.sh** from the same release. In the download
folder run the following command as your normal user.

```sh
bash install-steam-deck.sh --no-add-to-steam
```

The installer uses Bash, curl, tar and zstd. You can omit
`--no-add-to-steam` to request a Steam shortcut. Launch **Tater Tube** from
your applications menu or run `~/.local/bin/tater-tube`.

## Upgrading from the original Steam edition

Before upgrading, add your movies, shows, music, games and YouTube playlists
to [Tater Tube Server](https://github.com/TaterTotterson/tater-tube-server).
Retro 2.0 uses that server for these libraries. PC Link and Over The Air
still work independently.

In Tater Tube, choose **Settings → System → Check For Updates → Install Update**.
If the old app cannot find 2.0, close it and run the Retro installer above
using the same Linux account. You can keep your existing Steam shortcut.

The installer replaces `~/.local/share/tater-tube/app`. Settings, pairings,
saves and cache stay in `~/.local/share/240-MP` by default. Existing saves
stay local until you choose to transfer them. Future updates come directly
from Retro through **Check For Updates**.
