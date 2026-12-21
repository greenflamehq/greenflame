Greenflame v1.0.1 is a security and performance maintenance release following a full codebase review. It hardens the installer, configuration and annotation parsing, and memory and clipboard handling, and resolves major overlay, rendering, and background-loop performance bottlenecks.

### Security & Reliability

- **JSON parser replacement**: Replaced the unmaintained `easyjson` library with pinned `yyjson 0.13.0` for configuration and CLI annotation parsing, adding strict size and nesting limits and rejecting unsafe filename patterns and path traversal.
- **Installer and DLL search hardening**: Launching greenflame from the installer finish page now de-elevates via Explorer instead of running elevated after an admin install, `PATH` updates preserve `REG_EXPAND_SZ`, and DLL loading is locked to `System32` (`/DEPENDENTLOADFLAG:0x800` and `SetDefaultDllDirectories`).
- **Memory, image, and clipboard bounds**: Added safe size caps, allocation failure guards, and RAII cleanup across `--input` image decoding, configuration and annotation file reads, text rasterization, pinned-image zoom, `--padding`, and clipboard reads (preventing leaked system-wide clipboard locks on out-of-memory failures).
- **Registry and text-encoding safety**: Hardened Windows registry reads with strict type and NUL-termination checks and fixed UTF-8/UTF-16 conversion bounds handling.

### Performance

- **Config watcher**: Fixed a 100% CPU busy-spin in the tray message loop when the configuration directory watcher fails or the folder is removed.
- **Ctrl-hover window capture**: Moved Ctrl-hover WGC window capture off the UI thread onto a debounced, cancellable worker reusing a D3D11 device cache with window-close handling, eliminating multi-second UI freezes and freeing uncommitted lifted captures when Ctrl is released.
- **Annotation editing and undo**: Shared immutable raster buffers to eliminate multi-megabyte deep copies during drag and resize, batched multi-annotation moves, capped undo history, eliminated per-pixel bubble drag re-rasterization, and replaced synchronous cursor-preview repaints and offscreen clip layers with coalesced repaints and axis-aligned clips.
- **Multi-monitor and Direct2D rendering**: Added per-monitor dirty target tracking so untouched monitors no longer throttle higher-refresh displays, cached marquee, magnifier, selection wheel, help overlay, draft text, and spell-check work, enabled frozen-frame fast paths for lifted windows, and reduced full-desktop GPU copies and clears.
- **Startup, snap edges, blur, export, and pins**: Cached decoded toolbar glyphs per process, eliminated unnecessary display-capture duplication and upfront VRAM scratch allocations, deferred spell-checker initialization until text editing begins, cached linear-time `EnumWindows` snap-edge queries per overlay session, switched obfuscate blur to row-major sliding windows, sped up `${num}` numbering and large text pastes, and cached pinned-image surfaces across focus and opacity changes.

**Full Changelog**: https://github.com/greenflamehq/greenflame/compare/v1.0.0...v1.0.1
