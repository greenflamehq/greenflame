Greenflame v1.0.0 is the first stable release. Since v1.0.0-rc9 it moves the capture overlay to one window per monitor, makes drawing, editing and dragging much faster, makes Save, Copy and Pin fail loudly instead of silently, and matches the app's colors and toolbar icons to the website.

### Added

- **One overlay window per monitor**: The capture overlay now opens one borderless window on each monitor instead of one spanning the whole desktop, which keeps drawing smooth on desks with several monitors or GPUs. Set `ui.overlay_window_per_monitor` to `false` to go back to a single window. If the per-monitor windows cannot be set up, Greenflame falls back to one window.

### Changed

- **Colors**: The selection border, crosshair, tooltips, overlay buttons, selection wheel, help and warning panels, and toasts use the getgreenflame.com palette. Icon strokes are a softer ink. The dim, resize handles, marquee, magnifier, annotation and highlighter colors, and the warning and error colors, are unchanged.
- **Toolbar icons**: The 14 toolbar icons are redrawn in the website's Bauhaus style and stay crisp at 100%, 150% and 200% scaling.
- **Product icon**: The flame uses the brand green (`#77ca00`) across the app, installer, and README.
- **Bug reports**: GitHub now offers a bug report template.

### Fixed

- **Save, Copy and Pin failures**: If an annotation cannot be drawn (for example when memory runs out), Save, Copy and Pin now fail instead of silently leaving it out. This includes an obfuscate that would otherwise have been saved unblurred.
- **Failure messages**: The overlay shows a warning when Copy or a Save shortcut fails, instead of closing silently. The tray copy hotkeys (window, monitor, desktop, last window, last region) show a warning balloon when the clipboard copy fails, even with balloons off. When a save works but its file path cannot be copied, a warning balloon says so. "Last region" no longer shows the wrong "No previously captured region." message on a copy failure.
- **Safer saves**: Every save (overlay, pinned image and command line) writes to a temporary file and moves it into place only once the whole image is encoded, so a failed save no longer leaves an empty or partial file or destroys the file it overwrites. An overwritten file takes the folder's default permissions and attributes.
- **Obfuscate after undo and redo**: Undo and redo rebuild obfuscates from the current source, so they no longer bring back an earlier capture (for example showing the cursor again after Ctrl+K).
- **Capture cancelled safely**: When the display layout changes, a window moves, mouse input is taken away mid-press, the graphics device is lost, or frames stall repeatedly, the overlay cancels the capture and shows a "Capture cancelled" balloon. Failing to open the overlay also shows a balloon.
- **Tray icon after Explorer restarts**: Greenflame re-adds its tray icon when Explorer restarts, so it can still be exited from the tray and no longer blocks newer builds.
- **Overlay animations**: The selected-annotation marquee, the text caret blink and the tool-size label stay on time while the mouse moves. Undo and redo that restore a selection restart the marquee.
- **Toolbar clicks**: A toolbar button fires only when released on the button that was pressed, and a fast second click on a toolbar button is no longer lost.
- **Highlighter over a lifted window**: A highlighter over a Ctrl-click window capture now tints the window rather than whatever covered it on screen.
- **Highlighter strokes**: The highlighter reads every mouse position, starts at the press point and ends at the release point, like the brush, and a one-point highlighter multiplies instead of drawing a flat color.
- **Brush strokes**: Brush strokes smooth from every mouse position, with a flat frame cost, and changes are blocked mid-gesture.

### Performance

- **Highlighter**: Drawing, straightening, editing, undo and redo with long highlighter strokes are much faster, and Line and Arrow drafts no longer redraw the whole frame.
- **Dragging a selection**: Dragging, resizing and moving a selection no longer redraws the whole desktop each frame.
- **Editing annotations**: Moving or resizing an annotation redraws only what changed, and selection changes no longer rebuild annotations.
- **Rectangles, ellipses and obfuscates**: Drawing them now costs about the same as drawing a line.
- **Obfuscates**: Moving and resizing obfuscates, and releasing, deleting, re-editing or undoing an edit, is much faster, because only the obfuscates the change can reach are rebuilt.
- **Idle mouse**: Moving the mouse without changing anything no longer repaints the overlay.

### Internal

- Overlay coordinates now come from the stored desktop origin, a render bench and more automated tests cover the new drawing paths, nightly clang-tidy findings were fixed, CI clang presets use the VS-bundled clang-cl, `cmake-scripts` is pinned so clean configures work, and the manual test plan gained a step confirming the build under test is the one running.

**Full Changelog**: https://github.com/greenflamehq/greenflame/compare/v1.0.0-rc9...v1.0.0
