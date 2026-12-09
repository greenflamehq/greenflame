Greenflame v1.0.0 is the first stable release. Since v1.0.0-rc9 it moves the capture overlay to one window per monitor, makes drawing, editing and dragging much faster, makes Save, Copy and Pin fail loudly instead of silently, and matches the app's colors and toolbar icons to the website.

### Added

- **One overlay window per monitor**: The capture overlay now opens one borderless window on each monitor instead of one spanning the whole desktop, which keeps drawing smooth on desks with several monitors or GPUs. Set `ui.overlay_window_per_monitor` to `false` to go back to a single window. If the per-monitor windows cannot be set up, Greenflame falls back to one window.

### Changed

- **Colors**: The selection border, crosshair, tooltips, overlay buttons, selection wheel, help and warning panels, and toasts use the getgreenflame.com palette. Icon strokes are a softer ink. The dim, resize handles, marquee, magnifier, annotation and highlighter colors, and the warning and error colors, are unchanged.
- **Toolbar icons**: The 14 toolbar icons are redrawn in the website's Bauhaus style.
- **Product icon**: The flame uses the brand green (`#77ca00`) across the app, installer, and README.
- **Bug reports**: GitHub now offers a bug report template.
- **No changes mid-gesture**: While you are drawing, dragging an annotation, moving or resizing the selection, or Ctrl-dragging a marquee, nothing else can change. Size, color, opacity, smoothing, font, tool hotkeys and toolbar tool clicks, undo and redo (Ctrl+Z does nothing mid-drag), Save, Copy and Pin shortcuts, Ctrl+K, Ctrl+H, Delete, Tab and right-click are ignored until you release. Shift, Ctrl, Alt and Escape still work. While typing in a text annotation, style changes are ignored too.
- **Obfuscates past the edge**: Like any annotation, an obfuscate can be moved or resized past the screen edge or outside a window capture. It pixelates whatever lies under it, including the desktop around a window selection; the part off the desktop draws nothing.

### Fixed

- **Save, Copy and Pin failures**: If an annotation cannot be drawn (for example when memory runs out), Save, Copy and Pin now fail instead of silently leaving it out. This includes an obfuscate that would otherwise have been saved unblurred.
- **Failure messages**: The overlay shows a warning when Copy or a Save shortcut fails, instead of closing silently. The tray copy hotkeys (window, monitor, desktop, last window, last region) show a warning balloon when the clipboard copy fails, even with balloons off. When a save works but its file path cannot be copied, a warning balloon says so. "Last region" no longer shows the wrong "No previously captured region." message on a copy failure.
- **Safer saves**: Saves (overlay, pinned image and command line) write to a temporary file and moves it into place only once the whole image is encoded, so a failed save no longer leaves an empty or partial file or destroys the file it overwrites. An overwritten file takes the folder's default permissions and attributes. When the folder path is too long for a temporary file, the image is written directly.
- **Obfuscates and the capture source**: Undo, redo, Ctrl+K, and switching between a window and a region rebuild existing obfuscates from the current capture, so the screen and Save agree and an earlier capture does not come back (for example showing the cursor again after Ctrl+K).
- **Capture cancelled safely**: When the display layout changes, an overlay window moves, mouse input is taken away mid-press, the graphics device is lost, frames stall repeatedly, or an obfuscate cannot be built or drawn, the overlay cancels the capture and shows a "Capture cancelled" balloon. Failing to open the overlay also shows a balloon.
- **Tray icon after Explorer restarts**: Greenflame re-adds its tray icon when Explorer restarts, so it can still be exited from the tray and no longer keeps a newly installed version from starting.
- **Overlay animations**: The selected-annotation marquee, the text caret blink and the tool-size label stay on time while the mouse moves. Undo and redo that restore a selection restart the marquee.
- **Toolbar clicks**: A toolbar button fires only when released on the button that was pressed, and a fast second click on a toolbar button is no longer lost. With a tool armed, a fast second click starts a new stroke or shape instead of being lost as a double-click.
- **Highlighter over a lifted window**: A highlighter over a Ctrl-click window capture now tints the window rather than whatever covered it on screen.
- **Highlighter strokes**: The highlighter reads every mouse position, starts at the press point and ends at the release point, like the brush, and a one-point highlighter multiplies instead of drawing a flat color.
- **Brush strokes**: Brush strokes smooth from every mouse position, with a flat frame cost, and changes are blocked mid-gesture.

### Performance

- **Highlighter**: Drawing, straightening, editing, undo and redo with long highlighter strokes are much faster, and Line and Arrow drafts no longer redraw the whole frame.
- **Dragging a selection**: Dragging, resizing and moving a selection no longer redraws the whole desktop each frame.
- **Editing annotations**: Moving or resizing an annotation redraws only what changed, and selection changes no longer rebuild annotations.
- **Rectangles, ellipses and obfuscates**: Drawing them now costs about the same as drawing a line.
- **Obfuscates**: Moving or resizing an obfuscate, or moving annotations under one, is much faster, and releasing, deleting, re-editing text or undoing rebuilds only the obfuscates the change can reach.
- **Idle mouse**: Moving the mouse without changing anything no longer repaints the overlay.

**Full Changelog**: https://github.com/greenflamehq/greenflame/compare/v1.0.0-rc9...v1.0.0
