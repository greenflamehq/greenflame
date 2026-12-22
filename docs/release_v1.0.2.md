Greenflame v1.0.2 is a security, reliability, and performance maintenance release completing the remaining follow-up items from the full codebase review without changing CLI flags or the `greenflame.json` format.

### Security & Hardening

- **Clipboard RTF/HTML parsers & Unicode input**: Fixed signed integer overflow, numeric entity wraparound, embedded NUL, overlong UTF-8, and unpaired surrogate edge cases in RTF and HTML clipboard decoding; fixed `AltGr` character input on international keyboards, UTF-16 surrogate pair editing (such as emoji), and bounded text-edit undo history.
- **Core bounds, overflow, and clamp guards**: Fixed a potential stack buffer overflow in `Build_convex_hull`, added bounds checks in `ObfuscatePatchCache::Update`, widened pixel stride validation to 64-bit across raster/bitmap helpers, enforced exact packed 32bpp stride in BMP encoding, eliminated infinite loops and invalid `std::clamp` ranges in toolbar placement, live overlay paint, and selection wheel normalization, and clamped DirectWrite selection/spell-error ranges and hit-test metric counts.
- **Process relaunch, atomic persistence, and Win32/CLI hardening**: Passed the running executable path explicitly as `lpApplicationName` during console-detach relaunch, made `greenflame.json` writes atomic via sibling temp files and `MoveFileExW`, switched `std::filesystem::exists` calls to non-throwing overloads, held reserved output image handles exclusively across write/cleanup while removing the `MAX_PATH` direct fallback, hardened `GREENFLAME_LOG` against reparse points, plaintext spell-check logging, and crash-handler deadlocks, validated `SHGetFolderPathW` results, sanitized terminal control/ANSI escape sequences from `--window` error listings, rejected UNC/device paths in `--annotate`, and removed `MAX_PATH` extension truncation in Save As dialogs.
- **CI/CD supply chain**: Pinned GitHub Actions to commit SHAs, pinned the NSIS installer version, declared least-privilege workflow permissions, and updated the release workflow to build and test from the immutable tagged commit before pushing the version bump.

### Overlay Correctness

- **Edit cancellation and undo consistency**: Pressing Escape now cleanly cancels active move, resize, and endpoint-handle edits without deselecting, restores hidden original text immediately on text re-edit cancel, and clears undo history alongside selection clear so `Ctrl+Z` cannot resurrect deleted annotations onto an empty selection.
- **Arrow hit-testing, modal dialogs, and GDI/clipboard cleanup**: Fixed zero-length arrows capturing distant clicks or stretching bounds to `(0, 0)`, ensured overlay help and obfuscate warning dialogs reset cleanly across abrupt session closes (`Alt+F4` / `WM_DISPLAYCHANGE`), validated GDI `SelectObject`/`StretchBlt` results in thumbnail scaling, and wrapped clipboard/GDI handles in RAII guards.

### Performance

- **Debounced tool-size saves & watcher suppression**: Coalesced mouse-wheel tool-size writes to `greenflame.json` with a 500 ms debounce (flushed on overlay close), suppressed self-triggered config directory-watcher reloads, and avoided tearing down COM spell checkers when spell-check settings did not change.
- **Single-decode `--input` & zero-extra-copy export**: Decoded CLI `--input` images once directly into a DIB section reused from probe through save, wrote `GetDIBits` directly into the locked clipboard `HGLOBAL`, and streamed BMP headers and pixels directly to disk without a second full-image buffer copy.
- **Overlay hover, timers, tray deferral, and Direct2D paint**: Limited edit-target hover checks to selected annotations with AABB culling on freehand, line, and arrow hit tests, cached standard cursor handles, paused marquee and caret blink timers when the session is locked, the display is off, or modal dialogs are open, replaced tray overflow busy-spin `PostMessage` retries with a 50 ms timer, cached committed round-tip freehand `ID2D1PathGeometry` and 32-slot LRU text-box layouts, and batched toolbar drawing by antialias mode.

**Full Changelog**: https://github.com/greenflamehq/greenflame/compare/v1.0.1...v1.0.2
