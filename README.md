<div align="center">

# 🏔️ SSX 3 — Native PC Port

**A static recompilation of SSX 3, running the original game natively on PC.**

[![Latest release](https://img.shields.io/github/v/release/AmarilloNL/ssx3-recomp?style=for-the-badge&label=release&color=ed6e14)](https://github.com/AmarilloNL/ssx3-recomp/releases/latest)
[![Discord](https://img.shields.io/badge/Discord-join-5865f2?style=for-the-badge&logo=discord&logoColor=white)](https://discord.gg/5GyEyDJ8BX)
[![License: MIT](https://img.shields.io/badge/license-MIT-22c55e?style=for-the-badge)](LICENSE)

<a href="https://recomplauncher.com/game/ssx3-recomp-3"><picture><source media="(prefers-color-scheme: dark)" srcset="https://recomplauncher.com/assets/press/launcher/badge-light.svg"><img alt="Get it on RecompLauncher" src="https://recomplauncher.com/assets/press/launcher/badge-dark.svg" height="48"></picture></a>

<a href="https://www.youtube.com/watch?v=94upjmjBJ74"><img alt="SSX 3 running natively on PC: watch the video" src="https://img.youtube.com/vi/94upjmjBJ74/maxresdefault.jpg" width="720"></a>

<sub>▶ Watch it running on YouTube: 60 fps, up to 4x resolution, no emulator</sub>

</div>

> [!WARNING]
> **Early version (v0.3.0).** The menus, movies and races run at an even 60 fps, but things are
> still being fixed. Report problems in [Issues](https://github.com/AmarilloNL/ssx3-recomp/issues)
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
| 🖥️ **Sharper picture** | Render at 1x to 4x the original 640 x 480, with FXAA, SMAA or MSAA and up to 16x texture filtering. |
| 📐 **16:9 widescreen** | The game's own widescreen mode. Menus are stretched, as on a widescreen TV; movies stay 4:3. |
| 🎮 **Controllers and keyboard** | Controllers with vibration, and the keyboard (its layout is in the settings menu). |
| 🔊 **Sound** | The game's 5.1 mix, down to stereo on both speakers. |
| ⚙️ **Settings menu** | F1 (or Back + Start) in the game. Every change is saved at once. |

## 💿 Supported discs

| Release | Platform | Disc image checked |
| --- | --- | --- |
| SSX 3 (Europe) (En,Fr,De,Es) | original Xbox | `default.xbe` SHA-1 `1ad088aae763854a54a3f61dc53b13b972debdd1` |
| SSX 3 (USA) | original Xbox | `default.xbe` SHA-1 `f077e2884e4d72a7d1e06bcfe6075aebfe6e63ab` |

The setup recognises which one you have: pick your disc image and it builds that release.

## 📥 Installing

| Step | |
| --- | --- |
| 1 | Download **`ssx3-recomp.exe`** from the [latest release](https://github.com/AmarilloNL/ssx3-recomp/releases/latest) and put it in a folder of its own, e.g. `C:\Games\SSX 3`. |
| 2 | Run it, choose your SSX 3 disc image (`.iso`), then **Install**. |
| 3 | The first time it installs the build tools it needs (Visual Studio Build Tools, LLVM, CMake, Ninja, Python; Windows asks for permission) and recompiles the game on your PC: **10 to 30 minutes**. |
| 4 | **Play SSX 3**, or use the `SSX 3` shortcut on your desktop. |

You need about **15 GB** of free space and an internet connection for the first install. Your
disc's files are copied into the folder; nothing is downloaded from EA.

**With [RecompLauncher](https://recomplauncher.com):** pick your disc image there, and it checks it,
sets SSX 3 up, keeps it up to date and shows the game's settings on its page.

## 🔄 Updating

Open `ssx3-recomp.exe` (or the `SSX 3` shortcut) and click **Check for updates**. It downloads the
newest version and rebuilds the game, which takes a few minutes. Your saves and settings stay.

## ⚙️ Settings (F1)

Press **F1** (or **Back + Start** on a controller) in the game.

| Tab | Settings |
| --- | --- |
| **Display** | Windowed, borderless or fullscreen · aspect ratio 4:3 or 16:9 · VSync · FPS counter |
| **Graphics** | Render resolution 1x to 4x · anti-aliasing (FXAA, SMAA, MSAA 2x / 4x) · texture filtering |
| **Audio** | Volume |
| **Controls** | Vibration |
| **Keyboard** | What each key does |

| Key | Controller | Does |
| --- | --- | --- |
| Up / Down | D-pad / left stick | Pick a setting |
| Left / Right | D-pad / left stick | Change it |
| Enter / Space | A | Next choice |
| Tab / Shift + Tab | LB / RB | Switch tabs |
| Esc | B | Close the menu |
| — | Y | Quit the game (asks first) |

## 💾 Saves and settings

Both stay in the install folder: saves in `source\dist\SSX3\userdata`, settings in
`source\dist\SSX3\ssx3.toml`.

## 🗑️ Uninstalling

| Step | |
| --- | --- |
| 1 | To keep your saves, copy `source\dist\SSX3\userdata` somewhere else first. |
| 2 | Delete the SSX 3 folder (the one with `ssx3-recomp.exe`) and the `SSX 3` shortcut on your desktop. Nothing else of the port is on your PC. |
| 3 | Optional: the build tools the setup installed stay, since other programs can use them too. Remove them in **Settings → Apps → Installed apps** (Visual Studio Build Tools 2022, LLVM, CMake, Python 3.13), and Ninja with `winget uninstall Ninja-build.Ninja`. |

## ⚠️ Known limits

- Only **SSX 3 (Europe) (En,Fr,De,Es)** and **SSX 3 (USA)** for the original Xbox are supported so far.
- **60 fps only:** SSX 3 runs its game at 60 steps a second, so a higher frame rate would make the whole game faster.
- Split screen at 60 fps hasn't been tested with two controllers yet.
- Very rarely, a race stays on **Loading...** (cause not found yet). Restarting the game helps.
- Windows only for now.

## 🗺️ To-do

**Being worked on now**

- [ ] **High refresh rates:** 120 Hz and up, as an option (today the game runs at 60)
  - [x] Race clock and speed right at 120 Hz
  - [ ] The time limit in Freestyle events (Slopestyle and the others)
  - [ ] Jumps and aerials
  - [ ] The USA release

**Being looked into**

- [ ] Menu art missing on some Intel integrated graphics ([#2](https://github.com/AmarilloNL/ssx3-recomp/issues/2))

**Planned**

- [ ] Smooth camera option
- [ ] HD texture packs (replacement textures)
- [ ] PS2 control scheme: the shoulder buttons as dedicated grab buttons
- [ ] Cheat menu: infinite boost, infinite money, unlock everything and more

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

## 🔏 Code signing policy

Free code signing provided by [SignPath.io](https://about.signpath.io), certificate by
[SignPath Foundation](https://signpath.org). *(Applied for: releases are signed once the project is
approved.)*

| Role | Who |
| --- | --- |
| Committers and reviewers | [AmarilloNL](https://github.com/AmarilloNL) |
| Approvers | [AmarilloNL](https://github.com/AmarilloNL) |

The setup is built from this repository's source by the [Release build](.github/workflows/release.yml)
workflow on GitHub's own machines, and every release is approved by hand before it is signed.

**Privacy policy:** this program will not transfer any information to other networked systems
unless specifically requested by the user or the person installing or operating it. Installing
downloads the build tools from their publishers (Visual Studio Build Tools, LLVM, CMake, Ninja,
Python, and a Python package from PyPI) and the build package from this project's GitHub releases;
**Check for updates** asks GitHub for the latest release. The game itself doesn't go online.

## 📄 License

The port's own code is [MIT](LICENSE). Third-party notices are in [NOTICE](NOTICE).
