# AvsPrism Roadmap & TODO

## Tabled — Phase 7: Out-of-Process Plugin Isolation (`ISessionBackend`)
*Status: Tabled for a later milestone prior to v1.0 release.*

- [ ] **`AvsPrismWorker.exe`**: Standalone headless worker process implementing `ISessionBackend` over a dedicated per-tab process boundary so crashing, leaking, or misbehaving third-party AviSynth+ plugins cannot destabilize the host UI process.
- [ ] **Win32 Named Pipe RPC + Shared Memory Frame Ring (`CreateFileMappingW`)**: Zero-serialization planar frame transport (`FrameBuffer` + `FrameProperties` + audio slabs) between `AvsPrismWorker.exe` and `AvsPrism.exe`.
- [ ] **Settings toggle & Crash Recovery UI**: Per-tab or global isolation toggle (In-Process Zero-Copy + SEH vs. Out-of-Process Worker) with automatic worker respawn on fatal crash.

## Future Polish Backlog
- [ ] Direct3D 11 interactive on-canvas drag handles for visual Crop & Split-Wipe overlay refinement.
- [ ] Custom keybinding editor & user preferences dialog (font family/size, cache memory budget, default colorimetry).
- [ ] Multi-file `.avsi` / `Import()` go-to-definition (`F12`) and hover documentation tooltips.
- [ ] Batch encoding queue in CLI Tool Runner with progress percentage parsing from FFmpeg stderr.
- [ ] Hardware-accelerated HDR10 / scRGB calibration test patterns and 3D LUT (`.cube`) preview support.
