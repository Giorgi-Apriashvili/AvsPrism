## Highlights

- **Reliable Process Exit & Memory Release**: Fixed floating tool windows (**Crop Editor**, **Resize Calculator**, **Audio Trim Helper**) and COM STA / isolated-worker shutdown paths that could keep `AvsPrism.exe` alive in the background holding `1+ GB` of cached frame memory after closing the main window.
- **Multi-Window & Upgrade Settings Persistence**: Closing secondary windows or toggling toolbar states now patches only modified fields onto the latest on-disk `settings.ini`, clicking **OK** in **Settings → Edit Extension-Based Templates…** saves immediately, in-app updates flush all pending settings and open tabs before launching the installer, and unknown future INI sections/keys are preserved across version changes.

---

For the complete list of commits and details, see the [full changelog (v0.3.0 → v0.3.1)](https://github.com/Giorgi-Apriashvili/AvsPrism/compare/v0.3.0...v0.3.1).
