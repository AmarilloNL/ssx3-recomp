<div align="center">

# 🏔️ SSX 3 — Native PC Port

**A static recompilation of SSX 3, aiming to run the original game natively on PC.**

[![Discord](https://img.shields.io/badge/Discord-join-5865f2?style=for-the-badge&logo=discord&logoColor=white)](https://discord.gg/5GyEyDJ8BX)
[![License: MIT](https://img.shields.io/badge/license-MIT-22c55e?style=for-the-badge)](LICENSE)

</div>

> [!WARNING]
> **Early development, no release yet.** It boots, the menus and races run at 60 fps, but there is
> no installer yet and things are still being fixed. Follow `#news` in the
> [Discord](https://discord.gg/5GyEyDJ8BX) for updates.

> [!CAUTION]
> **You will need your own copy of SSX 3**, dumped from your own disc. This repository contains no
> EA code or content, and none will be provided.

From the makers of the [SSX (2012) PC port](https://github.com/AmarilloNL/ssx-recomp).

## Supported disc

| Release | Platform | Disc image checked |
| --- | --- | --- |
| SSX 3 (Europe) (En,Fr,De,Es) | original Xbox | `default.xbe` SHA-1 `1ad088aae763854a54a3f61dc53b13b972debdd1` |

## Settings (F1)

Press **F1** (or **Back + Start** on a controller) in the game. Every change is saved to
`ssx3.toml` next to `ssx3.exe`.

- **Display:** windowed / borderless / fullscreen, aspect ratio 4:3 or 16:9 widescreen, VSync,
  FPS counter
- **Graphics:** render resolution 1x to 4x, anti-aliasing (FXAA, SMAA, MSAA 2x / 4x),
  texture filtering
- **Audio:** volume
- **Controls:** the keyboard layout

Saves are kept in `Documents\ssx3`.

## Building from your disc (developers)

Needs Windows, Visual Studio 2022 Build Tools, LLVM (clang-cl), the Vulkan SDK, SDL3 (in
`tools/deps`), Python 3 and the [xboxrecomp](https://github.com/sp00nznet/xboxrecomp) toolkit at
v0.18.0 in `tools/xboxrecomp` with `patches/xboxrecomp-v0.18.0-ssx3.patch` applied. Then:

```powershell
scripts\prepare.ps1 -Iso "<your SSX 3 disc image>.iso" -Out "<folder>"
```

copies the disc's files to `<folder>\game`, checks the release, recompiles it and puts
`ssx3.exe` next to them. Third-party notices are in [NOTICE](NOTICE).
