# AvsPrism Roadmap & TODO

## Completed — Phase 7: Out-of-Process Plugin Isolation (`ISessionBackend`)
*Status: Implemented & verified with automated fatal-crash containment tests.*

- [x] **`AvsPrismWorker.exe`**: Standalone per-tab worker process implementing `ISessionBackend` over a dedicated process boundary (protected by a Win32 Job Object) so crashing, leaking, or misbehaving third-party AviSynth+ plugins cannot destabilize the host UI process.
- [x] **Win32 Named Pipe RPC + Shared Memory Frame Ring (`CreateFileMappingW`)**: Zero-serialization planar frame, frame-property, and PCM audio transport between `AvsPrismWorker.exe` and `AvsPrism.exe` with dynamic epoch growth.
- [x] **Settings toggle & Crash Recovery UI**: Global default in **Settings → Paths & Session**, live per-tab isolation toggle in **Tools** and the video context menu, automatic worker respawn on fatal crash, and interactive recovery banner.

## Future Polish Backlog
- [ ] Direct3D 11 interactive on-canvas drag handles for visual Crop & Split-Wipe overlay refinement.
- [ ] Custom keybinding editor.
- [ ] Multi-file `.avsi` / `Import()` go-to-definition (`F12`) and hover documentation tooltips.
- [ ] Batch encoding queue in CLI Tool Runner with progress percentage parsing from FFmpeg stderr.
- [ ] Hardware-accelerated HDR10 / scRGB calibration test patterns and 3D LUT (`.cube`) preview support.
