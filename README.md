<div align="center">
  <img src="docs/images/avsprism-logo.png" alt="AvsPrism Logo" width="112" height="112" />
  <h1>AvsPrism</h1>
  <p><strong>Modern C++23 AviSynth+ Script Studio for Windows 11</strong></p>
  <p>
    <a href="https://github.com/Giorgi-Apriashvili/AvsPrism/actions/workflows/build.yml">
      <img src="https://github.com/Giorgi-Apriashvili/AvsPrism/actions/workflows/build.yml/badge.svg" alt="Build & Release" />
    </a>
    <a href="https://github.com/Giorgi-Apriashvili/AvsPrism/releases/latest">
      <img src="https://img.shields.io/github/v/release/Giorgi-Apriashvili/AvsPrism?include_prereleases" alt="Latest Release" />
    </a>
    <a href="LICENSE">
      <img src="https://img.shields.io/badge/license-GPL--3.0-blue.svg" alt="License: GPL-3.0" />
    </a>
  </p>
</div>

**AvsPrism** is a modern **C++23** rewrite of [AvsPmod](https://github.com/gispos/AvsPmod) built from the ground up for **Windows 11** and [AviSynth+](https://github.com/AviSynth/AviSynthPlus).

It combines 100% native AviSynth+ plugin compatibility with a multithreaded zero-stutter seeking engine, a Direct3D 11 10-bit/HDR10 planar GPU renderer with DirectCompute scopes, a DirectWrite Scintilla 5 code editor with live plugin autocomplete, native WASAPI audio sync, embedded Lua 5.4 scripting, and a built-in SHA-256 verified auto-updater.

<div align="center">
  <img src="docs/images/avsprism-preview.png" alt="AvsPrism Workspace Preview" width="100%" />
</div>

## Installation (Windows 11 x64)

Download the latest release from [GitHub Releases](https://github.com/Giorgi-Apriashvili/AvsPrism/releases/latest):

- **Installer (Recommended)**: `AvsPrism-<version>-windows-x64-setup.exe` — per-user Windows 11 installer (no admin required) with optional `.avs` / `.avsi` file associations and silent in-place auto-updates.
- **Portable**: `AvsPrism-<version>-windows-x64.zip` — extract anywhere and run `AvsPrism.exe`; supports verified automatic archive updates.
- **Prerequisite**: [AviSynth+ 3.7.x+ (64-bit)](https://github.com/AviSynth/AviSynthPlus/releases) installed (or point to a custom `AviSynth.dll` in `Edit → Settings → Paths & Session`).

Every release publishes a `SHA256SUMS.txt` file verified automatically by AvsPrism's built-in updater via Windows CNG (`BCrypt`).

## Key Features & Architecture

- **100% AviSynth+ Plugin Compatibility**: Dynamically loads `AviSynth.dll` via the official AviSynth+ C API (`avisynth_c.h` / `avisynth_c_loader.h`, Interface v3–v14), supporting C++ (v2.5–v14) and C (`init`/`init2` 64-bit) plugins, `Prefetch()` MT filter graphs, `.avsi` autoloads, frame properties, and every AviSynth+ 3.7.6 pixel format (8/10/12/14/16-bit & 32-bit float).
- **Smooth Multithreaded Video Seeking**: Per-tab worker threads (`ISessionBackend`) with MSVC SEH crash containment, generation-stamped latest-wins seek coalescing, directional lookahead prefetching, live bottom activity progress bar (never freezes the UI during FFMS2/BestSource indexing), and a bounded-memory LRU frame cache visualized on the timeline.
- **Native Windows 11 Direct3D 11 Renderer**: DXGI 1.6 Flip Model (`FLIP_DISCARD`) in a native child `HWND` with dynamic SDR-on-HDR Rec.709 colorimetry and native HDR10 PQ/HLG passthrough, ITU-R BT.2390/Hable/Reinhard tone mapping, GPU Flip H/V, split-wipe/side-by-side/diff-heatmap comparison, and HLSL DirectCompute scopes (Histogram, Waveform, Parade, Vectorscope, GPU Autocrop).
- **Modern Editor & Live Plugin Autocomplete**: Scintilla 5 with Direct2D/DirectWrite rendering, live `$InternalFunctions$` / `$PluginFunctions$` introspection, dynamic `LoadPlugin`/`Import` discovery, OOP `clip.` prioritization, named parameter calltips, and inline error squiggles.
- **AvsPmod Workflow & Settings Parity**: Round-trip `[<slider>]`, `[<separator>]`, and `[<tag>]` user sliders, full video right-click menu, Quick Save PNG, shared timeline across tabs, configurable mouse-wheel mode, and comprehensive multi-tab Settings (`Ctrl+,`) with built-in GitHub Releases auto-updater.
- **Native WASAPI Audio & Lua Macros**: Event-driven Windows 11 `IAudioClient3` playback with hardware `IAudioClock` A/V sync, sandboxed Lua 5.4 macro host, and external CLI encoder runner (`ffmpeg`/`x264`/`x265`/`av1an`).

## Key Shortcuts

| Shortcut | Action |
|---|---|
| `F5` | Reload & compile active AviSynth+ script |
| `F6` | Switch keyboard focus between Editor and Video Preview |
| `Ctrl+Space` | Trigger live plugin / parameter / path / slider autocomplete |
| `Ctrl+Q` / `Ctrl+/` | Toggle line comment |
| `Ctrl+F` / `Ctrl+H` | Inline Find / Replace (C++11 Regex) |
| `Ctrl+Tab` / `Ctrl+PageDown` | Next tab (works from any focus) |
| `Ctrl+Shift+Tab` / `Ctrl+PageUp` | Previous tab (works from any focus) |
| `1`–`9` (Preview) / `Alt+1`–`Alt+9` | Switch directly to Tab 1–9 (bare digits in preview/timeline; `Alt+1..9` from any focus) |
| `Ctrl+N` / `Ctrl+W` | New tab / Close tab (works from any focus) |
| `Ctrl+,` | Open Program Settings & Auto-Updater |
| `Ctrl+Shift+P` | Fuzzy Command Palette |
| `Space` / `Left` / `Right` | Play/Pause & frame stepping (when preview focused; `Alt+Left`/`Right` from editor) |
| `Ctrl+B` / `F2` / `Shift+F2` | Toggle, Next, and Previous Bookmark |
| `Ctrl+Alt+S` / `Ctrl+Shift+C` | Save Frame Snapshot (PNG/TIFF/BMP/JPEG) / Copy Frame to Clipboard |

## Building & Packaging from Source

**Requirements**: Windows 11 x64, Visual Studio 2022/2026 (MSVC C++23), CMake 3.28+, Ninja, Qt 6.8+ (`Qt6Widgets`, `Qt6Svg`, `Qt6Test`), and optional Inno Setup 6 (`ISCC.exe`) for `.exe` installer generation.

```powershell
# Build & run full test suite (Qt 6 + Scintilla 5 + D3D11 + Lua 5.4 + live AviSynth+ plugin tests)
.\scripts\build.ps1 -Preset win11-msvc-release

# Headless core/engine/render/scripting/plugin tests without Qt 6
.\scripts\build.ps1 -Preset win11-msvc-headless

# Package portable ZIP, Inno Setup 6 installer, and SHA256SUMS.txt into dist/
.\scripts\package_release.ps1 -Preset win11-msvc-release
```

## Contributing & Git Policy

- Commits are kept atomic and **≤ 600 changed lines (insertions + deletions)** per commit.
- Run `.\scripts\install_hooks.ps1` after cloning to enable the local pre-commit line-count guard.

## License

AvsPrism is licensed under the **GNU General Public License v3.0**. See [LICENSE](LICENSE) for details.
