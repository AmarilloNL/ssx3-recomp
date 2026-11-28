<div align="center">

# 🏔️ SSX 3 — Native PC Port

**A static recompilation of SSX 3, aiming to run the original game natively on PC.**

[![Discord](https://img.shields.io/badge/Discord-join-5865f2?style=for-the-badge&logo=discord&logoColor=white)](https://discord.gg/5GyEyDJ8BX)
[![License: MIT](https://img.shields.io/badge/license-MIT-22c55e?style=for-the-badge)](LICENSE)

</div>

> [!WARNING]
> **Early version (v0.1.1).** The menus, movies and races run at an even 60 fps, but things are
> still being fixed. Report problems in [Issues](https://github.com/AmarilloNL/ssx3-recomp/issues)
> or on the [Discord](https://discord.gg/5GyEyDJ8BX).

> [!CAUTION]
> **You will need your own copy of SSX 3**, dumped from your own disc. This repository contains no
> EA code or content, and none will be provided.

From the makers of the [SSX (2012) PC port](https://github.com/AmarilloNL/ssx-recomp).

## Supported disc

| Release | Platform | Disc image checked |
| --- | --- | --- |
| SSX 3 (Europe) (En,Fr,De,Es) | original Xbox | `default.xbe` SHA-1 `1ad088aae763854a54a3f61dc53b13b972debdd1` |

## Installing

1. Download `ssx3-recomp.exe` from the [latest release](https://github.com/AmarilloNL/ssx3-recomp/releases/latest).
2. Run it, choose your SSX 3 disc image (`.iso`) and a folder to install to, then **Install**.
   The first time it installs the build tools it needs (Visual Studio Build Tools, LLVM, CMake,
   Ninja, Python; Windows asks for permission) and recompiles the game on your PC: 10 to 30
   minutes. Your disc's files are copied into that folder; nothing is downloaded from EA.
3. **Play SSX 3**, or use the `SSX 3` shortcut on your desktop. Running `ssx3-recomp.exe` again
   checks for updates.

It also works with [RecompLauncher](https://recomplauncher.com) (`recomplauncher.json`).

Your saves and settings stay in the install folder (`source\dist\SSX3\userdata` and `ssx3.toml`).

## Settings (F1)

Press **F1** (or **Back + Start** on a controller) in the game: up/down picks a setting,
left/right changes it, **B** or **Esc** closes the menu, **Y** quits the game. Every change is
saved to `ssx3.toml` next to `ssx3.exe`.

- **Display:** windowed / borderless / fullscreen, aspect ratio 4:3 or 16:9 widescreen, VSync,
  FPS counter
- **Graphics:** render resolution 1x to 4x, anti-aliasing (FXAA, SMAA, MSAA 2x / 4x),
  texture filtering
- **Audio:** volume
- **Controls:** vibration
- **Keyboard:** what each key does

SSX 3 runs its game at 60 steps a second, so the frame rate is 60: faster would make the whole
game run faster.

## Building from your disc (developers)

Needs Windows, Visual Studio 2022 Build Tools, LLVM (clang-cl), the Vulkan SDK, SDL3 (in
`tools/deps`), Python 3 and the [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) toolkit at
v0.18.0 in `tools/xboxrecomp` with `patches/xboxrecomp-v0.18.0-ssx3.patch` applied. Then:

```powershell
scripts\prepare.ps1 -Iso "<your SSX 3 disc image>.iso" -Out "<folder>"
```

copies the disc's files to `<folder>\game`, checks the release, recompiles it and puts
`ssx3.exe` next to them. Third-party notices are in [NOTICE](NOTICE).
