# AvsPrism

**AvsPrism** is a modern **C++23** rewrite of [AvsPmod](https://github.com/gispos/AvsPmod) built for **Windows 11** and [AviSynth+](https://github.com/AviSynth/AviSynthPlus).

It combines full native AviSynth+ plugin compatibility with a multithreaded zero-stutter video seeking engine, a Direct3D 11 10-bit/HDR10 planar GPU renderer with DirectCompute scopes, a DirectWrite Scintilla 5 code editor with live plugin autocomplete, native WASAPI audio sync, and embedded Lua scripting.

## Key Features & Architecture

- **100% AviSynth+ Plugin Compatibility**: Dynamically loads `AviSynth.dll` via the official AviSynth+ C API (`avisynth_c.h` / `avisynth_c_loader.h`, Interface v3–v14), supporting all C++ (v2.5–v14) and C (`init`/`init2` 64-bit) plugins, `Prefetch()` MT filter graphs, CUDA/VDubFilter plugins, `.avsi` autoloads, frame properties, and every AviSynth+ 3.7.6 pixel format (8/10/12/14/16-bit & 32-bit float).
- **Smooth Multithreaded Video Seeking**: Per-tab worker threads (`ISessionBackend`) with MSVC SEH crash containment, generation-stamped latest-wins seek coalescing, directional lookahead prefetching, and a bounded-memory LRU frame cache visualized directly on the timeline.
- **Native Windows 11 Direct3D 11 Renderer**: DXGI 1.6 Flip Model (`FLIP_DISCARD`) hosted in a native child `HWND` with 10-bit (`R10G10B10A2`) and Windows 11 HDR10/scRGB passthrough, HLSL planar colorimetry & HDR tone-mapping, split-wipe/diff comparison modes, and HLSL DirectCompute scopes (Histogram, Waveform, Vectorscope, GPU Autocrop).
- **Modern Editor & Live Plugin Autocomplete**: Scintilla 5 with Direct2D/DirectWrite rendering, live `$InternalFunctions$` / `$PluginFunctions$` introspection, dynamic `LoadPlugin`/`Import` discovery, OOP `clip.` prioritization, named parameter calltips, and inline error squiggles.
- **AvsPmod Workflow Parity**: Full round-trip support for AvsPmod `[<slider>]`, `[<separator>]`, and `[<tag>]` section toggles, interactive crop/trim overlays, named bookmarks, and synchronized multi-tab comparison.
- **Native WASAPI Audio & Lua Macros**: Event-driven Windows 11 `IAudioClient3` playback with hardware `IAudioClock` A/V sync, plus an embedded sandboxed Lua macro host and external CLI encoder runner (`ffmpeg`/`x264`/`x265`/`av1an`).

## Requirements (Windows 11 x64)

- **Windows 11** (x64)
- **Visual Studio 2022 / 2026** (MSVC with C++23 support)
- **CMake 3.28+** and **Ninja**
- **Qt 6.8+** (`Qt6Widgets`, `Qt6Svg`, `Qt6Test`)
- **AviSynth+ 3.7.x+** installed (`AviSynth.dll` on PATH or configured in Settings)

## Building & Packaging

```powershell
# Build & run full test suite (Qt 6 + DirectWrite Scintilla 5 + D3D11 + Lua 5.4 + AviSynth+ plugin compat)
.\scripts\build.ps1 -Preset win11-msvc-release

# Headless core/engine/render/scripting/plugin tests without Qt 6
.\scripts\build.ps1 -Preset win11-msvc-headless

# Create portable Windows 11 release package (bundles Qt 6 runtime via windeployqt)
.\scripts\deploy_windows.ps1 -Zip
```

## Key Shortcuts

| Shortcut | Action |
|---|---|
| `F5` | Reload & compile active AviSynth+ script |
| `Ctrl+Space` | Trigger live plugin / parameter / path / slider autocomplete |
| `Ctrl+F` / `Ctrl+H` | Inline Find / Replace (C++11 Regex) |
| `Ctrl+/` | Toggle line comment |
| `Ctrl+Shift+P` | Fuzzy Command Palette |
| `Space` / `Left` / `Right` | Play/Pause & frame stepping (when preview focused) |
| `Ctrl+B` / `F2` / `Shift+F2` | Toggle, Next, and Previous Bookmark |
| `Ctrl+Shift+S` / `Ctrl+Shift+C` | Save Frame Snapshot (PNG/BMP/TIFF/JPEG) / Copy Frame to Clipboard |

## Contributing & Git Policy

- Commits are strictly kept atomic and **≤ 600 changed lines (insertions + deletions)** per commit.
- Run `.\scripts\install_hooks.ps1` after cloning to enable the local pre-commit line-count guard.

## License

AvsPrism is licensed under the **GNU General Public License v3.0**. See [LICENSE](LICENSE) for details.
