<div align="center">

# 🏔️ SSX 3 — Native PC Port

**A static recompilation of SSX 3, running the original game natively on PC.**

<a href="https://recomplauncher.com/game/ssx3-recomp-3"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="56"></picture></a>
<a href="https://quiverlauncher.com/apps/ssx-3-ssx-3-pc-port">
  <img src="https://quiverlauncher.com/badges/available-on-quiver.png" alt="Available on Quiver Launcher" height="56" />
</a>

[![Latest release](https://img.shields.io/github/v/release/AmarilloNL/ssx3-recomp?style=for-the-badge&label=release&color=ed6e14)](https://github.com/AmarilloNL/ssx3-recomp/releases/latest)
[![Discord](https://img.shields.io/badge/Discord-join-5865f2?style=for-the-badge&logo=discord&logoColor=white)](https://discord.gg/5GyEyDJ8BX)
[![License: MIT](https://img.shields.io/badge/license-MIT-22c55e?style=for-the-badge)](LICENSE)

<a href="https://www.youtube.com/watch?v=VpIgkxxDbOc"><img alt="SSX 3 running natively on PC: watch the video" src="https://img.youtube.com/vi/VpIgkxxDbOc/maxresdefault.jpg" width="720"></a>

<sub>▶ Watch it running on YouTube: 60 fps, up to 4x resolution, no emulator</sub>

</div>

> [!NOTE]
> **Version 1.5.8: fewer antivirus false alarms on the setup.** Report problems in [Issues](https://github.com/AmarilloNL/ssx3-recomp/issues)
> or on the [Discord](https://discord.gg/5GyEyDJ8BX).

> [!CAUTION]
> **You need your own copy of SSX 3**, dumped from your own disc. This repository contains no
> EA code or content, and none will be provided.

From the makers of the [SSX (2012) PC port](https://github.com/AmarilloNL/ssx-recomp).

## ✨ Features

| | |
| --- | --- |
| 🎿 **The whole game** | Intro movies, menus, races and tricks, recompiled from the Xbox code: no emulator. |
| 🎞️ **An even 60 fps** | Every frame is shown on an exact 60 Hz rhythm, as on the console. Split screen and heavy areas stay at 60 too. |
| 🚀 **Smooth on fast screens** | Frame interpolation for 100 Hz and faster screens: a frame drawn between each two the game makes (F1 > Display). |
| 🖥️ **Sharper picture** | Render at 1x to 4x the original 640 x 480, with FXAA, SMAA or MSAA and up to 16x texture filtering. |
| 📐 **Widescreen and ultrawide** | 16:9: the game's own widescreen mode (menus stretched, as on a widescreen TV). Ultrawide (21:9, 32:9): F1 > Display > Aspect ratio > Fit the screen widens the race view to the screen, with the HUD and menus at 16:9 in the middle. Movies stay 4:3. |
| 🎮 **Controllers and keyboard** | Controllers with vibration (Xbox, PlayStation, Switch and more), and the keyboard (its layout is in the settings menu). Two-player split screen with two controllers, or one controller and the keyboard (F1 > Controls > Keyboard: player 2). Button layouts in F1 > Controls: Xbox, PS2 and Custom, each one yours to change. The game's own Default or Pro layout per player is kept between starts. |
| 💾 **PS2 saves** | Your SSX 3 career from the PS2 release, from a PCSX2 memory card or a `.psu` export: see [Saves and settings](#-saves-and-settings). |
| 🖼️ **HD texture packs** | Put a pack in `userdata\textures` and the game draws its pictures instead of its own, PCSX2 packs of the PS2 release included. F1 can save the game's textures for making one. |
| 🧪 **Cheats** | F1 > Cheats: unlimited boost, max uber and super uber, always trick boost, max stats, all gear, infinite money, unlock all, no knockdowns, head start, fast recovery and Super AI. |
| 🔊 **Sound** | The game's 5.1 mix, down to stereo on both speakers. |
| ⚙️ **Settings menu** | F1 (or Back + Start) in the game. Every change is saved at once. |
| 🐧 **Linux and Steam Deck** | The same game built natively for Linux, and on a Steam Deck in a container, so SteamOS stays as it is. Or offline, as one `SSX3.AppImage` file to keep. |

## 🗺️ To-do

**Done in 1.5.8**

- [x] Fewer antivirus false alarms on the setup

**Done in 1.5.7**

- [x] The snow no longer turns black in rare cases ([#22](https://github.com/AmarilloNL/ssx3-recomp/issues/22))
- [x] The setup also works with older CMake versions ([#21](https://github.com/AmarilloNL/ssx3-recomp/issues/21))

**Done in 1.5.6**

- [x] The game no longer freezes for good on PCs with few processor cores ([#20](https://github.com/AmarilloNL/ssx3-recomp/issues/20))

**Done in 1.5.5**

- [x] The setup installs LLVM again on PCs that don't have it ([#19](https://github.com/AmarilloNL/ssx3-recomp/issues/19))
- [x] Updating from a launcher works after you moved your disc image and picked its new place once

**Done in 1.5.4**

- [x] A smoother picture on 60 Hz screens: classic VSync by default there ([#15](https://github.com/AmarilloNL/ssx3-recomp/issues/15))
- [x] F1 > Cheats: Always trick boost: tricks spin twice as fast, as with the Trick Boost pickup ([#18](https://github.com/AmarilloNL/ssx3-recomp/issues/18))
- [x] A new F1 menu in the layout of the SSX (2012) port: pages in a sidebar, settings in cards, switches, lists that open, mouse support

**Done in 1.5.3**

- [x] The setup's build tools check works when a folder in PATH is written in quotes ([#17](https://github.com/AmarilloNL/ssx3-recomp/issues/17))

**Done in 1.5.2**

- [x] PS2 saves exported from a real PS2 as `.psu`, any region ([#16](https://github.com/AmarilloNL/ssx3-recomp/issues/16))
- [x] The setup no longer wrongly says the Visual Studio build tools are incomplete ([#17](https://github.com/AmarilloNL/ssx3-recomp/issues/17))

**Done in 1.5.1**

- [x] Saving over a save imported from the PS2 ([#14](https://github.com/AmarilloNL/ssx3-recomp/issues/14)); saves imported with 1.4.0 or 1.5.0 are fixed at the next start
- [x] Frame interpolation is out of beta

**Done in 1.5.0**

- [x] Ultrawide screens: a wider race view at 21:9 and 32:9 (F1 > Display > Aspect ratio > Fit the screen)

**Done in 1.4.0**

- [x] PS2 saves: your career from the PS2 release, from a PCSX2 memory card ([#14](https://github.com/AmarilloNL/ssx3-recomp/issues/14))
- [x] DualSense, DualShock 4 and Switch Pro controllers on Windows ([#13](https://github.com/AmarilloNL/ssx3-recomp/issues/13))

**Done in 1.3.5**

- [x] The in-race RECOVER prompt shows the button Recover is on in F1 > Controls
- [x] F1 > Display > Skip logos: start without the EA and THX movies

**Done in 1.3.4**

- [x] Linux offline builder: one AppImage builds the game from your disc without the internet, into one `SSX3.AppImage` file to keep
- [x] F1 > Controls: Recover (getting up after a fall) as a button of its own
- [x] A rare crash at start on Linux fixed

**Done in 1.3.3**

- [x] Controller 1P / 2P (Default or Pro) and the other options stay when the game loads a game save
- [x] F1 > Controls button layouts with the game's Pro layout too
- [x] The keyboard as player 2: split screen with one controller and the keyboard

**Done in 1.3.2**

- [x] Two-player split screen: every connected controller reaches the game
- [x] F1 > Controls button layouts on Linux and Steam Deck
- [x] The game's own options kept between starts: sound, speed units, language, HUD and Controller 1P / 2P (Default or Pro)
- [x] PS2 layout: nose and melancholy grabs and the uber rail tricks paired as on the PS2
- [x] Unlock all no longer puts every song back in your playlist
- [x] A simpler setup window in SSX 3's colours

**Done in 1.3.0**

- [x] Linux and Steam Deck
- [x] Frame interpolation: no second image of the rider in tricks, no cracks, holes or floating pieces in the level
- [x] Metro City no longer drops to 30 fps
- [x] HD texture packs: no more black patches on the slopes, and snow with tracks, ripples or rocks keeps that detail

**Done in 1.2.0**

- [x] Button mapping: Xbox, PS2 and Custom layouts in F1 > Controls, every button action changeable
- [x] PS2 layout: the grab pairs for ubers on L1 + L2 and R1 + R2, as on the PS2
- [x] Restart button in F1 when a change needs a restart
- [x] Settings explanations no longer run into the button hints

**Done in 1.1.0**

- [x] HD texture packs (replacement textures), PCSX2 packs of the PS2 release included
- [x] Next event after a won race no longer stays on Loading... with Unlock all on
- [x] The rider select no longer drops to 10 fps with frame interpolation on
- [x] The mouse wheel scrolls the Cheats list

**Done in 1.0.0**

- [x] High refresh rates: frame interpolation for 100 Hz and faster screens
- [x] PS2 control scheme: the shoulder buttons as dedicated grab buttons
- [x] Cheat menu: infinite boost, infinite money, unlock everything and more

## 💿 Supported discs

| Release | Platform | Disc image checked |
| --- | --- | --- |
| SSX 3 (Europe) (En,Fr,De,Es) | original Xbox | `default.xbe` SHA-1 `1ad088aae763854a54a3f61dc53b13b972debdd1` |
| SSX 3 (USA) | original Xbox | `default.xbe` SHA-1 `f077e2884e4d72a7d1e06bcfe6075aebfe6e63ab` |

The setup recognises which one you have: pick your disc image and it builds that release.

Full disc dumps (as Redump's, 7.3 GB, `default.xbe` SHA-1 `ba876cc11ad38650eac9831b1c7f8c4dbf7c5ba9` Europe, `8906a2ab757a3941af9e6c90269017aedfe4e898` USA) work too: their `default.xbe` lacks the one-byte media patch that xiso images carry, and the setup applies it in its copy of the game's files, never in your disc image.

## 📥 Installing

| Step | |
| --- | --- |
| 1 | Download **`ssx3-recomp.exe`** from the [latest release](https://github.com/AmarilloNL/ssx3-recomp/releases/latest) and put it in a folder of its own, e.g. `C:\Games\SSX 3`. |
| 2 | Run it, click **Get started**, choose your SSX 3 disc image (`.iso`), then **Install**. |
| 3 | It downloads the port's source (`ssx3-recomp-source.zip` of the same release, checked against the fingerprint the setup carries) and, the first time, the build tools it needs (Visual Studio Build Tools, LLVM, CMake, Ninja, Python; Windows asks for permission), then recompiles the game on your PC: **10 to 30 minutes**. |
| 4 | Click **Play**, or use the `SSX 3` shortcut on your desktop. To rebuild or change the disc image later: **Install / Manage**. |

You need about **15 GB** of free space and an internet connection for the first install. Your
disc's files are copied into the folder; nothing is downloaded from EA. The source zip is kept in the
folder, so a rebuild works offline; you can also put it next to `ssx3-recomp.exe` yourself.

**With [RecompLauncher](https://recomplauncher.com):** pick your disc image there, and it checks it,
sets SSX 3 up, keeps it up to date and shows the game's settings on its page.

### 🐧 Linux

Download **`ssx3-linux-installer.sh`** from the [latest release](https://github.com/AmarilloNL/ssx3-recomp/releases/latest) and run it (or double-click it: it opens a terminal window of its own):

```bash
bash ssx3-linux-installer.sh
```

It asks where SSX 3 should go (an `SSX3-PC` folder there; `~/SSX3-PC` if you just click OK, or an
SD card on a Steam Deck) and for your SSX 3 disc image, installs the build tools it needs with your
package manager (pacman, apt or dnf; it asks for your password), recompiles the game on your PC
(**10 to 30 minutes** the first time) and adds **SSX 3** to your app menu. The game goes in
`SSX3-PC/source/dist/SSX3` there (`--folder` chooses without the dialog); your saves in
`~/.local/share/ssx3`. The drive must be a Linux one: an SD card formatted by SteamOS works, one
formatted for Windows (exFAT, NTFS) doesn't, and the installer says so. Run the installer again to
update: it offers the folder you chose last time.
It needs SDL3, so a recent distribution: Arch and its relatives, Fedora 41, Ubuntu 25.04, Debian 13 or newer.

### 📦 Linux, offline (AppImage)

To keep a copy that works without the internet, now and later: download
**`ssx3-builder-x86_64.AppImage`** (about 355 MB) from the [latest release](https://github.com/AmarilloNL/ssx3-recomp/releases/latest),
make it executable and run it (or double-click it: it opens a terminal window of its own):

```bash
chmod +x ssx3-builder-x86_64.AppImage
./ssx3-builder-x86_64.AppImage
```

It asks for your SSX 3 disc image and builds the game from it with everything it needs inside the
AppImage: no downloads, no package manager, no password (**10 to 30 minutes**, about 10 GB free space
in `~/.cache` while it builds). The result is **`SSX3.AppImage`** (about 2 GB) next to the builder, or
in your home folder if the builder's folder is read-only; `--out <folder>` puts it elsewhere. That's
your game in one file. Keep both files; run `SSX3.AppImage` on any Linux PC or Steam Deck with
glibc 2.38 or newer (Ubuntu 24.04, Fedora 39, Debian 13, SteamOS 3.5 and newer). Your saves are in
`~/.local/share/ssx3`, the game's settings and logs in `~/.local/share/ssx3/appimage`.
On a Steam Deck, add `SSX3.AppImage` to Steam as a non-Steam game.

On a system without FUSE (an AppImage then won't start), unpack it and run it from there:
`./ssx3-builder-x86_64.AppImage --appimage-extract`, then `squashfs-root/AppRun`.
`--help` lists the builder's options. Each release has its own builder, which builds that version.

**With [RecompLauncher](https://recomplauncher.com) on Linux:** it uses this builder. Pick your disc
image there, and it builds SSX 3 offline in the game's folder and starts it from there; the saves,
settings and logs stay in that folder too (`source/dist/SSX3`), as on Windows.

### 🎮 Steam Deck

The same installer, from **Desktop Mode** (Konsole). SteamOS can't install the build tools, so the
build runs in a container (podman, part of SteamOS 3.5 and newer): the first time it downloads about
500 MB for it. Then add `~/SSX3-PC/source/dist/SSX3/ssx3` to Steam as a **non-Steam game** to play it
in Game Mode. **View + Menu** opens the settings (F1).

## 🔄 Updating

Open `ssx3-recomp.exe` (or the `SSX 3` shortcut) and click **Check for updates**. It downloads the
newest version and rebuilds the game, which takes a few minutes. Your saves and settings stay.

On Linux, run `ssx3-linux-installer.sh` again. With the AppImage, download the new release's
`ssx3-builder-x86_64.AppImage` and run it: it makes a new `SSX3.AppImage`, and your saves and settings stay.

## ⚙️ Settings (F1)

Press **F1** (or **Back + Start** on a controller) in the game.

| Page | Settings |
| --- | --- |
| **Display** | Windowed, borderless or fullscreen · aspect ratio 4:3, 16:9 or fit the screen (ultrawide) · VSync · FPS counter · skip the logo movies |
| **Graphics** | Render resolution 1x to 4x · anti-aliasing (FXAA, SMAA, MSAA 2x / 4x) · texture filtering · HD textures · dump textures · lightning |
| **Audio** | Volume |
| **Controls** | Profile (Xbox, PS2, Custom) · the button of each action: jump, boost, handplant, tweak, the four grabs, punches, recover · vibration · keyboard as player 1 or 2 |
| **Cheats** | Unlimited boost, max stats, unlock all and more, each a switch |
| **Keyboard** | What each key does |

| Key | Controller | Does |
| --- | --- | --- |
| Up / Down | D-pad / left stick | Pick a setting |
| Left / Right | D-pad / left stick | Change it |
| Enter / Space | A | Switch it on or off, open its list of choices, press the button |
| Shift + Tab / Tab | LB / RB | Previous or next page |
| Esc | B | Close the list, or the menu |
| R | X | Restart the game when a change needs it (asks first) |
| — | Y | Quit the game (asks first) |

The mouse works too: click, drag the volume, scroll with the wheel.

## 🖼️ HD texture packs

**Playing with a pack:** put its files in `source\dist\SSX3\userdata\textures` (subfolders are
fine) and start the game. **F1 > Graphics > HD textures** turns packs off and on (after a restart).

**PCSX2 packs work too.** A texture pack made for the PS2 release in PCSX2 (a `replacements` folder
of `.dds` files) can go in `textures` as it is. Its names are PS2 texture hashes, so the game finds
each picture by its look instead: the first time a texture shows up it is compared with the pack,
and the match is remembered in `textures\pcsx2-matches.txt`. Textures the Xbox release has of its
own, and very small ones, keep their original look.

**Making a pack:** turn on **F1 > Graphics > Dump textures** and play. Every texture the game shows
is saved once to `userdata\textures-dump` as a PNG, named like `256x256_0C_1A2B3C4D5E6F7A8B.png`
(size, format, key). Draw a new version at any size up to 4096 a side, keep the 16-character key at
the end of the name, and put it in `textures`. PNG, JPEG and BMP work.

> [!TIP]
> Many textures keep colour under fully transparent pixels, and the game uses it. Keep it when you
> edit: some image editors wipe it, and the slopes then turn black.

## 💾 Saves and settings

Both stay in the install folder: saves in `source\dist\SSX3\userdata`, settings in
`source\dist\SSX3\ssx3.toml`. On Linux the settings are there too and the saves are in
`~/.local/share/ssx3` (HD texture packs then go in `~/.local/share/ssx3/textures`). With
`SSX3.AppImage` the settings are in `~/.local/share/ssx3/appimage`.

**Your PS2 career:** put a PCSX2 memory card (`Mcd001.ps2`), or the save itself from a PCSX2 folder
memory card (the `BASLUS-20772-GAM0001` file, or that whole folder), or a `.psu` save exported from a
real PS2 (any region, e.g. `BESLES-51697-GAM0001.psu`), in the `ps2-saves` folder next to
the saves (`source\dist\SSX3\userdata\ps2-saves`; on Linux `~/.local/share/ssx3/ps2-saves`). The next
start adds every SSX 3 game save on it to the game's saves, under the name it had on the PS2, and moves
the file into `ps2-saves\imported`. Load it from **Options > Save/Load > Load game**. Use a copy of your
memory card, not the one PCSX2 is using.

## 🗑️ Uninstalling

| Step | |
| --- | --- |
| 1 | To keep your saves, copy `source\dist\SSX3\userdata` somewhere else first. |
| 2 | Delete the SSX 3 folder (the one with `ssx3-recomp.exe`) and the `SSX 3` shortcut on your desktop. Nothing else of the port is on your PC. |
| 3 | Optional: the build tools the setup installed stay, since other programs can use them too. Remove them in **Settings → Apps → Installed apps** (Visual Studio Build Tools 2022, LLVM, CMake, Python 3.13), and Ninja with `winget uninstall Ninja-build.Ninja`. |

On Linux: delete `~/SSX3-PC` and `~/.local/share/applications/ssx3-recomp.desktop` (and
`~/.local/share/ssx3` with your saves, if you want them gone too). On a Steam Deck, also the build
container: `podman rmi $(podman images -q ssx3-build)`. With the AppImage: delete `SSX3.AppImage`, the
builder, `~/.local/share/ssx3/appimage` (the game's settings and logs) and `~/.cache/ssx3-builder` if a
build folder was kept.

## ⚠️ Known limits

- Only **SSX 3 (Europe) (En,Fr,De,Es)** and **SSX 3 (USA)** for the original Xbox are supported so far.
- **60 fps only:** SSX 3 runs its game at 60 steps a second, so a higher frame rate would make the whole game faster.
- Very rarely, a race stays on **Loading...** (cause not found yet). Restarting the game helps.
- **Linux and Steam Deck are new:** tested on one Linux PC (CachyOS, NVIDIA), and players report it
  running on their Linux PCs and on a Steam Deck.

## 🛠️ Building from your disc (developers)

Needs Windows, Visual Studio 2022 Build Tools, LLVM (clang-cl), the Vulkan SDK, SDL3 (in
`tools/deps`), Python 3 and the [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) toolkit at
v0.18.0 in `tools/xboxrecomp` with `patches/xboxrecomp-v0.18.0-ssx3.patch` applied. Then:

```powershell
scripts\prepare.ps1 -Iso "<your SSX 3 disc image>.iso" -Out "<folder>"
```

copies the disc's files to `<folder>\game`, checks the release, recompiles it and puts
`ssx3.exe` next to them. What differs between the releases (where the port's hooks are in each
`default.xbe`) is in `src/release/`; `scripts/port-addresses.py` finds one release's addresses in another.

## 📄 License

The port's own code is [MIT](LICENSE). Third-party notices are in [NOTICE](NOTICE).
