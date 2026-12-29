---
title: Human Test Plan
summary: Manual validation plan for Win32, rendering, DPI, tray, and other end-to-end behaviors that automated tests cannot cover reliably.
audience:
  - contributors
  - qa
status: reference
owners:
  - core-team
last_updated: 2026-12-04
tags:
  - testing
  - manual
  - windows
  - dpi
---

# Human Test Plan

This plan covers behaviors that require real Windows UI, monitor, clipboard, filesystem,
registry, or shell integration. It is intentionally focused on manual-only coverage.

These areas are already covered by automated tests and should not be re-expanded here
unless a real end-to-end bug escapes into the Win32 shell:

- geometry and rect math
- DPI conversion math and monitor rules
- selection-handle calculations and snap logic policy
- annotation controller behavior and undo-stack rules
- output-path resolution and filename-pattern logic
- CLI parsing and most validation logic
- config normalization and string utility behavior

## How to use this plan

- Run the required build/test gates first: [build.md](build.md) and [testing.md](testing.md).
- Record failures by case ID only, for example `GF-MAN-OUT-003`.
- For routine changes, run all `P0` cases plus the `P1` cases in touched areas.
- For release validation, run every applicable case.

## Priority Levels

- `P0`: always run
- `P1`: standard functional coverage
- `P2`: edge case, environment-specific, or expensive

## Test Environments

| Label | Setup |
| --- | --- |
| `ENV-A` | Single monitor at 100% scale on Windows 11. |
| `ENV-B` | At least two monitors with mixed DPI, for example 100% + 150%, with one monitor placed left of or above the primary so the virtual desktop includes negative coordinates. |
| `ENV-C` | Disposable login session, VM snapshot, or other safe environment for startup-at-login and hotkey-conflict checks. |

## Common Setup

- Confirm the build under test is the one running. In tray mode Greenflame is single-instance: a
  second copy exits silently with code `0` (see `GF-MAN-SMOKE-002`), so a tester can run this
  whole plan against an older installed copy. Exit any running Greenflame, start the build under
  test, then run `Get-Process greenflame | Select-Object Id, Path, StartTime`. `Path` must be the
  build under test (`<repo>\build\<preset>\greenflame.exe`), not an installed copy under
  `%LocalAppData%\Programs\greenflame` or `%ProgramFiles%\greenflame`. Start it by that full path
  every time, in relaunch steps and CLI cases too: the Start menu shortcut and a bare
  `greenflame.exe` on `PATH` run the installed copy, and CLI runs skip the single-instance check.
  Installer cases (`GF-MAN-INSTALL-*`) are the exception: they run the installed copy. Afterwards,
  exit it and repeat this check.
- Use a scratch output folder, for example `C:\Temp\greenflame-manual`.
- Keep Paint or another simple image editor open to verify clipboard image output.
- Keep File Explorer open to verify saved files and file-drop clipboard behavior.
- Use one visible Notepad window for single-window capture tests.
- Use two visible Notepad windows at once for ambiguous `--window` CLI tests.
- Start from a known config file at `%USERPROFILE%\.config\greenflame\greenflame.json`.

## Installer

### GF-MAN-INSTALL-001 - User-Only Installer Flow

- Priority: `P0`
- Run on: `ENV-C`
- Steps:
  1. Build or download `greenflame-<version>-win-x64.exe`.
  2. Run the installer.
  3. Accept the license.
  4. Choose `Install only for me`.
  5. Confirm the default install path is `%LocalAppData%\Programs\greenflame`.
  6. Enable `Start greenflame on startup`.
  7. Confirm `Add greenflame to PATH for command-line use` is enabled and the page explains that already-open terminals must be reopened.
  8. Leave `Start greenflame now` enabled on the finish page.
  9. Finish installation.
- Expected:
  - The installer file name includes the full product version.
  - Installer UI uses `greenflame` except where sentence-initial `Greenflame` is required.
  - `greenflame.exe` and `uninstall.exe` are installed under `%LocalAppData%\Programs\greenflame`.
  - The current-user Start menu contains greenflame shortcuts.
  - `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\Greenflame` contains the quoted installed executable path.
  - `HKCU\Environment\Path` includes `%LocalAppData%\Programs\greenflame`.
  - A new terminal can run `greenflame --version`.
  - greenflame starts after the installer closes.

### GF-MAN-INSTALL-002 - All-Users Installer Flow

- Priority: `P1`
- Run on: `ENV-C` with administrator approval available.
- Steps:
  1. Run `greenflame-<version>-win-x64.exe`.
  2. Accept the license.
  3. Choose `Install for all users`.
  4. Confirm the default install path is `%ProgramFiles%\greenflame`.
  5. Leave `Start greenflame on startup` disabled.
  6. Leave `Add greenflame to PATH for command-line use` enabled.
  7. Finish installation without starting greenflame now.
- Expected:
  - `greenflame.exe` and `uninstall.exe` are installed under `%ProgramFiles%\greenflame`.
  - The all-users Start menu contains greenflame shortcuts.
  - No `Greenflame` startup value is created in `HKCU` or `HKLM`.
  - `HKLM\SYSTEM\CurrentControlSet\Control\Session Manager\Environment\Path` includes `%ProgramFiles%\greenflame`.
  - Apps & features lists greenflame and points uninstall to the installed `uninstall.exe`.

### GF-MAN-INSTALL-003 - Uninstaller Startup And PATH Cleanup

- Priority: `P0`
- Run on: `ENV-C`
- Steps:
  1. Install greenflame with `Add greenflame to PATH for command-line use` enabled.
  2. Create or confirm `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\Greenflame`.
  3. If running elevated, also create `HKLM\Software\Microsoft\Windows\CurrentVersion\Run\Greenflame`.
  4. Launch greenflame and leave it running.
  5. Confirm the uninstall registry key records `PathAddedByInstaller=1` and `PathEntry=<install path>`.
  6. Run the installed uninstaller.
  7. Inspect the startup and PATH registry locations after uninstall completes.
- Expected:
  - The running greenflame process exits during uninstall.
  - Installed greenflame files are removed.
  - Start menu shortcuts are removed.
  - The `Greenflame` startup value is removed from `HKCU`.
  - The `Greenflame` startup value is removed from `HKLM` when permissions allow it.
  - The installer-owned greenflame PATH entry is removed from the matching user or machine PATH.
  - PATH entries not recorded as installer-owned are left unchanged.

### GF-MAN-INSTALL-004 - Upgrade While Running

- Priority: `P0`
- Run on: `ENV-C`, for both user-only and all-users installations.
- Steps:
  1. Install greenflame and leave the installed executable running in the tray.
  2. Run a newer installer and select the same scope and install directory.
  3. Finish installation with `Start greenflame now` enabled.
  4. Repeat with no greenflame process running, then with an active capture overlay.
  5. In the disposable session, suspend greenflame and repeat to exercise forced shutdown.
- Expected:
  - The running instance exits before the executable is replaced.
  - No file-in-use or error-opening-file popup appears.
  - The finish option starts the newly installed version.
  - Installation also succeeds when greenflame is already stopped.
  - An unresponsive instance is terminated after the shutdown timeout. If permissions
    prevent shutdown, setup stops with a clear message before replacing the executable.

## Smoke And Tray

### GF-MAN-SMOKE-001 - Launch To Tray

- Priority: `P0`
- Run on: `ENV-A`
- Steps:
  1. Launch `greenflame.exe`.
  2. Open the hidden-icons tray area if needed.
- Expected:
  - Exactly one Greenflame tray icon appears.
  - No main window is left open on the desktop.
  - The process stays resident and idle.

### GF-MAN-SMOKE-002 - Single-Instance Tray Startup

- Priority: `P0`
- Run on: `ENV-A`
- Steps:
  1. Launch `greenflame.exe`.
  2. Launch `greenflame.exe` again from a terminal.
- Expected:
  - A second tray icon is not created.
  - The second process exits quickly with exit code `0`.
  - The original tray instance remains responsive.

### GF-MAN-TRAY-001 - Tray Click Paths And Menu Contents

- Priority: `P0`
- Run on: `ENV-A`
- Steps:
  1. Left-click the tray icon.
  2. Cancel the overlay.
  3. Right-click the tray icon.
  4. Dismiss the menu without choosing an action.
- Expected:
  - Left-click starts interactive capture.
  - The right-click menu includes region, monitor, window, desktop, last-region, last-window, `Include captured cursor`, start-with-Windows, `Open config file...`, About, and Exit actions.
  - Dismissing the menu does not trigger a capture.

### GF-MAN-TRAY-002 - Tray Current-Window Capture Does Not Capture Tray UI

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Bring a Notepad window to the foreground.
  2. Right-click the tray icon.
  3. Choose `Capture current window`.
  4. Paste into Paint.
- Expected:
  - The pasted image shows the target window.
  - The tray menu or notification overflow UI is not captured.
  - A success toast appears if `show_balloons=true`.

### GF-MAN-TRAY-003 - About Dialog Placement And Close Paths

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Move the cursor to the monitor where the dialog should appear.
  2. Right-click the tray icon and choose `About Greenflame...`.
  3. Close it once with `OK` and once with `Esc`.
- Expected:
  - The dialog opens on the monitor containing the cursor.
  - The dialog shows the app icon.
  - Both close paths work cleanly.

### GF-MAN-TRAY-004 - Start With Windows Toggle

- Priority: `P2`
- Run on: `ENV-C`
- Steps:
  1. Enable `Start with Windows` from the tray menu.
  2. Verify `HKCU\Software\Microsoft\Windows\CurrentVersion\Run\Greenflame` exists.
  3. Exit and relaunch Greenflame.
  4. Disable `Start with Windows` and verify the value is removed.
  5. For a release pass, sign out and back in with the option enabled.
- Expected:
  - The registry value contains a quoted executable path.
  - The menu checkmark matches the registry state.
  - On sign-in, Greenflame starts once and only once.

### GF-MAN-TRAY-005 - Exit From Tray

- Priority: `P0`
- Run on: `ENV-A`
- Steps:
  1. Right-click the tray icon.
  2. Choose `Exit`.
- Expected:
  - The tray icon disappears.
  - The process exits.
  - No overlay window or toast is left behind.

### GF-MAN-TRAY-006 - Open Config File From Tray

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Exit Greenflame.
  2. Delete `%USERPROFILE%\.config\greenflame\greenflame.json` if it exists.
  3. Launch `greenflame.exe`.
  4. Right-click the tray icon and choose `Open config file...`.
  5. Close the opened editor or shell surface.
  6. Repeat once with the config file already present.
- Expected:
  - Choosing `Open config file...` creates the config file first when it does not yet exist.
  - The opened target is `%USERPROFILE%\.config\greenflame\greenflame.json`.
  - The tray instance stays resident and responsive after the file is opened.
  - Repeating the action with an existing file opens the same file without showing a warning dialog.

### GF-MAN-TRAY-007 - Tray Icon Returns After Explorer Restarts

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Start the build under test by its full path and confirm one tray icon.
  2. Restart Explorer (Task Manager, `Windows Explorer`, `Restart`).
  3. Left-click the tray icon, then cancel the capture.
  4. Right-click the tray icon and choose `Exit`.
  5. Repeat steps 1-4 with the build started as administrator (the installer's finish-page launch does this).
  6. Start the build under test again by its full path, not elevated, and run `Get-Process greenflame | Select-Object Id, Path`. From a normal (non-elevated) terminal, run `taskkill /PID <Id>` without `/F`.
- Expected:
  - After the restart, exactly one Greenflame tray icon reappears, elevated or not.
  - Left-click starts capture and right-click shows the menu.
  - `Exit` removes the icon and ends the process.
  - The `taskkill` in step 6 behaves like `Exit`: the process ends and the icon is gone.

## Global Hotkeys

### GF-MAN-HK-001 - Print Screen Starts Interactive Capture

- Priority: `P0`
- Run on: `ENV-A`
- Steps:
  1. Press `Prt Scrn`.
  2. Cancel the overlay with `Esc`.
- Expected:
  - The full-screen capture overlay opens immediately.
  - Cancel returns to the idle tray state.

### GF-MAN-HK-002 - One-Shot Clipboard Hotkeys

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Bring a known window to the foreground and press `Ctrl + Prt Scrn`.
  2. Paste into Paint.
  3. Press `Shift + Prt Scrn` and paste again.
  4. Press `Ctrl + Shift + Prt Scrn` and paste again.
- Expected:
  - `Ctrl + Prt Scrn` copies the current foreground window.
  - `Shift + Prt Scrn` copies the current monitor.
  - `Ctrl + Shift + Prt Scrn` copies the full virtual desktop.
  - Each action works without showing the interactive overlay.
  - Each action honors the persisted `capture.include_cursor` setting.

### GF-MAN-HK-003 - Last Region Recapture

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Press `Alt + Prt Scrn` before any prior capture exists.
  2. Perform an interactive region capture and copy or save it.
  3. Change the pixels inside that same on-screen area.
  4. Press `Alt + Prt Scrn` again and paste the result into Paint.
- Expected:
  - Step 1 shows a warning toast that no previous region exists.
  - The recapture uses the same screen coordinates as the previous region.
  - The recapture contains the latest pixels from those coordinates.

### GF-MAN-HK-004 - Last Window Recapture

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Press `Ctrl + Alt + Prt Scrn` before any previous window capture exists.
  2. Capture the current window once.
  3. Move that window to a new position and press `Ctrl + Alt + Prt Scrn`.
  4. Minimize or close the same window and press `Ctrl + Alt + Prt Scrn` again.
- Expected:
  - Step 1 shows a warning toast that no previous window exists.
  - After a successful window capture, the recapture follows the window to its new location.
  - When the window is minimized or closed, a warning toast is shown instead of a bad capture.

### GF-MAN-HK-005 - Hotkey Registration Conflict Handling

- Priority: `P2`
- Run on: `ENV-C`
- Steps:
  1. Reserve `Prt Scrn` in another application if possible.
  2. Launch Greenflame.
  3. If available, also create a conflict for one modified `Prt Scrn` shortcut.
- Expected:
  - Greenflame shows a warning dialog when registration fails.
  - The modified-hotkey warning lists each conflicted modified `Prt Scrn`
    shortcut explicitly.
  - `%TEMP%\greenflame-debug.log` records one `hotkey` entry per failed
    registration with the Windows error code/message.
  - The warning does not identify the owning process because Windows does not
    expose that information for failed `RegisterHotKey` calls.
  - Tray-menu capture actions still work.
  - Conflicted hotkeys fail gracefully without breaking unrelated actions.

## Selection And Overlay UI

### GF-MAN-SEL-001 - Basic Region Selection

- Priority: `P0`
- Run on: `ENV-A`
- Steps:
  1. Start interactive capture.
  2. Drag out a region.
- Expected:
  - The desktop is dimmed outside the selection.
  - The pre-selection magnifier stays visible for the full region-drag gesture and
    disappears only after mouse-up commits the drag.
  - During region drag, coordinate tooltip and fullscreen crosshair are hidden; only
    magnifier remains.
  - During snapped region drag, magnifier follows committed drag corner/edge position
    rather than unsnapped mouse position.
  - A border and resize handles appear.
  - After the drag is committed, the stable selection border sits just outside the
    clipped screenshot region instead of being tucked under the dim edge.
  - The selection border is visually stable with no marching-ants or marquee-style motion.
  - Selection-size labels appear if enabled in config.

### GF-MAN-SEL-002 - Resize And Move Selection

- Priority: `P0`
- Run on: `ENV-A`
- Steps:
  1. Create a region.
  2. Drag a corner handle.
  3. Drag a side handle.
  4. With no annotation tool active, drag inside the selection.
  5. Drag or resize the selection against each virtual-desktop edge.
- Expected:
  - Corner and side drags resize in the expected directions.
  - Dragging inside the selection moves the selection.
  - The selection stops at the virtual-desktop boundary and never extends beyond it.
  - The solid selection border remains visibly above the dim outside the clipped
    screenshot region while moving or resizing.
  - When pressed against a desktop edge, the visible screenshot pixels remain a 1:1 crop with no stretching or smearing.
  - Resize drags show the centered in-selection size label when that label is enabled.
  - Move drags do not show the centered in-selection size label.
  - Cursor shapes match the hovered handle direction.

### GF-MAN-SEL-003 - Quick-Select Gestures

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Start interactive capture with no selection yet.
  2. Hold `Ctrl` over a window before clicking, then `Ctrl`-click it.
  3. Start again, hold `Shift` over a monitor before clicking, then `Shift`-click it.
  4. Start again, hold `Ctrl + Shift` before clicking, then click anywhere.
- Expected:
  - While the modifier is held before click, the pending window, monitor, or desktop target is shown as a clear undimmed preview region inside the gray overlay.
  - For `Ctrl` window quick-select, the previewed window is visually lifted above overlapping windows instead of showing only the original visible desktop crop.
  - `Ctrl`-click selects the window under the cursor.
  - `Shift`-click selects the monitor under the cursor.
  - `Ctrl + Shift` selects the full virtual desktop.

### GF-MAN-SEL-004 - Snapping And Alt Override

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Create or move a selection near obvious monitor or window edges.
  2. Repeat while holding `Alt`.
- Expected:
  - Without `Alt`, the selection snaps when it gets close enough to eligible edges.
  - With `Alt`, the same drag does not snap.

### GF-MAN-SEL-005 - Escape Behavior Priority

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Open the overlay and press `Esc` before making a selection.
  2. Create a selection, open the color wheel (right-click or `Tab`), pill swatch strip, or font dropdown, then press `Esc`.
  3. Open the help overlay and press `Esc`.
  4. Activate an annotation tool, start a stroke, and press `Esc` before releasing the mouse.
  5. With a normal stable selection and no sub-UI open, press `Esc`.
- Expected:
  - `Esc` closes the innermost active UI first.
  - Color wheel, swatch strip, and font dropdown close and revert any live hover preview before the overlay cancels.
  - Help closes before the overlay cancels.
  - Pressing `Esc` during an active annotation gesture cancels only the in-progress gesture and leaves the tool armed.
  - With no nested UI open, the overlay cancels or backs out cleanly.

### GF-MAN-SEL-006 - Ctrl Window Lift, Off-Screen Badge, And Visible-Only Editing

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Partially obscure a target window so that only a narrow visible sliver remains, then start interactive capture.
  2. Press and release `Ctrl` without moving the mouse and confirm the preview enters and exits immediately at the current pointer position.
  3. Hold `Ctrl` over that visible sliver and move the cursor around the lifted preview before clicking.
  4. Repeat with the same target moved 1 px outside the desktop edge and verify the size labels.
  5. Repeat with the target substantially outside the desktop bounds.
  6. Repeat with a target window larger than the full desktop if available.
  7. Commit each selection with `Ctrl`-click, then try drawing, moving annotations, and placing text near the visible boundary.
  8. Exercise partially off-screen window previews and confirm the center size label adds the off-screen note beneath the `width x height` text.
  9. Commit a partially off-screen window selection, then start a move drag and a resize drag.
  10. Commit a partially off-screen window selection and start editing annotations.
- Expected:
  - Pressing or releasing `Ctrl` alone updates the preview immediately; a mouse move is not required to enter or leave the lifted window mode.
  - While `Ctrl` is held, the same candidate window keeps hit-test precedence while the pointer remains inside its lifted visible area.
  - A partially obscured target can still be selected from a small visible sliver, and the lifted preview shows the target window's own pixels rather than the occluding window.
  - Entering, updating, and committing the lifted `Ctrl` preview does not silently close or crash the overlay, including for partially off-screen and oversized windows.
  - For windows extending off-screen, the committed editable region is limited to the visible desktop intersection.
  - For partially off-screen windows, the side and center size labels show the full captured window width and height, not only the visible on-desktop intersection.
  - The fixed note text `Includes off-screen pixels` appears beneath the center `width x height` label only when full off-screen pixels are included.
  - The lifted `Ctrl` window path never introduces a second captured cursor from WGC itself; at most one captured cursor is visible, and `Ctrl + K` still fully hides or shows it.
  - The center size label keeps the larger `width x height` text and uses the smaller dimension-label font for the off-screen note beneath it.
  - As soon as a committed window-backed selection is actually moved or resized, it immediately drops full-window/window-source semantics and the interactive size labels switch to the real region size.
  - Once the selection is committed and normal editing begins, the off-screen note disappears together with the rest of the interactive size label.
  - Annotation creation, drag, resize, text placement, and cursor previews stay constrained to the visible portion; invisible off-screen pixels are never directly editable.

### GF-MAN-SEL-007 - WGC Debug Log For Interactive Ctrl Window Preview

- Priority: `P2`
- Run on: `ENV-A`, `ENV-B`
- Prerequisite: a diagnostic log build (`GREENFLAME_ENABLE_DEBUG_LOG=ON`; see "Diagnostic log build" in [testing.md](testing.md)).
- Steps:
  1. Delete `%TEMP%\greenflame-debug.log` if it exists.
  2. Start interactive capture and exercise `Ctrl` window preview on a normal window, a partially obscured window, and a partially off-screen window.
  3. If a failure or silent close is observed, reopen `%TEMP%\greenflame-debug.log`.
- Expected:
  - `%TEMP%\greenflame-debug.log` is created.
  - The log records interactive preview requests and WGC capture/session events for the tested windows.
  - If a capture fails, the log includes a corresponding `failure:` line instead of leaving the path silent.

### GF-MAN-SEL-008 - Reopen Ctrl Window Preview After Full Cancel

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Start interactive capture from the tray.
  2. Hold `Ctrl` and `Ctrl`-click a normal capturable window.
  3. Press `Esc`, then press `Esc` again so the overlay fully closes.
  4. Start interactive capture from the tray again.
  5. Hold `Ctrl` without clicking, then move across one or more capturable windows.
- Expected:
  - The overlay stays open after the second launch.
  - Holding `Ctrl` after the reopen does not crash or silently close Greenflame.
  - The lifted window preview still appears and updates normally after the full cancel/reopen cycle.

### GF-MAN-UI-001 - Overlay Help

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create a stable selection.
  2. Press `Ctrl + H`.
  3. Close the help overlay with `Ctrl + H`, then reopen it with the toolbar `Help`
     button.
  4. Try clicking, dragging, typing tool hotkeys, and using the mouse wheel.
  5. Close the help overlay with `Esc`, reopen it with the toolbar button again, then
     dismiss it with a left-click.
- Expected:
  - A help overlay opens near the cursor.
  - It shows the current shortcut reference.
  - The `Keyboard Shortcuts` title and the `Ctrl+H or Esc to close` hint share the same visual header line; the close hint does not render higher than the title.
  - The shortcut list includes `Ctrl + K` for the captured-cursor toggle.
  - The shortcut list includes `Ctrl + P` for pinning the current selection to the desktop.
  - All listed shortcuts remain readable without clipping, and the `Annotation Tools` section stays in the second column.
  - The final `Annotation Tools` rows, including the mouse-wheel size shortcuts, remain fully visible on a 1920x1080 display.
  - The toolbar `Help` button opens help on button release and does not toggle an
    annotation tool.
  - While visible, other overlay interactions are blocked.
  - Keyboard, `Esc`, and left-click dismissal all work.
  - After dismissing help with `Esc` or a left-click, the toolbar button under the
    cursor becomes hovered and clickable again without requiring mouse movement.
- Regression: the help-overlay close hint previously rendered a few pixels too high relative to the title text.

### GF-MAN-UI-002 - Toolbar Placement And Tooltips

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Create selections near each screen edge and corner.
  2. Hover each toolbar button.
  3. Toggle a few tools on and off.
  4. Repeat steps 1-3 with the display at 150% and at 200% scaling.
- Expected:
  - The toolbar stays attached to the selection and remains visible on-screen.
  - The toolbar layout is `[annotation tools][spacer][cursor][pin][spacer][help]`.
  - The `Help` button stays last on the right.
  - Hovering shows an opaque tooltip for each button.
  - Tool button tooltips include the tool name followed by its hotkey in
    parentheses, such as `Brush (B)`.
  - The captured-cursor button uses a stable cursor glyph in both states, with
    tooltip text that reflects the action (`Show...` or `Hide...`).
  - The pin button uses a stable pin glyph with tooltip text `Pin to desktop (Ctrl+P)`.
  - At 100%, 150% and 200% display scaling the buttons keep the same physical size
    and every glyph is crisp (drawn 1:1, 20 px in a 36 px button): no blur, no
    doubled edges, in both the normal and the active (inverted) state.
  - The help button tooltip includes the help hotkey in parentheses.
  - Hovering any visible toolbar button shows the standard pointer cursor.
  - Button state tracks the active tool correctly.

### GF-MAN-UI-002A - Inline-Expanding Paper Rails (Line/Arrow, Rectangle, Ellipse)

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Start from a clean config (no `tools.line`, `tools.rect.filled`, or `tools.ellipse.filled` entries) and create a stable selection.
  2. Verify the collapsed toolbar holds 8 annotation tools (`Brush`, `Highlighter`, `Line / Arrow`, `Rectangle`, `Ellipse`, `Obfuscate`, `Text`, `Bubble`) plus `Cursor`, `Pin`, and `Help` (11 buttons total).
  3. Click the collapsed Line / Arrow button to expand the 4-button inline rail (`Line (L)`, `End arrow (A)`, `Start arrow (Shift+L)`, `Both arrows (Shift+A)`). Switch to `Start arrow`, then click `Start arrow` again to disarm and collapse.
  4. Click the collapsed `Rectangle` button to expand its 2-button inline rail (`Rectangle (R)`, `Filled rectangle (Shift+R)`). Switch to `Filled rectangle`, close and reopen the overlay, and click `Rectangle` again.
  5. Repeat step 4 for `Ellipse` (`Ellipse (E)`, `Filled ellipse (Shift+E)`).
  6. Resize and move the selection so an expanded toolbar (14 buttons for Line/Arrow; 12 buttons for Rectangle or Ellipse) wraps around a selection corner, crosses a monitor seam on `ENV-B`, and falls back inside a full-screen selection.
- Expected:
  - On first use, clicking the collapsed Line / Arrow button expands inline to 4 grouped preset buttons framed by a translucent paper rail (`#EEECDF` with a 1 px dark border), with `End arrow` active and highlighted by a `#77CA00` green ring.
  - Clicking collapsed `Rectangle` or `Ellipse` expands inline to its 2-button paper rail (`Outlined` and `Filled`), remembering the last-used variant across overlay sessions (`tools.rect.filled`, `tools.ellipse.filled`).
  - Switching presets updates the active green ring immediately while keeping the group expanded; clicking the active preset again disarms and collapses back to the single button.
  - The chosen Line/Arrow preset persists across reopen (`tools.line.arrow_start` / `tools.line.arrow_end`).
  - When an expanded rail wraps around a selection corner or spans a monitor-seam gap, the paper rail splits cleanly into separate rounded pills per contiguous collinear run with no misaligned backdrop.
  - In a full-screen selection (inside-selection fallback), all expanded buttons remain visible and clickable.

### GF-MAN-UI-003 - Obfuscate Risk Warning

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Start from a config where `tools.obfuscate.risk_acknowledged` is unset or `false`.
  2. Create a stable selection.
  3. Arm `Obfuscate` from the toolbar.
  4. Move the pointer over each warning button, then click outside the panel.
  5. Press `Esc`.
  6. Re-arm `Obfuscate` with the `O` hotkey.
  7. Click the accept button.
  8. Close the overlay, reopen it, and arm `Obfuscate` again.
- Expected:
  - The first toolbar activation opens an in-overlay warning dialog.
  - The dialog blocks drawing, selection edits, toolbar actions, mouse-wheel size changes, right-click color wheel actions, and help overlay toggling.
  - Hover and pressed states are shown only on the two warning buttons.
  - Clicking outside the panel does nothing.
  - Pressing `Esc` dismisses the dialog and clears the Obfuscate tool without clearing the selection.
  - The hotkey path opens the same warning dialog.
  - Accepting the warning keeps Obfuscate armed.
  - After acceptance is persisted, later Obfuscate activations do not show the warning again.

### GF-MAN-UI-004 - Pointer-Driven Visuals Follow The Mouse

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Before selecting, move the mouse slowly, then quickly, over every monitor. Then
     hold the mouse still near a window edge and press and release `Alt`.
  2. Drag a selection.
  3. Release, then hold `Shift` and move across monitors. Hold `Ctrl` and move
     across windows, including two overlapping windows of the same size if available.
  4. Make a selection. With no tool armed, move across the selection border, then
     over the toolbar buttons and away.
  5. Press and hold the mouse button on a toolbar button, move within it, then move
     off and back on before releasing outside it. Then press one tool button (for
     example Rectangle), slide onto another (Ellipse) and release there. Then press a
     button, slide off and back onto it, and release on it. Then create a text
     annotation, select it with no tool armed, and double-click the cursor (`K`)
     button quickly; repeat on the Help button with the help overlay closed.
  6. With the pointer resting on a toolbar button so its tooltip shows, press a tool
     hotkey (for example `R`) without moving the mouse.
  7. Arm each of Brush, Highlighter, Line, Arrow, Rectangle, Ellipse, Obfuscate,
     Bubble and Text in turn and move inside the selection.
  8. Start a text draft, type a word, then drag-select inside it with the mouse.
  9. Draw a Highlighter stroke that straightens (pause, or
     `tools.highlighter.pause_straighten_ms=0`). Disarm the tool, click the bar to
     select it and hover each end handle.
  10. Create two text annotations. Select one, then hover the body of the other.
  11. Open the radial color wheel (right-click) and hover its color segments and outer picker/eyedropper tabs, then hover controls on the unified property pill and open its pill swatch strip. Then, with
      `tools.obfuscate.risk_acknowledged` unset or `false` (as in `GF-MAN-UI-003`
      step 1), arm Obfuscate to open its warning and hover its buttons.
- Expected:
  - The crosshair, coordinate tooltip and magnifier follow the mouse with no lag
    and no frame left behind. Pressing and releasing `Alt` without moving the mouse
    switches the crosshair between snapped and unsnapped right away.
  - During the drag, the magnifier at the dragged corner, the dashed rectangle and
    the size labels follow the mouse.
  - The `Shift` monitor preview and the `Ctrl` window preview follow each change of
    monitor or window, including between two windows of the same size.
  - The border highlight and the toolbar hover box and tooltip appear and disappear
    as the mouse crosses them, with no flicker while it moves over one button.
  - A held toolbar button keeps its pressed fill while the pointer moves over it.
    The fill clears when the pointer leaves the button; on return only the hover
    shows. Releasing outside every button does nothing.
  - Releasing on a button other than the one pressed does nothing: no tool arms or
    changes. Releasing on the pressed button after leaving and returning also does
    nothing, since leaving cleared the press.
  - A fast double-click on `K` toggles the captured cursor twice, like two separate
    clicks, and no text edit opens on the selected text annotation. A double-click
    on Help opens the help overlay and the second click closes it; no text edit
    opens.
  - After the hotkey, the tooltip of the button under the resting pointer still
    shows.
  - Each tool's cursor preview follows the mouse.
  - The text selection and the caret follow the drag.
  - Over each end handle of the selected straight highlighter, the cursor is the
    annotation tool cursor, as over a selected line's end handles.
  - The I-beam shows over the selected text annotation's body only; over the other,
    unselected text annotation the cursor stays the normal arrow.
  - Color wheel segments and outer tabs, property pill controls, swatch strip items, and warning dialog buttons highlight under the mouse.
  - With an annotation selected and no tool armed, the marquee marches at the same
    speed whether the mouse is still or moving.

## Captured Cursor

### GF-MAN-CURSOR-001 - Overlay Toggle, Output Layering, And Persistence

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Set `capture.include_cursor=false` in the config and relaunch Greenflame.
  2. Place the live pointer somewhere obvious inside a new interactive selection.
  3. Press `Ctrl + K`, then press it again.
  4. Use the toolbar cursor button to turn the captured cursor on.
  5. Draw one annotation over the captured cursor and save or copy the result.
  6. Start a new interactive capture.
  7. Exit and relaunch Greenflame, then start another interactive capture.
- Expected:
  - `Ctrl + K` and the toolbar button toggle the captured cursor for the current screenshot.
  - If the capture started with the cursor hidden, toggling it on during the same capture still reveals the cursor sampled at capture time.
  - When shown, the captured cursor appears inside the frozen screenshot, not as a live overlay primitive.
  - Saved and copied output shows the captured cursor below annotations.
  - The captured cursor cannot be selected, moved, resized, or hit-tested as an annotation.
  - The toggled state persists into the next capture and after app restart.

### GF-MAN-CURSOR-002 - Direct Clipboard Captures Honor Persisted Cursor Setting

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Set `capture.include_cursor=true` in the config and relaunch Greenflame.
  2. Trigger `Ctrl + Prt Scrn`, `Shift + Prt Scrn`, and `Ctrl + Shift + Prt Scrn`, pasting each result into Paint.
  3. Set `capture.include_cursor=false` in the config and relaunch Greenflame.
  4. Repeat the same three hotkeys and paste each result again.
- Expected:
  - With `capture.include_cursor=true`, each direct clipboard capture includes the captured cursor when it falls inside the captured area.
  - With `capture.include_cursor=false`, the same capture paths omit the captured cursor.
  - None of these paths opens the overlay.

### GF-MAN-CURSOR-002A - Tray Menu Cursor Toggle Persists Config Default

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Set `capture.include_cursor=false` in the config and relaunch Greenflame.
  2. Right-click the tray icon and confirm `Include captured cursor` is unchecked.
  3. Click `Include captured cursor`.
  4. Reopen the tray menu and confirm the item is now checked.
  5. Trigger a direct clipboard capture such as `Ctrl + Prt Scrn` and verify the cursor behavior.
  6. Exit and relaunch Greenflame, reopen the tray menu, and verify the item remains checked.
  7. Toggle the item off again and repeat the same verification.
- Expected:
  - The tray item checkmark matches the current persisted `capture.include_cursor` value.
  - Toggling the tray item updates the config-backed default without manually editing the config file.
  - Direct clipboard captures honor the new persisted value immediately.
  - The value remains stable across app restart.

### GF-MAN-CURSOR-003 - Cursor Placement Across Types And Edges

- Priority: `P2`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Capture a screenshot while showing the normal arrow cursor near each edge of the selection so the cursor is fully inside, partially intersecting, and fully outside the selected output.
  2. Repeat with an I-beam cursor over editable text.
  3. Repeat with resize, crosshair, busy/wait, and one custom application cursor if available.
  4. On `ENV-B`, repeat at least one case across a mixed-DPI monitor boundary and once with negative virtual-desktop coordinates involved.
- Expected:
  - Fully visible cursors are placed at the correct hotspot-aligned location.
  - Partially intersecting cursors are clipped normally instead of jumping or disappearing.
  - Fully out-of-bounds cursors are omitted from the output.
  - Placement stays stable across cursor types, including I-beam.
  - Record any hotspot offset regression immediately, especially for I-beam placement.

## Pinned Images

### GF-MAN-PIN-001 - Create Pin From Rendered Selection

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Start interactive capture and create a stable selection.
  2. Turn on the captured-cursor toggle and place the captured cursor somewhere obvious inside the selection.
  3. Add at least one visible annotation to the selection.
  4. Press `Ctrl + P`.
  5. Compare the pinned image against the just-selected on-screen content.
- Expected:
  - The overlay closes only after the pin is created successfully.
  - A new always-on-top pinned-image window appears at the selection's screen location at 100% scale.
  - The newly created pin is active immediately and uses the stronger green halo treatment.
  - The pinned bitmap matches the rendered overlay export exactly: committed annotations are included, the captured cursor is included only when toggled on, and no overlay chrome is baked into the bitmap.
  - The visible green halo surrounds the pin window but is not part of the bitmap content itself.

### GF-MAN-PIN-002 - Halo State, Drag, And Zoom

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Create one pinned image.
  2. Click another app, then click the pin again.
  3. Drag the pin to a new position.
  4. Use the mouse wheel to zoom in and out.
  5. Use `Ctrl + =` and `Ctrl + -` to zoom in and out again.
- Expected:
  - The halo remains visible even when the pin is inactive.
  - The active pin uses a stronger, less transparent green halo than the idle pin.
  - Dragging moves the pin cleanly with no border-resize affordance or resize-handle behavior.
  - Wheel zoom and keyboard zoom both resize the displayed image around its center.
  - Pointer hit-testing remains aligned with the visible pin while dragging or zooming.

### GF-MAN-PIN-003 - Context Menu, Shortcuts, Rotation, And Opacity

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create one pinned image and right-click it.
  2. Verify the context-menu item order and visible accelerators.
  3. Use the menu to rotate right once and decrease opacity once.
  4. Use `Ctrl + Left`, `Ctrl + Right`, `Ctrl + Up`, and `Ctrl + Down`.
  5. Hold `Ctrl + Up` and `Ctrl + Down` long enough to trigger key repeat.
  6. With the pin still rotated and partially transparent, copy it to Paint and save it to a file.
- Expected:
  - Right-click activates the pin and keeps its stronger halo state while the menu is open.
  - The menu contains `Copy to clipboard`, `Save to file`, `Rotate Right`, `Rotate Left`, `Increase Opacity`, `Decrease Opacity`, and `Close` in that grouped order.
  - The menu shows the expected keyboard shortcuts for those actions.
  - Rotation changes the displayed orientation in 90-degree increments.
  - Opacity changes affect only the on-screen bitmap, not the halo strength.
  - Holding `Ctrl + Up` or `Ctrl + Down` continuously steps the opacity until the configured clamp is reached; repeated keydown events do not require individual key presses.
  - Copied and saved output reflects the current rotation but remains fully opaque even if the on-screen pin opacity was reduced.

### GF-MAN-PIN-004 - Multiple Pins And Independent Lifetime

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create one pinned image from a first selection.
  2. Start a second capture and create a different pinned image.
  3. Move, rotate, or change opacity on only one of the pins.
  4. Close one pin with `Esc`.
  5. Exit Greenflame from the tray.
- Expected:
  - Multiple pinned images can coexist at once.
  - Each pin keeps its own position, scale, rotation, and opacity.
  - Closing one pin does not affect the others.
  - Exiting the app closes all remaining pins.

### GF-MAN-PIN-005 - Cross-Monitor Placement And Capture Exclusion

- Priority: `P2`
- Run on: `ENV-B`
- Steps:
  1. Create a pinned image on a non-primary monitor, including a case with negative virtual-desktop coordinates if available.
  2. Move or zoom that pin near or across a monitor boundary.
  3. Start a new interactive capture and direct clipboard capture that would otherwise include the pin's on-screen area.
- Expected:
  - Initial pin placement matches the original selection position on the correct monitor.
  - Moving and zooming the pin across monitor boundaries does not introduce DPI jumps, seams, or pointer offset.
  - Later captures do not include the pinned-image window itself.

### GF-MAN-PIN-006 - Pinning Off-Screen And Oversized Ctrl-Selected Windows

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Use interactive `Ctrl` window selection on a target that extends 1 px outside the desktop, then pin it.
  2. Repeat with a target substantially outside the desktop bounds.
  3. Repeat with a target larger than the full desktop if available.
  4. Repeat on a non-primary or negative-coordinate monitor if available.
- Expected:
  - The new pin uses the full captured window bitmap, not just the visible editable portion.
  - Initial pin scale is still `100%`.
  - Initial pin placement uses the full window capture rect, so partially off-screen and oversized source windows may produce pins that also begin partly off-screen.
  - Negative-coordinate and mixed-DPI monitor placement stays correct with no jumps or offset between the original window location and the new pin.

## Annotations

### GF-MAN-ANN-001 - Tool Toggling

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create a selection.
  2. Toggle `B`, `H`, `L`, `A`, `Shift+A`, `R`, `Shift+R`, `E`, `Shift+E`, `O`, `T`, and `N` from the keyboard, and press `Shift+L` four times in a row.
  3. Toggle the same tools from the toolbar, including expanding the unified Line / Arrow button and clicking each of its four presets.
  4. Activate the same tool (or same line/arrow preset) twice in a row.
- Expected:
  - Each trigger selects the expected tool or line/arrow preset (`L` plain, `A` end arrow, `Shift+A` both arrows, `Shift+L` cycles `None → End → Start → Both → None`).
  - Activating the same tool or active line/arrow preset a second time returns to default mode and collapses the inline group.
  - Keyboard and toolbar stay in sync.

### GF-MAN-ANN-002 - Brush And Highlighter Annotation

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Activate the Brush tool and move the cursor without drawing.
  2. Press and hold the left mouse button once without moving the cursor.
  3. Draw a freehand brush stroke.
  4. Activate the Highlighter tool and move the cursor without drawing.
  5. Press and hold the left mouse button once without moving the cursor.
  6. Draw a highlighter stroke across visible text or another detailed background.
  7. Start another highlighter stroke, hold the pointer still long enough to trigger
     straighten, then move the cursor and release.
  8. Return to default mode and click each stroke.
  9. Drag each selected stroke.
  10. Select the straightened highlighter stroke and drag each endpoint handle.
- Expected:
  - The Brush tool shows a circular size preview.
  - Pressing the left mouse button with the Brush tool shows an initial circular mark immediately, before any mouse movement.
  - The Highlighter tool shows an axis-aligned square size preview.
  - Pressing the left mouse button with the Highlighter tool shows an initial square mark immediately, before any mouse movement.
  - Both committed strokes render cleanly.
  - The Highlighter stroke remains semi-transparent, darkens underlying content with a marker-like multiply effect, and leaves the underlying detail legible.
  - Pause-to-straighten snaps the in-progress highlighter stroke to a straight bar from the original start point to the live cursor position.
  - Selecting either stroke shows a clockwise animated marquee around the tight bounding box of the visible stroke geometry.
  - Once selected, dragging from blank pixels inside that marquee still moves the whole stroke.
  - A straightened highlighter stroke exposes draggable start and end handles in default mode, and dragging either handle reshapes only that endpoint.
  - Both strokes can be moved in default mode.

### GF-MAN-ANN-002C - Freehand Draft Work And Long-Stroke Responsiveness

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Select a region. With Brush, click once, draw a short two-point stroke, then
     draw a continuous looping stroke for at least 15 seconds without releasing.
     With Highlighter, click once without moving: the mark multiplies (tints) like
     a stroke, not a flat color.
  2. Repeat with Highlighter, including a pause to straighten it, and with each
     tool's smoothing set to `off` and `smooth`. Change size and color between
     strokes; cancel a stroke with Escape and start another at the same point.
  3. Commit strokes, undo/redo, then copy or save and compare the rendered result.
  4. Create an Obfuscate rectangle over a stroke, move/resize it, then move a lower
     overlapping annotation. Verify its live pixels refresh throughout each edit.
  5. When profiling, inspect pointer movement and paint stacks during the long
     stroke. Compare equal stroke lengths and input rates before/after the change.
  6. Draw several very long Brush strokes. Disarm the tool, select one annotation,
     then keep moving the mouse over and around the strokes without pressing a
     button.
- Expected:
  - Single-point marks, short strokes, raw live tails, highlighter straightening,
    style changes, cancellation, and saved/clipboard output retain their behavior.
  - A growing freehand stroke is not smoothed to build an unused draft annotation
    from `Should_force_obfuscate_repaint` or `On_paint`. Smoothing for the actual
    preview body and for the final committed stroke still occurs.
  - Obfuscate creation, dragging, resizing, and reactive previews remain current.
  - Record observed responsiveness and any input-to-display timings separately from
    the CPU-only benchmark; do not interpret its result as a frame-rate measurement.
  - Hovering over long strokes stays responsive: the cursor shape follows and the
    selected annotation's marquee keeps marching. The cursor shape looks only at the
    selection, not at every stroke.

### GF-MAN-ANN-002F - Straight Lines And Shape Drafts Keep Up, Long Highlighters Undo Quickly

- Priority: `P1`
- Run on: `ENV-B`, on the widest multi-monitor desk available.
- Steps:
  1. Select the whole desktop. With Highlighter, start a stroke in one corner, drag
     to the far opposite corner, pause until it straightens, then move the mouse
     fast and in wide circles for several seconds.
  2. With Line, then with Arrow, drag from one corner of the desktop to the far
     opposite corner and keep moving the mouse fast for several seconds. Then select
     a region inset from every monitor edge, and drag Rectangle and Ellipse drafts,
     outlined and filled (one of them at an opacity below 100), and an Obfuscate
     draft, from inside the selection across its edge and back, growing and shrinking
     them fast, over existing annotations and an existing obfuscation.
  3. Set `tools.highlighter.smoothing_mode` to `off`. Draw one Highlighter stroke for
     at least 10 seconds, release, then press Ctrl+Z and Ctrl+Shift+Z several times.
  4. Repeat steps 1 and 2 after a Ctrl-click window selection on a window that
     another window partly covers, drawing across the covered part.
- Expected:
  - In steps 1 and 2 the bar, line, arrow, shape or obfuscate draft stays on the
    cursor with no visible lag beyond the brush's, on every monitor. Its look
    matches the committed result. The part of a draft outside the selection stays
    under the dim, and a shrinking draft leaves nothing behind.
  - The Obfuscate draft never shows the pixels it covers in the clear, inside or
    outside the selection, on any frame.
  - In step 3 each undo and redo shows no visible pause, and the restored stroke
    looks the same as while it was drawn.
  - In step 4 the highlighter tints the lifted window's own pixels, never the
    covering window's, both while drawing and after release.

### GF-MAN-ANN-002E - Brush And Highlighter Strokes Keep Every Mouse Position

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`; include a monitor left of or above the primary
  (negative virtual-desktop coordinates).
- Prerequisite: an `x64-release-pdb` diagnostic log build (`GREENFLAME_ENABLE_DEBUG_LOG=ON`; see "Diagnostic log build" in [testing.md](testing.md)).
- Steps:
  1. Delete `%TEMP%\greenflame-debug.log` if it exists.
  2. Select the whole desktop. With Brush, draw fast loops for about 10 seconds on
     the monitor with negative coordinates, then one stroke crossing every monitor.
  3. Draw the same loops with a brush opacity below 100, and once with smoothing
     `off`.
     Then draw the same loops with Highlighter at opacity 50, crossing an earlier
     brush stroke, pressing and releasing `Shift`, `Ctrl` and `Alt` mid-stroke. End
     one highlighter stroke by flicking the mouse as the button comes up. Pause
     mid-stroke to straighten another, then move and release.
  4. Mid-stroke, turn the mouse wheel, press `Ctrl` `+`/`-`, a tool hotkey,
     `Ctrl+Z`, `Ctrl+Shift+Z`, `Ctrl+S`, `Ctrl+C`, `Ctrl+P`, `Ctrl+K`, `Ctrl+H`,
     `Delete` and `Tab`, and right-click; press and release `Shift`, `Ctrl` and
     `Alt`. Release the button, then repeat the keys.
  5. Place a Text annotation and type. While typing, press `Ctrl+Z`, `Ctrl+Shift+Z`,
     `Delete`, `Tab`, `Ctrl+C`/`X`/`V` and `Ctrl+B`/`I`/`U`, and try to change
     color, font, size, opacity or smoothing.
  6. Mid-stroke, press `Escape`; start a new stroke at once at the same point.
     With Highlighter, and with Brush over an earlier highlighter, click once,
     release, then at once draw a fast stroke from the same point.
  7. Click once with Brush, then click again quickly (a double-click) and drag: the
     second click starts a stroke. Repeat with Rectangle and Line.
  8. Capture a region across two monitors and the whole desktop; save and copy.
- Expected:
  - Loops come out round, not as polygons; the stroke follows the cursor without
    spikes at its start, its end or where a modifier key was pressed.
  - Each brush or highlighter stroke writes one `freehand` line to the log
    (`brush stroke` or `highlighter stroke`): `raw_points` is close to the mouse
    report rate times the stroke duration, `gaps` is 0 or near it. A straightened
    highlighter logs `raw_points=2`; leave it out of the rate check.
    `fallbacks` counts messages whose point the mouse history did not hold. The
    release adds one when Windows does not record the button-up point in that
    history, so `fallbacks=1` on a stroke is expected; more than a few means the
    history is unavailable (pen, touch or a remote session).
  - A translucent stroke shows no darker dots or seams along it while drawing; the
    committed stroke looks like the preview.
  - The highlighter keeps up with the cursor, shows no darker spots where it crosses
    itself, and tints the brush stroke under it. A flick-release ends the stroke
    where the button came up, not past it. A straightened highlighter follows the
    cursor from its start point and ends at the release point.
  - While the button is held, none of the keys in step 4 act: size, color, opacity,
    smoothing and tool stay; nothing is undone, saved, copied, pinned or deleted; no
    help, wheel or captured-cursor toggle; no size label appears. After release they
    all work. `Shift`, `Ctrl` and `Alt` add no stroke point and change nothing;
    `Escape` cancels the stroke.
  - While typing, undo/redo, Delete and `Ctrl+C`/`X`/`V` edit the text, Tab inserts a
    tab, `Ctrl+B`/`I`/`U` and the live pill's `B I U S` buttons toggle inline styles,
    and the pinned Text pill / right-click color wheel / mouse wheel / `Ctrl+=`/`Ctrl+-`
    adjust base color, font, and point size live.
  - A fast second click with an armed tool starts a stroke or shape. With no tool
    armed, double-clicking a text annotation still opens it for editing.
  - Escape leaves no stroke pixels behind; the new stroke draws normally. A fast
    stroke right after a click draws from its first point while it is drawn.
  - Cross-monitor and whole-desktop captures save and copy as before.

### GF-MAN-ANN-002D - Selection Dimming On Large Desktops

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`; include triple-1080p and 1080p plus dual-4K layouts.
- Steps:
  1. Select, move, and resize a region over detailed content. Cover each edge of the
     virtual desktop, a one-pixel selection, full-desktop selection, and a selection
     extending beyond a monitor. Include negative monitor origins and mixed DPI.
  2. Draw opaque and translucent arrows, brush strokes and square highlighters
     across the selection border. Compare the live draft, committed/frozen frame,
     and annotation move/resize preview. Include overlapping highlighters, text and
     obfuscation. Check dimming on all four sides and at their corners.
  3. Exercise lifted-window capture and window movement, including partially
     off-screen windows; compare against regular region selection.
  4. Compare equal gestures before/after with the same physical desktop extent.
     Record GPU rendering time separately from capture startup and compositor waits.
  5. Offscreen pixel check, before and after a paint change: run
     `greenflame_render_bench --layout jocelyn-desk --scenario steady --annotated
     --dump-frame 120 FILE.bmp` from both builds, then `--diff` the two dumps. Repeat
     with `--scenario brush`, `--scenario highlighter` and `--scenario line`.
- Expected:
  - The selected pixels remain undimmed; all outside pixels and annotations receive
    the same dim exactly once, without seams, flashing or annotation opacity changes.
  - Fine screenshot details inside a selection retain nearest-neighbor sampling,
    including on virtual desktops wider than 8192 physical pixels. So do dimmed
    pixels outside it and committed annotations: every desktop-sized bitmap is
    copied 1:1, with no linear-filter shift of 1 in a channel on wide desktops. In
    step 5, a change that does not touch rendering shows 0 differing pixels.
  - Committed annotations are composited once in regular selection frames. Live
    drafts and lifted-window replacement retain their existing restore composition.
  - Cursor, toolbar and selection handles remain above the dim. Clipboard/save
    output, capture-first timing, and physical-pixel geometry remain unchanged.

### GF-MAN-ANN-002B - Highlighter Composes Over Prior Annotations

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create a selection over detailed content.
  2. Draw a filled red arrow and a non-highlighter brush stroke inside the selection.
  3. Activate the Highlighter tool and draw a highlighter stroke that crosses both
     the arrow and the brush stroke.
  4. Draw a second highlighter stroke that overlaps the first highlighter stroke.
  5. Save or copy the capture and inspect the exported output.
- Expected:
  - Where the highlighter overlaps the arrow or the brush stroke, the arrow and brush
    pixels remain visible, tinted by the highlighter color (multiply over the
    underlying annotation), rather than being replaced by a flat tint of the raw
    screenshot.
  - Where one highlighter overlaps another, the overlap multiplies through both
    tints and the prior annotations underneath.
  - The exported image shows the same composed result as the overlay preview.

### GF-MAN-ANN-002A - Bubble Tool Placement, Drag Preview, And Editing

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create a selection and activate the Bubble tool.
  2. Move the cursor inside the selection without pressing the mouse.
  3. Press and hold the left mouse button, then drag before releasing.
  4. Release to commit the bubble.
  5. Place a second bubble.
  6. Undo once, then place another bubble.
  7. Return to default mode, select a committed bubble, and drag it.
  8. With the Bubble tool active, change color from the docked property pill's swatch strip and font from the pill's font combo box, then place another bubble.
  9. Disarm the tool and select a committed bubble.
- Expected:
  - The Bubble tool shows a circular size preview while armed.
  - Pressing the left mouse button shows the live bubble immediately on mouse-down.
  - Dragging before release moves the live bubble so the committed bubble lands at the release position.
  - Bubble numbering increments with each committed placement and decrements correctly when the latest bubble is undone and replaced.
  - Selecting a committed bubble shows a clockwise animated marquee around the bubble bounds, and the bubble remains movable in default mode.
  - Once selected, dragging from empty pixels inside the bubble marquee still moves the bubble.
  - The docked creation pill lets the user change Bubble color and font before placement, and the next placed bubble uses the chosen style.
  - Selecting a committed bubble shows no property edit pill and right-click does not open a color wheel (committed bubbles cannot be style-edited).

### GF-MAN-ANN-003 - Line And Arrow Editing

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Arm the Line / Arrow tool in each of its four modes (`None`, `End`, `Start`, `Both`) and inspect the cursor preview before dragging.
  2. Draw one plain line, one end arrow, one start arrow, one normal double-headed arrow, and one very short double-headed arrow (shorter than twice the arrowhead length).
  3. While drawing each arrow, note the live shape before release.
  4. Return to default mode and select each annotation.
  5. Drag the body of each annotation.
  6. Drag both endpoint handles of each annotation.
- Expected:
  - Plain line mode shows an axis-aligned square cursor preview; `End`, `Start`, and `Both` arrow modes show miniature arrow cursor previews matching their respective arrowhead placements.
  - All four arrowhead modes render cleanly live and committed, and the short double-headed arrow clamps both arrowheads cleanly without overlapping bases.
  - Selected line and arrow annotations show endpoint handles plus a clockwise animated marquee around the tight bounding box of the drawn geometry (not including the endpoint handles themselves).
  - Once selected, dragging from blank pixels inside that marquee moves the whole annotation.
  - Dragging the body moves the whole annotation while preserving its arrowheads.
  - Dragging either endpoint reshapes the annotation while preserving its arrowheads.

### GF-MAN-ANN-004 - Rectangle, Filled Rectangle, Ellipse, And Filled Ellipse Editing

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Draw one outlined rectangle and one filled rectangle.
  2. Draw one outlined ellipse and one filled ellipse.
  3. Move each one in default mode.
  4. Resize the outlined rectangle from a corner and then a side handle.
  5. Resize the outlined ellipse from a corner and then a side handle.
- Expected:
  - Rectangle and Ellipse show an axis-aligned square cursor preview sized to their stroke width while armed.
  - Filled Rectangle and Filled Ellipse do not expose a cursor stroke-size preview while armed.
  - Selected rectangles and ellipses show resize handles when space permits plus a clockwise animated marquee that sits 1 px outside the visible shape instead of covering shape pixels.
  - For outlined shapes, dragging from the empty interior still moves the selected annotation.
  - Filled rectangles render as filled shapes and remain movable.
  - Filled ellipses render as filled shapes and remain movable.
  - Resizing follows the dragged handle correctly for both outlined shapes.

### GF-MAN-ANN-004A - Obfuscate Creation, Modes, And Editing

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create a selection and activate the Obfuscate tool.
  2. Move the cursor without drawing, then right-click once.
  3. Set a non-default block size greater than `1` and drag out an obfuscate over detailed content.
  4. Release the mouse and compare the committed block-pixelated result to the preview visible at mouse-up.
  5. Change the block size to `1` and drag out a second obfuscate over different detailed content.
  6. Release the mouse and compare the committed blur result to the preview visible at mouse-up.
  7. Return to default mode, select each committed obfuscate, move one, and resize the other from both a corner and a side handle.
- Expected:
  - The Obfuscate tool shows an axis-aligned square cursor preview while armed.
  - Right-click does not open a color wheel for Obfuscate.
  - During the initial drag, the live obfuscate preview includes any already-committed annotations underneath the dragged bounds instead of sampling only the raw screenshot.
  - The first obfuscate commits as block pixelation, with visibly discrete square cells.
  - The committed block-pixelated result matches the preview state at mouse-up aside from minor GPU-vs-CPU sampling differences.
  - The second obfuscate commits as blur rather than block pixelation.
  - The committed blur result matches the preview state at mouse-up aside from minor GPU-vs-CPU sampling differences.
  - Selected obfuscates show resize handles when space permits plus a clockwise animated marquee that sits 1 px outside the obfuscate bounds.
  - Moving and resizing keep the live preview aligned to the dragged bounds, and the committed result matches the final bounds after release.

### GF-MAN-ANN-004B - Reactive Obfuscate Preview, Stacking, And Output

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Draw a normal annotation over detailed content, then place an obfuscate above part of it.
  2. Return to default mode and drag the lower annotation beneath the obfuscate.
  3. Undo and redo that drag.
  4. Save once and copy once, then inspect the output in an external viewer or Paint.
  5. If practical, add a second obfuscate that overlaps the first, then drag the same lower annotation again beneath both.
- Expected:
  - While the lower annotation is moving, the obfuscate preview updates live instead of showing stale committed pixels.
  - A single live obfuscate preview continues to include the current lower annotation state underneath it during the drag.
  - Undo and redo restore both the lower annotation change and the recomputed obfuscate content together.
  - The saved and copied outputs match the final on-screen obfuscate result for the single-obfuscate case.
  - When two obfuscates overlap, the stacked preview updates in z-order without leaving stale intermediate content.
  - When two obfuscates overlap, each live preview still includes the current lower annotation state rather than regressing to raw-capture sampling.

### GF-MAN-ANN-004C - Obfuscates Fail Closed And Follow Ctrl+K

- Priority: `P1`
- Run on: `ENV-A`; steps 3 and 4 on a debug or debug-log build
- Steps:
  1. Draw a rectangle, then an obfuscate over part of it with the cursor shown in
     the capture (Ctrl+K) under the obfuscate. Press Ctrl+K, then save and copy.
  2. Draw two overlapping obfuscates, the second over the first. Drag the rectangle
     under the first one only.
  3. Reopen; draw a rectangle and an obfuscate over it. Start dragging the
     rectangle under the obfuscate and, still holding the button, press
     Ctrl+Shift+Alt+F10.
  4. Reopen; draw an obfuscate and start dragging it; press Ctrl+Shift+Alt+F10.
  5. Reopen; with the Obfuscate tool, start drawing a new obfuscate and, still
     holding the button, press Ctrl+Shift+Alt+F10.
  6. Reopen with a whole-desktop selection; draw an obfuscate over text near the
     desktop's edge and drag it half off the screen, on every edge; release; save.
     Repeat over a Ctrl-click window selection, dragging it half out of the window;
     then move the selection, and resize it; save after each.
  7. Reopen; show the captured cursor (Ctrl+K), draw an obfuscate over it, move it
     once, keeping it over the cursor, press Ctrl+K, then Ctrl+Z and Ctrl+Shift+Z; save.
- Expected:
  - After Ctrl+K the obfuscate's pixelation changes where the cursor was, on screen
    and in the saved and copied output alike.
  - In step 2 both obfuscates follow the drag; neither keeps a stale pixelation.
  - In steps 3, 4 and 5 the overlay closes with a "Capture cancelled" balloon. Until
    it closes no frame shows the clear pixels under an obfuscate or an obfuscate
    filled with a flat colour; nothing is saved or copied.
  - In step 6 nothing closes: the obfuscate moves freely, keeps pixelating what is
    under it inside the capture, shows no flat-colour band, and the saved image
    matches the screen inside the capture. Over a window selection the part outside
    the window pixelates the desktop; after the selection move or resize the whole
    obfuscate pixelates the desktop, on screen and in the saved image, with no
    clear pixel.
  - In step 7, after Ctrl+Z, and again after Ctrl+Shift+Z, the pixelation matches the
    current capture (no cursor), on screen and in the saved image.

### GF-MAN-ANN-005 - Overlap And Topmost Selection

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create two overlapping annotations of different types.
  2. Click the overlapping pixels.
  3. Move the selected top annotation away and click again.
- Expected:
  - The topmost annotation selects first.
  - After it moves away, the underlying annotation becomes selectable.

### GF-MAN-ANN-005A - Multi-Selection Toggle, Marquee, And Group Move

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create a region and add at least three annotations with two close enough to share a useful group bounds box.
  2. In default mode, click one annotation to select it.
  3. `Ctrl+click` a second annotation to add it to the selection.
  4. `Ctrl+click` that same second annotation again.
  5. `Ctrl+drag` a marquee that touches two annotations but fully contains only one of them.
  6. With two annotations selected, drag from blank space inside the group marquee but not on any annotation pixels.
  7. With two annotations selected, inspect line, rectangle, ellipse, and obfuscate selections if available.
  8. With annotations selected and no tool armed, keep moving the mouse over the overlay without pressing a button for a few seconds. Repeat while a `Ctrl+drag` marquee is live, moving the mouse the whole time.
  9. Select one annotation, press `Delete`, then press `Ctrl+Z` without moving the mouse.
- Expected:
  - `Ctrl+click` toggles the topmost covered annotation in or out of the selection.
  - `Ctrl+drag` adds every touched annotation; full containment is not required.
  - The live `Ctrl+drag` rectangle uses the animated black/white selected-annotation marquee rather than the green capture-region selection border.
  - That live `Ctrl+drag` marquee is already animating before `Ctrl` is released and does not pause while the drag remains active.
  - The live `Ctrl+drag` marquee can extend outside the captured screenshot region
    onto the dimmed overlay; it is not clipped to the bright capture area.
  - When more than one annotation is selected, the marquee encloses the union of the member selection frames.
  - When more than one annotation is selected, dragging from blank space inside that group marquee moves the whole group.
  - Group moves preserve relative spacing between the selected annotations.
  - When more than one annotation is selected, no endpoint or resize handles are shown.
  - If the group shrinks back to one annotation, that annotation's normal single-selection handles return immediately.
  - While the mouse keeps moving, the selected-annotation marquee and the live `Ctrl+drag` marquee keep marching at their idle speed: no freeze, no visible speed-up.
  - A selection restored by undo or redo animates its marquee right away, without any mouse move.

### GF-MAN-ANN-006 - Delete, Undo, And Redo

- Priority: `P0`
- Run on: `ENV-A`
- Steps:
  1. Create a region and several annotations.
  2. Select one annotation and press `Delete`.
  3. Recreate or reselect multiple annotations and press `Delete` again.
  4. Use `Ctrl + Z` repeatedly.
  5. Use `Ctrl + Shift + Z` repeatedly.
- Expected:
  - Delete removes the current selected annotation set, whether that set has one item or many.
  - Multi-selection delete is undone and redone as one step.
  - Undo walks backward through both region and annotation history.
  - Redo restores the undone changes in order.

### GF-MAN-ANN-007 - Unified Property Pill Placement (Creation Mode, Selection Edit Mode, Narrow Crops)

- Priority: `P0`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Create a wide selection (`> 400 px` wide) and arm each tool in turn (`Brush`, `Highlighter`, `Line/Arrow`, `Rectangle`, `Filled rectangle`, `Ellipse`, `Filled ellipse`, `Obfuscate`, `Text`, `Bubble`).
  2. Observe where the `32 px` Paper & Ink property pill appears in creation mode and which controls each tool exposes.
  3. Draw one of each editable annotation (`Brush`, `Highlighter`, `Line/Arrow`, `Rectangle`, `Ellipse`, `Obfuscate`, `Text`) plus a `Bubble`. Disarm the active tool.
  4. Select each committed annotation one by one and verify the floating edit pill appears `10 px` above its marquee.
  5. Drag a selected annotation near the top monitor edge and near the toolbar so the pill would clip or overlap, then drag it cleanly back to center.
  6. Resize the capture selection narrower than `280 px` and select an annotation inside it.
  7. Multi-select two annotations (`Ctrl+click`) and also select the `Bubble`.
- Expected:
  - In creation mode, the pill docks cleanly outside the capture border on the dimmed margin without covering pixels inside the capture; Line/Arrow, Rectangle, and Ellipse do not duplicate their inline toolbar rail toggles in the creation pill, and filled shapes omit the size stepper.
  - In selection edit mode, the pill floats `10 px` above the selected annotation's marquee, flips cleanly below when top-clipped or overlapping the toolbar, hides while dragging or resizing, and exposes only that annotation kind's editable controls.
  - On narrow captures (`< 280 px` wide), the selection edit pill auto-docks outside the capture border so it stays unobtrusive.
  - Multi-selection and selected `Bubble` annotations display no property edit pill.

### GF-MAN-ANN-007A - Color-Only Radial Wheel, Pill Swatch Strip, Live Preview, And Click-Through

- Priority: `P0`
- Run on: `ENV-A`
- Steps:
  1. With `Brush` armed, right-click (and repeat with bare `Tab`) anywhere inside the selection to open the color-only radial wheel centered at the cursor; verify 9 color segments (8 presets + custom slot at 6 o'clock) plus dual curved outer Color Picker / Eyedropper tabs below 6 o'clock and no font or opacity hubs.
  2. Navigate the wheel with `Up`/`Down`/`Left`/`Right` and mouse-wheel, confirm with `Enter`, and also verify `Esc` and bare `Tab` dismiss it.
  3. Click the color dot on the docked pill; verify the `34 px` single-row swatch strip opens aligned to the pill color dot, and test `1`–`9`, arrow keys, mouse-wheel, `Enter`, and `Esc`.
  4. Disarm the tool, select a committed `Line` or `Rectangle`, open the radial color wheel (right-click / `Tab`) and also the pill swatch strip, and hover across the 8 presets + custom slot without clicking.
  5. Press `Esc`, then reopen and click a different preset wedge/swatch. Inspect `%USERPROFILE%\.config\greenflame\greenflame.json` and arm `Brush` to check the creation default color.
  6. Repeat steps 4–5 for a committed `Highlighter` (verifying 6 highlighter wheel segments / swatch slots with no custom slot or outer tabs) and verify the pill's `25% / 33% / 50% / 66% / 75%` opacity chips edit only the selected highlighter.
  7. Open the radial color wheel (and repeat with the pill swatch strip) and click directly on a toolbar button or property pill control.
- Expected:
  - Right-click / `Tab` opens the color-only radial wheel centered on the cursor; clicking the pill's color dot toggles the single-row swatch strip aligned to the pill.
  - Standard tools and editable non-highlighter annotations show 8 configured presets, the persisted custom slot, and Color Picker / Eyedropper actions (curved outer tabs on the wheel; icon buttons on the swatch strip).
  - Highlighters show their 6 configured highlighter slots with no custom slot, picker, or eyedropper actions.
  - Hovering segments/swatches while editing a selected annotation live-previews that color on the canvas immediately without pushing an Undo step; `Esc`, `Tab`, or clicking away reverts the preview cleanly.
  - Confirming a color on a selected annotation updates only that annotation (pushing an Undo step) and leaves `greenflame.json` and creation tool defaults untouched.
  - Clicking a toolbar button or pill control while the wheel or swatch strip is open dismisses it (reverting any preview) and triggers the clicked control in one click.

### GF-MAN-ANN-007B - Custom Color Picker Panel And Undimmed Eyedropper (Creation And Scoped Selection)

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create a selection, activate `Brush`, open the radial color wheel (right-click / `Tab`) and click the rainbow Color Picker curved outer tab (also test from the pill swatch strip's Color Picker button) to open the in-overlay Direct2D color picker panel.
  2. Drag inside the SV square and along the Hue bar; edit Hex and switch between `RGB` and `HSL` (`Tab`/`Shift+Tab`, `Up`/`Down`, `Shift+Up`/`Shift+Down`, `Ctrl+V`), click `PREVIOUS` to revert, then click `Apply` (or press `Enter`).
  3. Reopen the radial color wheel, click the Eyedropper curved outer tab (also test from the pill swatch strip), sample an undimmed pixel from the desktop or an existing annotation, and confirm it applies to creation defaults (`tools.custom_color` and `tools.current_color: "custom"`). Also test `Pick from screen` inside the picker dialog and `Esc`/right-click cancel.
  4. Disarm `Brush`, select a committed `Rectangle`, open its radial color wheel (and pill swatch strip), and pick a distinct color via the Color Picker dialog (and once via the Eyedropper directly).
  5. Check `greenflame.json` and arm `Brush` again.
- Expected:
  - Launching Color Picker or Eyedropper in creation mode updates `tools.custom_color` and persists across sessions as before.
  - In Eyedropper mode, the screen displays **undimmed** with committed annotations visible alongside the 8x magnifier loupe, crosshair, and `#RRGGBB` tooltip.
  - Launching Color Picker or Eyedropper from a **selected annotation** applies the chosen color strictly to that annotation (with Undo support) without mutating `tools.custom_color`, `tools.current_color`, or `greenflame.json`.

### GF-MAN-ANN-008 - Tool Size Adjustment And Clamp

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Activate Brush, Highlighter, Line, Arrow, Rectangle, Ellipse, Bubble, and Obfuscate in turn.
  2. Adjust size with mouse wheel and with `Ctrl + =` and `Ctrl + -`.
  3. Attempt to go below the minimum and above the maximum.
  4. Repeat once with Filled Rectangle active.
  5. Repeat once with Filled Ellipse active.
- Expected:
  - Size changes affect Brush, Highlighter, Line, Arrow, outlined Rectangle, outlined Ellipse, Bubble, and Obfuscate.
  - The value clamps at `1..50`.
  - The docked property pill's size readout updates live (no separate transient center size overlay appears over the canvas).
  - With Obfuscate active, `1` produces blur mode and values above `1` produce block pixelation.
  - Filled Rectangle rendering does not depend on stroke width.
  - Filled Ellipse rendering does not depend on stroke width.

### GF-MAN-ANN-009 - Undo Then Switch Freehand Tool Preview

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create a selection and draw a Highlighter stroke.
  2. Press `Ctrl + Z` to undo it.
  3. Activate the Brush tool and start drawing a new stroke.
  4. Repeat the same sequence in reverse: draw with Brush, undo, then start a Highlighter stroke.
- Expected:
  - The undone stroke disappears immediately after undo.
  - Starting the next freehand stroke does not resurrect pixels from the undone stroke.
  - The live preview only shows the stroke currently being drawn.

### GF-MAN-ANN-010 - Highlighter Reversal Preview Matches Final Stroke

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create a selection and activate the Highlighter tool.
  2. Draw quickly in one direction, then reverse sharply and continue the stroke.
  3. Release the mouse and select the finished annotation.
- Expected:
  - The live preview does not leave stray blocks or extra segments from an earlier direction of travel.
  - The committed stroke matches what was shown during the live preview.
  - The selected-annotation marquee encloses all visible highlighter pixels and advances clockwise.

### GF-MAN-ANN-010A - Live Brush And Text Drafts Stay Under The Dim

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create a selection that leaves obvious dimmed desktop visible around it.
  2. Activate the Brush tool, start a stroke inside the selection, and drag the live
     stroke so part of it extends outside the selection before releasing the mouse.
  3. Repeat with the Highlighter tool.
  4. Activate the Text tool, click near a selection edge, and type enough text for the
     live draft to extend into the dimmed area before committing it.
- Expected:
  - While the brush or highlighter gesture is still active, the portion outside the
    selection stays under the dim instead of painting over the obscured region.
  - While the text draft is active, glyphs, selection highlight, and caret stay under
    the dim outside the selection instead of painting over the obscured region.
  - Committing each draft does not change the outside-selection layering; the committed
    result matches the live preview.
- Regression: brush/highlighter strokes and live text drafts previously painted on top
  of the dimmed region until commit.

### GF-MAN-ANN-011 - Text Tool Activation And Style Defaults

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create a selection and activate the Text tool with `T`.
  2. Move the pointer inside the selection, then use the docked creation pill's color dot, `[Font v]` combo box, and size stepper (or wheel / `Ctrl+=` / `Ctrl+-`) before clicking.
  3. Left-click inside the selection to start a text draft.
  4. Verify the initial font, color, and point size match the chosen defaults.
- Expected:
  - The armed Text tool shows an `I-beam` cursor plus an outlined `A` placement preview that tracks the pointer inside the selection and reflects the chosen font family and point size.
  - Left-click inside the selection starts a live text draft at the click point with the Text pill pinned overhead.
  - Pre-draft color, font, and size changes persist to `greenflame.json` (`tools.text.font_family` / `tools.text.current_font`, `tools.text.size`) and apply to the new draft.

### GF-MAN-ANN-015 - Classic Font Combo Box And Live Text Base-Style Editing

- Priority: `P0`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Create a selection, arm `Text`, and click to start a new text draft. Type `"Deploy canary"`.
  2. Inspect the pinned overhead Text pill: `[Color dot] | [Font v] | [− 20 pt +] | [B] [I] [U] [S]`.
  3. Click `[Font v]` to open the font dropdown. Verify the dropdown opens **upward** (away from the text being typed) when the pill sits above the text, and opens **downward** when the text is near the top edge and the pill flips below.
  4. Verify the top 4 entries match the 4 configured `tools.font.*` defaults, followed by a hairline divider and installed Windows fonts sorted A–Z, each rendered in its own typeface.
  5. Hover different fonts and navigate with `Up`/`Down`/`PgUp`/`PgDn`/mouse-wheel; confirm live canvas preview updates without losing typed text or caret position. Press `Esc` to verify the preview reverts cleanly.
  6. Reopen `[Font v]`, type a filter prefix (e.g. `con` for `Consolas`), press `Backspace`, then press `Enter` to commit a system font.
  7. While still typing, change the base color via the pill color dot swatch strip (and once via the right-click radial color wheel), click `+`/`−` (or scroll wheel / `Ctrl+=`/`Ctrl+-`) to adjust point size, and toggle `B`, `I`, `U`, `S` on the pill. Commit with `Enter`.
  8. Double-click the committed text annotation to re-edit it. Change its color, font, and point size via the live pill and commit. Inspect `greenflame.json` and start a brand-new text draft.
  9. Also select the committed text annotation (single click, no live caret) and edit its color, font family, and size from the floating selection edit pill; test `Ctrl+Z` / `Ctrl+Shift+Z`.
- Expected:
  - The font dropdown always opens away from the text when space allows, keeping the live text preview unobstructed.
  - Type-to-filter narrows both configured defaults and installed Windows fonts cleanly; `Esc` reverts hover/keyboard previews without pushing Undo.
  - Changing base color, font, or size during a **new** text draft updates both the draft and creation defaults; changing them during **double-click re-editing** or **selected-object editing** is strictly scoped and never mutates `greenflame.json` or creation defaults.
  - Clicking anywhere on the pill or its popups during live typing never commits or cancels the text draft.

### GF-MAN-ANN-012 - Text Draft Editing, Navigation, And Formatting

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create a selection, activate the Text tool, and start a non-empty text draft.
  2. Enter printable text, then use `Insert` to switch between insert and overwrite mode.
  3. Drag with the mouse to create and adjust a selection.
  4. Exercise caret motion and selection extension with `Ctrl + Arrow`, `Home`, `End`, `PgUp`, and `PgDn`.
  5. Exercise `Ctrl + A`, `Ctrl + C`, `Ctrl + X`, `Ctrl + V`, `Ctrl + Z`, and `Ctrl + Shift + Z`.
  6. Exercise `Ctrl + B`, `Ctrl + I`, `Ctrl + U`, `Alt + Shift + 5`, and `Ctrl + Enter`.
  7. Right-click while actively editing to open the radial color wheel, hover a color for live preview, then dismiss with `Esc`; test mouse wheel and `Ctrl + =` / `Ctrl + -` for live point-size adjustment.
  8. While actively editing, keep moving the mouse over the overlay without pressing a button for a few seconds.
- Expected:
  - `WM_CHAR` entry inserts printable characters at the caret.
  - Insert mode shows a thin caret and overwrite mode shows a block caret.
  - Caret blink timing follows the platform blink setting.
  - The caret keeps blinking at that rate while the mouse moves; it does not freeze shown or hidden.
  - Mouse dragging updates the text selection highlight correctly.
  - Navigation and selection extension follow the expected word, line, and document boundaries.
  - Copy, cut, paste, select-all, and draft-local undo/redo affect only the active draft and do not trigger overlay-global undo/redo.
  - Bold, italic, underline, and strikethrough toggles apply correctly (both via hotkeys and via the live Text pill) and do not insert extra text.
  - `Ctrl + Enter` inserts a newline into the active draft.
  - Right-click opens the radial color wheel for live text color editing, and wheel / `Ctrl + =` / `Ctrl + -` step the draft point size live without losing the caret or typed text.

### GF-MAN-ANN-012A - Shift+Down On Last Line Selects To End

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create a selection, activate the Text tool, and type a multi-line draft (e.g. two lines using `Ctrl + Enter`).
  2. Click to place the caret somewhere in the middle of the last line (not at the end).
  3. Press `Shift + Down`.
- Expected:
  - The selection extends to the very end of the last line (i.e. the entire remaining text on the last line becomes selected).
  - The caret is positioned at the end of the text.
- Regression: previously `Shift + Down` on the last line did not move the caret, so nothing was selected.

### GF-MAN-ANN-013 - Text Draft Commit, Cancel, And Toolbar Interaction

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Start an empty text draft and click outside it inside the selection.
  2. Start a non-empty text draft and click outside it inside the selection.
  3. Start an empty text draft and click a toolbar button.
  4. Start a non-empty text draft and click a toolbar button.
  5. Start a non-empty text draft and press `Enter`.
  6. Start another non-empty text draft and press `Esc`.
- Expected:
  - Clicking outside an empty draft discards it and starts the next draft at the new click point.
  - Clicking outside a non-empty draft commits it and starts the next draft at the new click point.
  - Clicking a toolbar button while editing discards an empty draft or commits a non-empty draft, then applies the button action without starting a new text draft at the button location.
  - `Enter` commits the active draft.
  - `Esc` cancels the active draft and keeps the Text tool armed.

### GF-MAN-ANN-014 - Committed Text Behavior And Output

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create and commit a text annotation.
  2. Return to default mode, select the committed text, move it, and delete it.
  3. With a live draft still visible, save or copy the selection.
- Expected:
  - Committed text annotations can be selected, moved, and deleted, and selection shows a clockwise animated marquee around the text visual bounds.
  - Once selected, dragging from transparent pixels inside the text marquee still moves the whole annotation.
  - Saved or copied output includes committed text annotations.
  - Saved or copied output excludes live draft caret, selection highlight, and other draft chrome.

### GF-MAN-ANN-014A - Committed Text Re-editing Via Double-Click

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create and commit a text annotation with multi-word text (e.g. "hello world").
  2. With no annotation tool active, single-click the annotation to select it.
  3. Hover the cursor over the selected annotation and verify the cursor changes to an I-beam.
  4. Double-click somewhere in the middle of the text (e.g. between "hello" and "world").
  5. Verify the text editing mode is entered with the caret placed near the click position.
  6. Edit the text (add, delete, or replace characters) and commit by clicking outside.
  7. Verify the annotation now shows the updated text and undo restores the previous text.
  8. Undo again to verify the original create is also undone.
  9. Create a text annotation, then multi-select it together with another annotation.
  10. Double-click the text annotation while in multi-select.
- Expected:
  - The I-beam cursor appears when hovering over the body of a single-selected text annotation (no active tool).
  - Double-clicking a text annotation (selected or unselected) enters text editing mode directly.
  - The text caret appears near the click position; clicking past end-of-line places the caret at the end of that line.
  - Committing the re-edit creates a new undo entry; undoing restores the previous text, and undoing again removes the annotation.
  - Double-clicking a text annotation that is part of a multi-selection does not enter text editing mode.
  - Double-clicking a non-text annotation (line, arrow, rectangle, etc.) does not enter text editing mode.

### GF-MAN-ANN-022 - Spell-Check Squiggles During Text Editing

- Priority: `P1`
- Run on: `ENV-A`

#### Basic spell-check (single language)

- Prerequisite: Set `"spell_check_languages": ["en-US"]` under `tools.text` in the config file. No restart required; the change is picked up automatically within ~400 ms.
- Steps:
  1. Activate the Text tool and click to start a new annotation.
  2. Type a deliberately misspelled word such as `helo wrold`.
  3. Observe the draft annotation while still in editing mode.
  4. Click outside the annotation to commit it.
  5. Inspect the saved or copied output.
  6. Re-open the config, set `"spell_check_languages": []` (empty array), and save.
  7. Repeat steps 1–3.
- Expected:
  - While editing (step 3): red squiggly underlines appear under each misspelled word.
  - After committing (step 4): squiggles are no longer visible on the overlay.
  - In saved/copied output (step 5): no squiggles appear in the image.
  - With no language configured (step 7): no squiggles appear at all.

#### Multi-language intersection

- Prerequisite: Set `"spell_check_languages": ["en-US", "fr-CA"]`.
- Steps:
  1. Activate the Text tool and type a sentence mixing English and French words, e.g. `helo bonjour wrold monde`.
  2. Observe squiggles while still in editing mode.
- Expected:
  - Words that are valid in **either** language (e.g. `bonjour`, `monde`) show no squiggle.
  - Words that are wrong in **all** configured languages (e.g. `helo`, `wrold`) show red squiggles.

#### Hot-reload of languages while app is running

- Steps:
  1. Set `"spell_check_languages": ["en-US"]`, save. Confirm squiggles appear for misspelled English words.
  2. While the app is running, change the config to `"spell_check_languages": ["fr-CA"]` and save.
  3. Wait ~400 ms (no restart), then open a text annotation.
  4. Type a word that is misspelled in French but valid in English (or vice versa).
- Expected: The active language changes without restarting. Squiggle behavior reflects the new language immediately.

#### Invalid language warning

- Steps:
  1. Set `"spell_check_languages": ["xx-XX"]` (unsupported tag) and save while the app is running.
  2. Observe the tray icon area.
  3. Also test at startup: set the same config and launch the app fresh.
- Expected:
  - A tray balloon warning appears identifying the unsupported language tag (e.g. `'xx-XX'`).
  - No crash occurs; spell checking silently does nothing for the unsupported language.
  - The warning also appears shortly after launch when an unsupported language is already in the config.

### GF-MAN-ANN-016 - Direct Endpoint Arrowhead Caps And Selected Annotation Property Editing

- Priority: `P0`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Create a selection and draw one plain `Line`, one `Outlined Rectangle`, one `Outlined Ellipse`, and one `Obfuscate` (pixelate).
  2. Disarm the active tool and select the `Line`.
  3. Observe the two circular endpoint arrowhead cap badges offset outward along the line tangent beyond both endpoint handles. Hover each cap and verify the hand cursor and highlight.
  4. Click the `End` cap, then the `Start` cap, then click `End` again; confirm the line's arrowheads and the floating pill's `─ / → / ← / ↔` chips stay in sync.
  5. Drag an endpoint of the line near a monitor/desktop edge and verify the cap stays clamped on-screen without overlapping the endpoint drag handle.
  6. Select the `Outlined Rectangle` and toggle `Outline` ↔ `Filled` on the floating pill; repeat for `Ellipse`. Verify the size stepper hides when filled and returns when outlined.
  7. Select the `Obfuscate` annotation and toggle `Blur` ↔ `Pixelate` on the floating pill; verify its raster updates immediately (including reactive recomputation when another annotation underneath changes color/width).
  8. Press `Ctrl+Z` / `Ctrl+Shift+Z` after each edit and verify `greenflame.json` tool defaults were not modified.
  9. With an annotation selected, press `B`, `R`, `Shift+R`, `E`, `Shift+E`, `L`, `A`, `O`, `T`, or `N` and verify each hotkey deselects and arms that creation tool rather than mutating the selected annotation.
- Expected:
  - Clicking either direct endpoint cap toggles that specific endpoint's arrowhead immediately with Undo/Redo support, while dragging the inner square endpoint handle still moves the endpoint normally.
  - Toggling `Outline` ↔ `Filled` on Rectangle/Ellipse, `Blur` ↔ `Pixelate` on Obfuscate, and arrowheads/opacity/color/size on selected annotations all update live, support atomic Undo/Redo, and never alter persisted `greenflame.json` defaults.
  - Tool hotkeys always preserve their invariant meaning: deselect and arm the creation tool.

### GF-MAN-ANN-023 - Direct Scroll And Hotkey Sizing On Selected Annotations

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Start an interactive capture, select a region, and draw a Brush stroke (size 2),
     a Line/Arrow, an Outlined Rectangle, a Filled Rectangle, an Obfuscate box, a Text
     annotation, and a Bubble.
  2. Disarm the active tool so greenflame is in default select/move mode.
  3. Select the Brush stroke and scroll the mouse wheel up 5 ticks (or press `Ctrl+=`
     5 times). Confirm the pill size readout updates live and the stroke widens (with
     no separate transient center size overlay).
  4. Press `Ctrl+Z` once, then `Ctrl+Shift+Z` once.
  5. Arm the Brush tool (`B`) and check its size preview and `%USERPROFILE%\.config\greenflame\greenflame.json`.
  6. Disarm (`B`), select the Text annotation and scroll the wheel up/down; select the
     Obfuscate box and scroll down to `1` (blur) and back up (pixelate); select the
     Filled Rectangle and the Bubble and scroll the wheel.
- Expected:
  - Scrolling or pressing `Ctrl+=`/`Ctrl+-` on a single selected Brush, Highlighter,
    Line/Arrow, Outlined Rectangle/Ellipse, Obfuscate, or Text annotation resizes that
    annotation live and updates the size readout in the floating pill (with no
    separate transient center size overlay).
  - Consecutive scroll ticks within an 800 ms burst coalesce into a single Undo step
    (`Ctrl+Z` reverts all 5 ticks at once; `Ctrl+Shift+Z` restores them).
  - Tool defaults in `greenflame.json` and the Brush tool's active size remain untouched
    (selection edits are strictly scoped).
  - Text resizing recomputes bounds cleanly with no glyph clipping; Obfuscate switches
    smoothly between blur (`1`) and pixelation (`2..50`).
  - Filled Rectangle, Filled Ellipse, Bubble, and multi-selections ignore scroll/`Ctrl+=`
    sizing without altering state.

### GF-MAN-ANN-023 - Line And Arrow Splines Via Magnetic Rail

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Commit a selection, arm the Arrow tool (`A`), draw a straight arrow, and disarm (`Esc`).
  2. Click the arrow to select it; verify only the two hollow square endpoint handles appear at rest.
  3. Hold `Alt` and sweep the cursor along the selected arrow shaft.
  4. While holding `Alt`, press and drag away from the line to insert and pull a bend point.
  5. Repeat `Alt+drag` on another segment and double-click the curve to add a third bend point.
  6. Start another `Alt+drag`, pull away, and press `Esc` before releasing the mouse button.
  7. Hover an interior circular bend point and verify it highlights green; drag it to reshape the spline.
  8. Remove interior points using right-click, `Alt+click`, and double-click until none remain.
  9. Press `Ctrl+Z` to restore the curved arrow, then verify `Ctrl+click` multi-select hides spline handles and `Ctrl+C` / `Ctrl+P` / `Ctrl+S` export the exact curved arrow with aligned arrowheads.
- Expected:
  - Holding `Alt` over the selected line displays a green magnetic `+` preview ring snapped to the curve; releasing `Alt` clears it cleanly with no visual trail.
  - `Alt+drag` inserts and moves a circular bend point in one undo step; `Esc` mid-drag cancels cleanly without leaving an orphan point.
  - Arrowheads align cleanly to the curve ends with no shaft corner poking outside the arrowhead triangle, including on thick strokes and double-headed arrows.
  - Removing the last interior bend point snaps the annotation back to a straight line.
  - Exported, copied, and pinned output matches the live overlay spline pixels.

### GF-MAN-TXT-RTF-001 - Rich Text Copy And Paste Within Greenflame

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Open a text draft and type mixed-style text: some bold, some italic, some plain.
  2. Select the entire text and press Ctrl+C.
  3. Dismiss the draft and open a new text annotation. Press Ctrl+V.
- Expected:
  - The pasted text reproduces the bold, italic, underline, and strikethrough flags exactly.
  - Font face, color, and size are not imported (Greenflame uses its own text style system).

### GF-MAN-TXT-RTF-002 - Rich Text Cut And Paste Within Greenflame

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Open a text draft with mixed-style content (bold, italic, plain).
  2. Select a styled portion and press Ctrl+X.
  3. Verify the cut range is deleted from the source annotation.
  4. Open a new text annotation and press Ctrl+V.
- Expected:
  - The cut range is removed from the source.
  - The pasted text in the new annotation reproduces the original style flags exactly.

### GF-MAN-TXT-RTF-003 - Paste Rich Text From Word Into Greenflame

- Priority: `P1`
- Run on: `ENV-A`
- Setup: Microsoft Word (or another RTF-capable app) available.
- Steps:
  1. In Word, type text with bold, italic, underline, a custom color, and a large font size applied.
  2. Select it and press Ctrl+C.
  3. In Greenflame, open a text annotation draft and press Ctrl+V.
- Expected:
  - Bold, italic, and underline flags are preserved in the pasted runs.
  - Color and font size are stripped; Greenflame renders using its own text color and size.
  - No crash occurs.

### GF-MAN-TXT-RTF-004 - Copy Rich Text From Greenflame And Paste Into Word

- Priority: `P1`
- Run on: `ENV-A`
- Setup: Microsoft Word (or another RTF-capable app) available.
- Steps:
  1. In Greenflame, create a text draft with bold, italic, underline, and strikethrough runs.
  2. Select all and press Ctrl+C.
  3. Paste into Word.
- Expected:
  - Bold, italic, underline, and strikethrough are visible in Word using Word's default font.

### GF-MAN-TXT-RTF-005 - Paste Plain Text From Notepad Into Greenflame

- Priority: `P2`
- Run on: `ENV-A`
- Steps:
  1. Copy plain text from Notepad (no RTF on clipboard).
  2. Open a Greenflame text draft with bold active.
  3. Press Ctrl+V.
- Expected:
  - Text is inserted using the current typing style (bold in this case).
  - No crash occurs.

### GF-MAN-TXT-RTF-006 - Ctrl+C With No Selection Does Not Modify Clipboard

- Priority: `P2`
- Run on: `ENV-A`
- Steps:
  1. Copy some known text to the clipboard from another app.
  2. Open a Greenflame text draft with no selection (cursor only).
  3. Press Ctrl+C.
  4. Paste into Notepad.
- Expected:
  - The clipboard retains the original text from step 1; Greenflame does not overwrite it.

### GF-MAN-TXT-HTML-001 - Paste Bold/Italic/Underline From Chrome Or Edge

- Priority: `P1`
- Run on: `ENV-A`
- Setup: Google Chrome or Microsoft Edge available.
- Steps:
  1. In a Google Doc (via Chrome or Edge), type text with bold, italic, and underline applied to separate words. Select it and press Ctrl+C.
  2. In Greenflame, open a text annotation draft and press Ctrl+V.
- Expected:
  - Bold, italic, and underline flags appear in the pasted runs, matching the source.
  - Font face, size, and color are not imported.
  - No crash occurs.

### GF-MAN-TXT-HTML-002 - Paste Strikethrough From Google Docs

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. In Google Docs, apply strikethrough to a word. Select and copy.
  2. Paste into a Greenflame text annotation.
- Expected:
  - The strikethrough flag is present on the pasted run.

### GF-MAN-TXT-HTML-003 - Paste From Firefox (text/html Fallback)

- Priority: `P2`
- Run on: `ENV-A`
- Setup: Mozilla Firefox available.
- Steps:
  1. In Firefox, select styled text (bold + italic) from any web page and press Ctrl+C.
  2. Paste into a Greenflame text annotation.
- Expected:
  - Bold and italic flags are preserved.
  - No crash occurs.

### GF-MAN-TXT-HTML-004 - HTML Paste Falls Back To Plain Text When No Style Present

- Priority: `P2`
- Run on: `ENV-A`
- Steps:
  1. In a browser, copy plain, unstyled text from a web page.
  2. Paste into a Greenflame text annotation.
- Expected:
  - Text is inserted with the current typing style (no crash, no garbage).

### GF-MAN-TXT-HTML-005 - Copy From Greenflame And Paste Into Google Docs

- Priority: `P1`
- Run on: `ENV-A`
- Setup: Google Docs open in Chrome or Edge.
- Steps:
  1. In Greenflame, create a text annotation with bold, italic, underline, and strikethrough runs.
  2. Select all and press Ctrl+C.
  3. Paste into a Google Doc.
- Expected:
  - Bold, italic, underline, and strikethrough are visible in Google Docs using its default font.
  - No extra formatting (no colored text, no unexpected font size change).

### GF-MAN-TXT-INPUT-001 - AltGr Characters In Overlay Text Tool

- Priority: `P1`
- Run on: `ENV-A`
- Setup: An international keyboard layout that uses `AltGr` (`Right Alt`) for printable characters (for example US-International, German, or French).
- Steps:
  1. Start an interactive capture, create a selection, arm the Text tool, and click to open a text draft.
  2. Type several `AltGr` characters, including combinations whose base keys match editor shortcuts (for example `AltGr + A`, `AltGr + C`, `AltGr + I`, `AltGr + U`, `AltGr + Z` on US-International, or `AltGr + Q` for `@` and `AltGr + E` for `€` on German).
  3. While still in the text draft, verify normal `Left Ctrl + B`, `Left Ctrl + I`, `Left Ctrl + A`, and `Left Ctrl + Z` shortcuts still work.
- Expected:
  - Every `AltGr` combination inserts its expected character into the text draft.
  - `AltGr` combinations do not trigger Ctrl shortcuts (no unintended select-all, copy, italic/underline toggle, paste, or undo).
  - Plain `Ctrl + letter` shortcuts continue to work normally without `AltGr`.

### GF-MAN-TXT-INPUT-002 - Emoji And Surrogate Pair Input In Overlay Text Tool

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Start an interactive capture, create a selection, arm the Text tool, and open a text draft.
  2. Type `a`, press `Win + .` to open the Windows emoji picker, insert a supplementary-plane emoji (for example `😀`), and type `b`.
  3. Move the caret across the emoji with `Left` and `Right` arrow keys.
  4. Select the emoji with `Shift + Left` and `Shift + Right`, then copy and paste it.
  5. Place the caret after the emoji and press `Backspace` once; undo with `Ctrl + Z`, then place the caret before the emoji and press `Delete` once.
  6. Commit the annotation with `Enter` and verify the rendered result.
- Expected:
  - The emoji renders cleanly as a single character between `a` and `b` with no replacement boxes or garbled halves.
  - `Left`, `Right`, `Shift + Left`, and `Shift + Right` step over the entire emoji atomically without splitting its UTF-16 surrogate pair.
  - A single `Backspace` or `Delete` removes the entire emoji at once.
  - Committing renders the emoji cleanly in the final annotation.

## Output, Clipboard, And Notifications

### GF-MAN-OUT-001 - Copy Selection To Clipboard

- Priority: `P0`
- Run on: `ENV-A`
- Steps:
  1. Create a selection and add at least one annotation, including a highlighter
     stroke over visible text or another detailed background.
  2. Press `Ctrl + C`.
  3. Paste into Paint.
- Expected:
  - The overlay closes after copy.
  - The pasted image contains the selected crop plus committed annotations.
  - Diagonal and curved annotation edges remain anti-aliased in the pasted image and match the live overlay appearance.
  - Highlighter annotations remain semi-transparent in the pasted image and preserve the marker-like darkening effect over the captured content.
  - Highlighter edges remain anti-aliased in the pasted image.
  - Overlay chrome, labels, toolbar, help, and selection wheel are absent from the pasted image.

### GF-MAN-OUT-002 - Direct Save

- Priority: `P0`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Set `default_save_dir` to a scratch folder that does not already exist.
  2. Create a selection and press `Ctrl + S`.
  3. Click the file path in the success toast.
- Expected:
  - The default save directory is created automatically.
  - A file is saved using the configured default format.
  - The overlay closes after save.
  - The saved image preserves the live overlay's anti-aliased rendering for brush, line, arrow, ellipse, and filled ellipse annotations.
  - The success toast shows the saved filename and a thumbnail.
  - Clicking the toast path opens Explorer with the file selected.
  - On `ENV-B`, the toast appears on the monitor containing the pointer.

### GF-MAN-OUT-003 - Save As

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create a selection and press `Ctrl + Shift + S`.
  2. Cancel the dialog once.
  3. Save as `PNG`, `JPEG`, and `BMP` across repeated runs.
  4. Save once to a non-default folder, then reopen Save As.
- Expected:
  - Cancel leaves the overlay open.
  - Each supported format saves successfully and opens correctly in Windows.
  - Each saved format preserves the same anti-aliased annotation rendering seen in the live overlay.
  - The next Save As session starts in the last folder used for Save As.

### GF-MAN-OUT-004 - Save-And-Copy-File Variants

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Use `Ctrl + Alt + S`.
  2. Paste into an empty Explorer folder or onto the desktop.
  3. Repeat with `Ctrl + Shift + Alt + S`.
- Expected:
  - The file is saved successfully.
  - The clipboard contains a file-drop copy of the saved file, not image pixels.
  - The success message mentions that the file was copied to the clipboard.

### GF-MAN-OUT-005 - Output Cropping And Annotation Intersection

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Create a selection.
  2. Draw annotations that extend both inside and outside the selected bounds.
  3. Save or copy the result.
- Expected:
  - Only the pixels inside the final selection appear in the output.
  - Annotation pixels intersecting the selection are included.
  - Annotation pixels outside the selection are excluded.
  - Overlay UI chrome is never present in the output.

### GF-MAN-OUT-006 - Ctrl Window Export Includes Off-Screen Pixels

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Use interactive `Ctrl` window selection on a target that extends slightly off-screen and add visible annotations near the visible edge.
  2. Save once, copy once, and pin once.
  3. Repeat with the same selection after manually moving it.
  4. Repeat with the same selection after manually resizing it.
- Expected:
  - Before any manual move or resize, save/copy/pin include the full captured window pixels, including the off-screen portion.
  - The visible annotations appear at the correct offset inside the full exported image.
  - After a manual move or resize, the selection falls back to ordinary region semantics and subsequent save/copy/pin use only the reshaped visible region.

### GF-MAN-OUT-007 - Copy Fails Loudly When The Clipboard Is Held

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Hold the clipboard open from another process (for example a small script that
     calls `OpenClipboard` and does not close it).
  2. Create a selection with an annotation and press `Ctrl + C`.
  3. Repeat with a tray copy hotkey (`Ctrl + Prt Scrn`).
- Expected:
  - A warning box ("Failed to copy the selection to the clipboard.") shows, and the
    overlay closes after it is dismissed.
  - No "copied" balloon appears.
  - The tray hotkey copy shows a warning balloon even with balloons turned off.

### GF-MAN-OUT-008 - Save Fails Loudly When The Folder Is Unwritable

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Make the default save folder unwritable (read-only folder or a deny-write ACL).
  2. Create a selection and press `Ctrl + S`.
  3. Repeat with `Ctrl + Shift + S` and choose a file in the same folder.
- Expected:
  - A warning box ("Failed to save the selection.") shows for each attempt.
  - `Ctrl + S` closes the overlay after the box; `Ctrl + Shift + S` leaves the
    overlay open so another place can be chosen.
  - No "Saved" balloon appears and no zero-byte or partial file is left behind.
  - The overwrite check below needs a write that fails partway, which a read-only
    folder does not give: put a large image on a small, nearly full volume (a small
    VHD, or a USB stick topped up with a filler file), then Save As over that image
    with a capture too big for the free space. The old file must be intact and no
    `gfXXXX.tmp` file may be left in the folder.

### GF-MAN-OUT-009 - Path Copy Failure After A Successful Save

- Priority: `P2`
- Run on: `ENV-A`
- Steps:
  1. Turn balloons off in the config.
  2. Hold the clipboard open from another process.
  3. Create a selection and press `Ctrl + Alt + S`, then repeat with
     `Ctrl + Shift + Alt + S`.
- Expected:
  - The image is saved.
  - A warning balloon says the file was saved but its path could not be copied, even
    with balloons off.

## Config And Persistence

### GF-MAN-TOAST-001 - Close Button and Escape Dismissal

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B` (repeat on each monitor at its configured DPI).
- Steps:
  1. Focus another application, then trigger a success, warning, or error toast.
  2. Verify the toast does not steal keyboard focus; click its top-right ×.
  3. Trigger another toast, click its body or title, and press Esc.
  4. Trigger another toast, click it, then click another application and press Esc.
  5. Hover a toast for more than five seconds, leave it, and wait five seconds.
  6. Dismiss while hovering, then trigger another toast with the pointer elsewhere.
  7. Repeat with a saved-image thumbnail and file link, then a config-error file link.
     Click each link and verify its existing Explorer/open-file action.
  8. After selecting a toast, invoke the tray menu's current-window capture.
  9. Move the pointer between monitors of different DPI between consecutive toasts,
     both while the previous toast is visible and after dismissal. Repeat × and Esc.
  10. Hover the X, hold the left button, drag outside the button, drag back inside,
      then release. Repeat but release outside, including over the file link.
  11. Hold the X and press Esc; show another toast. Also cancel a press by switching
      applications while holding the button, return to the toast, and release over
      its file link; verify that the cancelled click does not open the link.
- Expected:
  - Every severity has a visible × clear of the title, with aligned hit bounds.
    The X is painted with two diagonal lines (no font glyph), matching the
    checkmark's 10-DIP span and 2-DIP stroke inside a 28-DIP click target.
  - × and Esc dismiss the toast without launching its file action or exiting the app.
  - Esc only dismisses the toast when it has keyboard focus.
  - Hover pauses timeout; leaving restarts it. Reused toasts time out normally.
  - Links and thumbnails retain their layout and existing behavior.
  - Current-window capture targets the previous application, never the toast.
  - The whole popup and × remain visible and correctly scaled after monitor changes.
  - The X gets a light gray background on hover and a darker one while pressed.
    Dragging outside removes the highlight; dragging back restores the pressed state.
  - Only a press started on the X and released on it dismisses the toast. Releasing
    outside cancels without triggering a file link; holding never times out the toast.
  - Escape, capture loss, and reuse leave no stuck pressed state or mouse capture.

### GF-MAN-CFG-001 - Success Toast Suppression

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Set `[ui] show_balloons=false`.
  2. Relaunch Greenflame.
  3. Perform a successful save or copy.
  4. Trigger a warning condition such as last-region recapture with no previous capture.
- Expected:
  - Success toasts are suppressed.
  - Warning toasts still appear.

### GF-MAN-CFG-002 - Selection Label Visibility Toggles

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Disable `show_selection_size_side_labels` and relaunch.
  2. Make a selection.
  3. Re-enable side labels, disable `show_selection_size_center_label`, and relaunch.
  4. Make a selection again.
- Expected:
  - Side labels disappear only when their setting is disabled.
  - The center label disappears only when its setting is disabled.
  - Selection behavior itself is unchanged.

### GF-MAN-CFG-003 - Legacy Tool Size Overlay Key Accepted Silently

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Add `"tool_size_overlay_duration_ms": 1200` under `"ui"` in `greenflame.json`.
  2. Reload config or launch greenflame, create a selection, arm `Brush`, and adjust width with mouse wheel and `Ctrl+=`/`Ctrl+-`.
  3. Trigger a config save (e.g. change brush width and wait 500 ms) and inspect `greenflame.json`.
- Expected:
  - No config warning or parse error appears for the legacy key.
  - Adjusting tool size updates the cursor preview and docked pill size readout with no transient center size overlay.
  - Subsequent config saves omit the retired `ui.tool_size_overlay_duration_ms` key.

### GF-MAN-CFG-004 - Size Coalescing Resets On Draw Or Tool Switch

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create a selection, draw a `Brush` stroke, disarm `Brush`, and select the stroke.
  2. Scroll up 3 ticks, wait `> 1 s`, then scroll up 3 more ticks.
  3. Press `Ctrl+Z` once.
- Expected:
  - Only the second burst of 3 ticks is undone; the first burst remains as its own Undo step.

### GF-MAN-CFG-005 - Per-Tool Size Step Persistence

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Start a capture and set distinct non-default size steps for Brush, Highlighter,
     Line, Arrow, Rectangle, Bubble, Obfuscate, and Text.
  2. Switch back through those tools during the same capture and note the displayed
     size step and visible preview size for each one.
  3. Close the overlay and exit the app.
  4. Relaunch Greenflame, start a fresh capture, and revisit the same tools.
- Expected:
  - Each tool keeps its own independent size step instead of reusing one shared value.
  - Switching tools within the same session restores that tool's last-used size step immediately.
  - After relaunch, each tool restores the same size step it had before exit.
  - Obfuscate restores its previous `block_size`, including blur mode when it was left at `1`.
  - Filled Rectangle still ignores size stepping.

### GF-MAN-CFG-006 - Tool Color Persistence

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Change the brush color slot and the highlighter color slot.
  2. Close the overlay and exit the app.
  3. Relaunch and start a fresh capture.
  4. Open the brush selection wheel and then the highlighter selection wheel.
- Expected:
  - The previously chosen brush color slot is restored.
  - The previously chosen highlighter color slot is restored.
  - Custom brush and highlighter palette colors appear in their configured wheel
    slots.

### GF-MAN-CFG-007 - Highlighter Straighten Config Behavior

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Set `tools.highlighter.pause_straighten_ms=0` and relaunch Greenflame.
  2. Start a capture and draw a highlighter stroke while moving continuously.
  3. Set `tools.highlighter.pause_straighten_ms=800` and relaunch.
  4. Draw one continuously moving stroke and one stroke where the pointer pauses long
     enough to trigger straighten.
- Expected:
  - With `pause_straighten_ms=0`, each highlighter stroke starts as a straight bar immediately.
  - With a non-zero value, a continuously moving stroke remains freehand until the pause threshold is met.
  - After the pause threshold is met, the stroke snaps to a straight bar and continues tracking the cursor endpoint until release.

### GF-MAN-CFG-007A - Freehand Smoothing Config Behavior

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Set `tools.brush.smoothing_mode="off"` and
     `tools.highlighter.smoothing_mode="off"`, then relaunch Greenflame.
  2. Start a capture and draw one deliberately jagged brush stroke and one
     deliberately jagged freehand highlighter stroke.
  3. Set `tools.brush.smoothing_mode="smooth"` and
     `tools.highlighter.smoothing_mode="smooth"`, then relaunch Greenflame.
  4. Draw comparable brush and freehand highlighter strokes over detailed content.
  5. While drawing with smoothing enabled, watch the live stroke tip near the
     cursor.
  6. Draw a single long freehand highlighter stroke across much of the selection
     and keep moving continuously for several seconds.
  7. With `tools.highlighter.pause_straighten_ms` left enabled, draw another
     highlighter stroke that pauses long enough to straighten.
- Expected:
  - With both smoothing modes set to `off`, both committed strokes preserve the
    current raw freehand path shape.
  - With Brush smoothing set to `smooth`, the committed brush stroke looks visibly
    cleaner while still following the intended path endpoints.
  - With Highlighter smoothing set to `smooth`, the committed freehand highlighter
    stroke looks cleaner without obvious relocation or multiply-dark seams.
  - During the live smoothed preview, the stroke body looks cleaned up while the tip
    stays attached to the cursor instead of lagging behind it.
  - During a long live highlighter preview, the older body stays visually uniform
    instead of growing darker or seamier as the stroke extends, and responsiveness
    does not visibly degrade just because the stroke is longer.
  - Releasing that long highlighter stroke returns control promptly; the overlay does
    not sit unresponsive for multiple seconds while the committed annotation redraws.
  - A straightened highlighter stroke still commits as the same explicit straight bar
    shape rather than being reinterpreted as a smoothed freehand path.

### GF-MAN-CFG-008 - Text Size Step Persistence

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Start a capture, activate the Text tool, and set a non-default text size step
     before drafting.
  2. Cancel or finish the capture, then exit Greenflame.
  3. Relaunch Greenflame, start a fresh capture, activate the Text tool, and start a new draft.
- Expected:
  - The chosen text size step persists after closing and reopening the app.
  - The new draft starts with the previously chosen mapped point size.

### GF-MAN-CFG-009 - CLI Padding Color Config

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Set `save.padding_color` to a non-default value such as `#ffffff`.
  2. Run `greenflame.exe --desktop --padding 12 --output <file>`.
  3. Inspect the outer padding in the saved image.
  4. Change `save.padding_color` back to `#000000` and repeat.
- Expected:
  - The saved image uses the configured `save.padding_color` when `--padding` is present.
  - Changing `save.padding_color` changes the rendered padding on the next CLI capture.

### GF-MAN-CFG-010 - Invalid Config Startup Warning And Editor Link

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Exit Greenflame.
  2. Edit `%USERPROFILE%\.config\greenflame\greenflame.json` so it contains invalid JSON, for example a missing comma between two top-level properties.
  3. Launch `greenflame.exe`.
  4. Observe the tray toast.
  5. Click the config-file path shown in the toast.
- Expected:
  - An error toast appears on startup even if success toasts are disabled.
  - The toast presents the error in this order: a short summary, the parser or validation detail when available, the clickable config-file path, then the consequence text.
  - The consequence text explains that defaults or partial settings are being used, the file will not be saved while invalid, and transient changes may be lost after a valid reload.
  - When available, the detail block includes the parser or validation detail and line/column.
  - Clicking the path opens `%USERPROFILE%\.config\greenflame\greenflame.json` in the same editor/open flow used by `Open config file...`.

### GF-MAN-CFG-011 - Invalid Config Reload Warning And Save Suppression

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Launch Greenflame with a valid config file.
  2. While the tray app is running, edit `%USERPROFILE%\.config\greenflame\greenflame.json` and introduce an invalid syntax or schema error.
  3. Wait for the file watcher reload.
  4. Make a persisted config change from the UI, such as changing a tool size or current color.
  5. Exit Greenflame.
  6. Inspect the config file on disk.
  7. Fix the config file so it becomes valid again, with an intentionally different persisted value from the transient change made in step 4.
  8. Relaunch Greenflame or wait for the live reload.
- Expected:
  - The tray app shows the same error toast when the watched file becomes invalid.
  - The invalid file is not overwritten by the transient UI change made while the file is broken.
  - When the file becomes valid again, the tray app shows a short info toast that config persistence is active again, with no file link.
  - After the file is fixed, the valid on-disk config reloads and wins over the transient in-memory change from step 4.

## Mixed-DPI And Multi-Monitor

### GF-MAN-DPI-001 - Mixed-DPI Pointer Alignment

- Priority: `P0`
- Run on: `ENV-B`
- Steps:
  1. Start interactive capture on each monitor.
  2. Move the cursor slowly across the overlay.
  3. Create, move, and resize selections.
  4. Draw annotations and hover resize handles.
  5. Create a pinned image and move or zoom it across the same mixed-DPI boundary.
- Expected:
  - Crosshair, handles, toolbar hit-testing, cursor previews, and selection wheel stay under the pointer.
  - Pinned-image dragging, zooming, and context-menu activation stay under the pointer.
  - No visual offset appears when crossing monitors with different DPI.

### GF-MAN-DPI-002 - Cross-Monitor Selection And Save

- Priority: `P1`
- Run on: `ENV-B`
- Steps:
  1. Create a selection spanning a monitor boundary.
  2. Ensure part of the selection sits on a monitor with negative virtual coordinates.
  3. Add at least one annotation that crosses the boundary, including an obfuscate if practical.
  4. Save or copy the result.
- Expected:
  - The saved image dimensions match the visible selection.
  - No seam, jump, or clipping appears at the monitor boundary.
  - Annotations, obfuscate content, and selection handles remain aligned across the full selection.

### GF-MAN-DPI-003 - Non-Primary Monitor Quick Select And Hotkeys

- Priority: `P1`
- Run on: `ENV-B`
- Steps:
  1. Place a test window on the non-primary monitor.
  2. Use `Ctrl`-click and `Shift`-click quick-select on that monitor.
  3. Use `Ctrl + Prt Scrn` and `Shift + Prt Scrn` while the target is on that monitor.
- Expected:
  - Window and monitor selection target the correct non-primary monitor content.
  - Clipboard output matches the actual target, not the primary monitor.

### GF-MAN-DPI-004 - Per-Monitor Overlay Windows On Mixed DPI

- Priority: `P1`
- Run on: `ENV-B`
- Setup:
  1. Set one monitor left of the primary to 150% and the others to 100%. Keep the left
     monitor's top offset from the primary's, so the desktop has an uncovered strip.
  2. Confirm the monitor rects with `greenflame_render_bench.exe --list-adapters`.
  3. Restart Greenflame, with `ui.overlay_window_per_monitor` on (the default).
  4. Optional second pass: the primary at 125%.
- Steps:
  1. Open the overlay with the cursor on each monitor.
  2. Drag a selection across every boundary; draw a brush, a highlighter and a text
     annotation across the 150% / 100% boundary.
  3. Save the whole desktop (Ctrl+Shift click) and a cross-boundary selection.
  4. Re-run `GF-MAN-DPI-001` to `GF-MAN-DPI-003`.
- Expected:
  - Every monitor is covered exactly; no seam, offset, gap or scaling at any boundary.
  - With a debug-log build, the `Overlay session` line says `mode=per-monitor` with
    no fallback.
  - The saved images match the visible selection.

## Per-Monitor Overlay Windows

The overlay opens one window per monitor (`ui.overlay_window_per_monitor`, default
`true`). Run each case in per-monitor mode, and in span mode (setting `false`) where
it says so, to tell new problems from old ones. A debug-log build
(`GREENFLAME_ENABLE_DEBUG_LOG`) writes an `Overlay session` line per open (mode,
adapter, window rects, fallback reason) and a `frames` line per press-to-release
gesture to `%TEMP%\greenflame-debug.log`.

### GF-MAN-PMW-001 - Open On Each Monitor

- Priority: `P1`
- Run on: `ENV-B`, or any desk with two or more monitors
- Steps:
  1. Open the overlay with the cursor on each monitor in turn; close it with Escape.
- Expected:
  - Every monitor is covered; no black flash on open or close, and no refresh, HDR or
    G-SYNC mode switch on any panel.
  - Keys work at once (Escape closes).

### GF-MAN-PMW-002 - Selection Drags Across Boundaries

- Priority: `P1`
- Steps:
  1. Drag selections across every monitor boundary in both directions, starting on a
     monitor at negative x, and one across all monitors.
  2. Resize and move a selection across a boundary.
- Expected:
  - Border, dim, handles and labels show no seam at the boundaries.

### GF-MAN-PMW-003 - Every Tool Across Each Boundary

- Priority: `P1`
- Steps:
  1. Across each boundary draw: brush, highlighter (and a straightened highlighter),
     line, arrow, rectangle, ellipse, obfuscate, text and bubble.
  2. Draw long looping brush and highlighter strokes across a boundary between
     monitors driven by different GPUs, if the desk has them.
  3. Press and release Shift, Ctrl, Alt and Escape mid-gesture with the cursor on
     another monitor than where the gesture started.
- Expected:
  - No seam or doubled pixels; committed annotations match the preview.

### GF-MAN-PMW-004 - Keyboard After A Click On Another Monitor

- Priority: `P1`
- Steps:
  1. Click a monitor other than the one the overlay opened on, then type text and use
     Ctrl+Z, Ctrl+K, Ctrl+H, the tool keys and the Tab wheel.
  2. Repeat after a click on each monitor.
- Expected:
  - Keys always act; the window under the clicks never takes the focus away.

### GF-MAN-PMW-005 - Alt-Tab And Start

- Priority: `P1`
- Steps:
  1. Alt-Tab away while the overlay is open, then come back by Alt-Tab, and by a
     click on each monitor.
  2. Open and close the Start menu.
- Expected:
  - The overlay is back on top on every monitor, and the keys work.
  - Alt-Tab shows one overlay entry.

### GF-MAN-PMW-006 - Fast Second Click Across A Boundary

- Priority: `P2`
- Steps:
  1. With a tool armed, click twice quickly on one monitor, then twice 1-2 px apart
     across a boundary.
  2. Double-click a text annotation on a monitor other than the primary to re-edit
     it.
- Expected:
  - A second click starts a new stroke; no stuck drag; re-edit works.

### GF-MAN-PMW-007 - Lost Mouse Capture Closes The Overlay

- Priority: `P1`
- Run in: per-monitor and span
- Steps:
  1. Hold the button mid-drag (selection drag, brush stroke, text drag-selection) and
     trigger in turn: Win+L then unlock; a UAC prompt (from a delayed elevated
     command); Ctrl+Alt+Del then Escape; Alt+Tab with the button held.
- Expected:
  - The overlay closes, a balloon says the capture was cancelled, nothing is saved or
    left behind, and the next open works.

### GF-MAN-PMW-008 - Save As And The Pin-Failure Box

- Priority: `P1`
- Steps:
  1. Open Save As (Ctrl+Shift+S). While it is up, click on every other monitor.
  2. Cancel, then save for real.
  3. If a pin failure can be forced, check the message box the same way.
  4. Open Save As again. While it is up, change one monitor's resolution.
  5. Open Save As again, type the name of an existing file and press Save, so the
     overwrite prompt shows. While the prompt is up, change one monitor's resolution,
     then answer Yes.
  6. Open Save As again and choose tray Exit while it is up. Repeat with the
     overwrite prompt up. Afterwards, check that no `greenflame.exe` stays in Task
     Manager.
- Expected:
  - Steps 1-3: the dialogs open on the monitor where the overlay opened; clicks
    elsewhere do nothing; Cancel returns to a working overlay; the save completes.
  - Step 4: Save As closes, nothing is saved, the overlay closes with its "Capture
    cancelled" balloon, and the next open works.
  - Step 5: the overwrite prompt ignores the close request, so the overlay waits for
    the answer. After Yes nothing is saved (the existing file is unchanged), then the
    overlay closes with its balloon.
  - Step 6: Save As closes, nothing is saved, and Greenflame exits. With the
    overwrite prompt up, Greenflame waits for the answer; after it, nothing is saved
    and Greenflame exits. Either way no `greenflame.exe` remains in Task Manager.

### GF-MAN-PMW-009 - Panels And Widgets At Edges

- Priority: `P1`
- Steps:
  1. Open help and the obfuscate warning on each monitor, at edges and corners.
  2. Place selections so the toolbar sits at each monitor edge, and one crossing a
     boundary.
  3. Move the magnifier and coordinate tooltip along every monitor edge and corner,
     including the corners of a monitor offset from its neighbours.
  4. Open the color wheel straddling a boundary.
- Expected:
  - Panels, toolbar, magnifier and tooltip stay inside one monitor; the wheel shows
    both halves with no seam.

### GF-MAN-PMW-010 - Window Capture And Snapping

- Priority: `P1`
- Steps:
  1. Ctrl-click a window on each monitor, one spanning two monitors and one partly
     off-screen. Shift-click each monitor; Ctrl+Shift for the whole desktop.
  2. Check snapping on each monitor and across boundaries; hold Alt to turn it off.
- Expected:
  - Ctrl-click picks the real window under the cursor on every monitor, never an
    overlay window; snapping works as in span mode.

### GF-MAN-PMW-011 - Taskbars And Topmost Windows

- Priority: `P2`
- Run in: per-monitor and span (compare)
- Steps:
  1. Taskbars on all displays, with auto-hide on and off.
  2. Open with a fullscreen app on another monitor as the last foreground window.
  3. Keep Task Manager "always on top" on each monitor in turn.
  4. Let a notification arrive while the overlay is open.
  5. Recheck after clicks on each monitor and after Alt-Tab back.
- Expected:
  - Same stacking as span mode; the overlay covers the taskbars.

### GF-MAN-PMW-012 - Virtual Desktops

- Priority: `P2`
- Steps:
  1. Open on virtual desktop 2; press Win+Ctrl+Left, then Win+Ctrl+Right.
- Expected:
  - All overlay windows move with the desktop and come back together.

### GF-MAN-PMW-013 - Display Change Closes The Overlay

- Priority: `P1`
- Run in: per-monitor and span
- Steps:
  1. While open, unplug an external monitor, or change one monitor's resolution.
  2. If available, change a refresh rate only (no layout change).
- Expected:
  - Step 1: the overlay closes with a balloon, nothing is left behind, the next open
    works.
  - Step 2: the overlay stays open.

### GF-MAN-PMW-014 - Forced Device Loss And Frame-Wait Timeouts

- Priority: `P1`
- Run on: a debug or debug-log build; per-monitor and span
- Steps:
  1. Mid-gesture on each monitor press Ctrl+Shift+Alt+F11 (the next paint reports a
     lost device).
  2. Reopen; mid-gesture press Ctrl+Shift+Alt+F12 (the next paints time out).
- Expected:
  - The overlay closes with a balloon each time, nothing is left behind, and the next
    open works.

### GF-MAN-PMW-015 - Forced Span Fallback

- Priority: `P2`
- Run on: a debug or debug-log build
- Steps:
  1. Start Greenflame with `GREENFLAME_FORCE_SPAN_FALLBACK=1` in its environment and
     open the overlay.
- Expected:
  - The overlay works as one window over the desktop; the debug log's
    `Overlay session` line names the fallback reason; the next open is clean.

### GF-MAN-PMW-016 - Config Switch

- Priority: `P2`
- Steps:
  1. Set `ui.overlay_window_per_monitor` to `false` while the overlay is open; finish
     the capture; open again. Set it back to `true`; open again.
- Expected:
  - The change applies at the next open only; span mode looks as before.

### GF-MAN-PMW-017 - Capture Identity Between Modes

- Priority: `P1`
- Steps:
  1. Park the cursor in the same corner before each open. Do each pair (span, then
     per-monitor) within one minute so the taskbar clock does not change.
  2. Save as `.bmp`: the whole desktop; a cross-monitor selection from a monitor at
     negative x; Ctrl-click on a window on a non-primary monitor and on one spanning
     two monitors; Shift-click on each monitor; an annotated cross-boundary selection
     (one pair with the captured cursor on); a copy pasted into Paint and saved.
  3. Compare each pair: `greenflame_render_bench.exe --diff span.bmp per.bmp`.
  4. Pin each kind once; right after closing, use the whole-desktop hotkey.
- Expected:
  - Each pair differs by 0 pixels (hand-drawn annotations aside, say so).
  - Pins land at the selection's screen rect; the hotkey copies the whole desktop.

### GF-MAN-PMW-018 - Performance

- Priority: `P2`
- Steps:
  1. Run `GF-MAN-PERF-001`, with the present probe at `--passes 1`, `3` and `6`,
     twice each.
  2. In a debug-log build, draw long strokes and drag selections across monitors in
     both modes; read the `frames` lines.
  3. Draw the heaviest gestures across all monitors: a long looping highlighter, a
     large obfuscate drag.
- Expected:
  - The probe's `per-monitor-shared` beats `span` at every pass count and holds 30
    fps or better (p50 33.3 ms, p95 at or under about 34 ms); the `frames` lines
    agree.
  - No gesture closes the overlay (no frame-wait timeout streak).

### GF-MAN-PMW-019 - Close Paths

- Priority: `P1`
- Steps:
  1. Close by each path: Escape; Alt+F4 with the cursor on another monitor; save;
     copy; pin; Save As then Cancel then Escape; tray Exit while open.
- Expected:
  - Every overlay window disappears at once; the next open works.

### GF-MAN-PMW-020 - Re-run Existing Cases In Both Modes

- Priority: `P1`
- Steps:
  1. Run `GF-MAN-DPI-001` to `GF-MAN-DPI-003`, `GF-MAN-SEL-004`, `GF-MAN-SEL-006`,
     `GF-MAN-UI-001` to `GF-MAN-UI-004`, `GF-MAN-OUT-001` to `GF-MAN-OUT-006`,
     `GF-MAN-PIN-005` and `GF-MAN-CURSOR-003` in per-monitor and span mode.
- Expected:
  - Same results in both modes.

### GF-MAN-PMW-021 - No False Closes While Locked Or Asleep

- Priority: `P1`
- Run on: a debug-log build (to read the log), per-monitor and span
- Steps:
  1. Open the overlay, select a region and start a text annotation so the caret
     blinks. Leave the mouse alone.
  2. Press Win+L, wait 10 s, unlock.
  3. Repeat, letting the displays go to sleep (or turning them off), then wake them.
- Expected:
  - The overlay is still open with the text edit active, and painting resumes.
  - The log shows no frame-wait timeout streak. While the session is locked or the
    display is off the overlay does not paint at all, so no frame waits time out.

### GF-MAN-PERF-001 - Overlay Frame Cost And Present Floor

- Priority: `P2`
- Run on: `ENV-B`, on the slowest multi-monitor desk available. Run it when a change
  touches overlay painting, the overlay window or its swap chain.
- Steps:
  1. Build `x64-release-pdb`. Close other GPU-heavy apps. Note the power source and the
     GPU state.
  2. Run `greenflame_render_bench.exe --probe-present` and again with `--passes 3`.
     Topmost windows cover the monitors for a few seconds each.
  3. Run `greenflame_render_bench.exe --layout current --scenario all --repeat 3`.
  4. Start `greenflame.exe`, drag a selection across every monitor, then draw a long
     Brush and a long Highlighter stroke over a selection that spans two monitors.
- Expected:
  - Every run exits with code 0, and both probe arrangements report an fps.
  - Record each scenario's verdict and median frame p95, and both probe results, in
    the change's notes, next to the same numbers from the base build.
  - The interactive drag and strokes look no worse than on the base build. Until
    in-app frame timing exists, this step is judged by eye.

### GF-MAN-PERF-002 - Moving Annotations Over Obfuscations

- Priority: `P2`
- Run on: `ENV-B`, in a debug-log build (`GREENFLAME_ENABLE_DEBUG_LOG`), on the
  slowest multi-monitor desk available. Run it when a change touches annotation edits,
  obfuscation or the overlay's caches.
- Steps:
  1. Select a region across two monitors. Draw a long Highlighter stroke, three
     obfuscations side by side and a rectangle.
  2. Drag the rectangle under and through the three obfuscations, slowly, then fast.
     Release, then Ctrl+Z and Ctrl+Shift+Z.
  3. Drag one obfuscation over the highlighter and release.
  4. Move and resize the selection itself, then Ctrl+Z.
- Expected:
  - During every drag, each obfuscation only ever shows pixelated content: never the
    clear pixels under it, never a gap. The pixelation follows what moves under it.
  - No trail or ghost of the dragged annotation stays behind; after release the
    frame matches what Save shows.
  - The `frames` lines for the plain rectangle drag show lower intervals than on the
    base build; the drags over obfuscations are no worse.
  - Selection moves, resizes and their undo keep every annotation and obfuscation as
    it was.

## CLI End-To-End

### GF-MAN-CLI-001 - Help And Version

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Run `greenflame.exe --help`.
  2. Run `greenflame.exe --version`.
- Expected:
  - Each command prints the expected text and exits with code `0`.
  - No tray icon remains running after either command.

### GF-MAN-CLI-002 - Region, Monitor, And Desktop Capture Happy Path

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Run `greenflame.exe --region <x,y,w,h> --output <file>`.
  2. On multi-monitor, run `greenflame.exe --monitor <id> --output <file>`.
  3. Run `greenflame.exe --desktop --output <file>`.
- Expected:
  - Each command exits successfully.
  - Each file is created at the requested path.
  - The output images visually match the requested region, monitor, or full virtual desktop.

### GF-MAN-CLI-002A - CLI Captured Cursor Config And Overrides

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Set `capture.include_cursor=false` in the config.
  2. Run `greenflame.exe --desktop --output <file> --overwrite`.
  3. Run `greenflame.exe --desktop --cursor --output <file> --overwrite`.
  4. Set `capture.include_cursor=true` in the config.
  5. Run `greenflame.exe --desktop --output <file> --overwrite`.
  6. Run `greenflame.exe --desktop --no-cursor --output <file> --overwrite`.
- Expected:
  - Live CLI captures use the persisted config value by default.
  - `--cursor` forces inclusion for that invocation only.
  - `--no-cursor` forces exclusion for that invocation only.
  - Neither CLI override changes the saved config file.

### GF-MAN-CLI-003 - Window Capture Success And Common Errors

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Run `greenflame.exe --window "<unique-title>" --output <file>` against one visible window.
  2. Create one window titled exactly `Codex` and another whose title merely contains `Codex`, then run `greenflame.exe --window "Codex" --output <file>`.
  3. Open two visible windows with the same exact title and run `greenflame.exe --window "<title>" --output <file>`.
  4. Copy one reported `hwnd` from the ambiguity output and rerun with `greenflame.exe --window-hwnd <hex> --output <file>`.
  5. Minimize the exact target window and rerun the appropriate command.
- Expected:
  - The single-match case succeeds and saves the target window.
  - When one exact-title match exists among broader substring matches, `--window "<name>"` selects the exact-title window automatically.
  - The truly ambiguous case exits with code `7` and lists each candidate with `hwnd`, class, and rect.
  - `--window-hwnd <hex>` selects the exact reported window even when titles are identical.
  - The minimized case exits with code `13`.

### GF-MAN-CLI-004 - Window Obscuration And Off-Screen Warnings

- Priority: `P2`
- Run on: `ENV-B`
- Steps:
  1. Partially cover a target window with another visible window.
  2. Move part of the target window outside visible desktop bounds.
  3. Run `greenflame.exe --window "<title>" --output <file>`.
- Expected:
  - The command still saves an image when a capturable area exists.
  - `stderr` includes the appropriate warning text about obscuration and off-screen clipping when applicable.
  - The saved output reflects the actual visible capture limitations.

### GF-MAN-CLI-005 - Explicit Output Overwrite And Format Resolution

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create an output file in advance.
  2. Run a CLI capture with the same `--output` path and no `--overwrite`.
  3. Repeat with `--overwrite`.
  4. Run once with an extensionless `--output` path and `--format jpg`.
- Expected:
  - Existing explicit outputs are rejected without `--overwrite`.
  - The overwrite case succeeds and replaces the file.
  - The extensionless path resolves to a `.jpg` file.
  - The command exits without starting a tray instance.

### GF-MAN-CLI-006 - Padding Color Override And Off-Desktop Fill

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Run `greenflame.exe --region <x,y,w,h> --padding 12 --output <file>` and confirm synthetic padding is added around the saved image.
  2. Run `greenflame.exe --window "<unique-title>" --padding 8,16,24,32 --output <file>`.
  3. Run `greenflame.exe --monitor <id> --padding 12 --padding-color "#ffffff" --output <file>`.
  4. Place a target so part of the requested capture area lies outside the virtual desktop, then rerun the padded command.
  5. Run `greenflame.exe --monitor <id> --padding 12 --padding-color "#00ff00" --output <file>.png` and inspect the saved PNG in a viewer that shows transparency distinctly.
- Expected:
  - Padded captures preserve the nominal captured image size and add the requested outer padding.
  - `--padding-color` overrides the configured padding color for that invocation only.
  - Off-desktop portions of the nominal capture area are filled with the same padding color instead of being clipped away.
  - When off-desktop fill occurs, `stderr` includes the fill warning and the command still succeeds if any capturable pixels exist.
  - The saved PNG padding is an opaque solid color, not transparent or semi-transparent.

### GF-MAN-CLI-007 - Invalid Config Startup Stderr Omits UI-Only Consequences

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Exit any running tray instance of Greenflame.
  2. Edit `%USERPROFILE%\.config\greenflame\greenflame.json` so it contains invalid JSON, for example a missing comma between two top-level properties.
  3. Run `greenflame.exe --region <x,y,w,h> --output <file>` from a console.
  4. Inspect `stderr`.
- Expected:
  - The capture still proceeds with defaults or partial config and writes the requested output when the capture itself succeeds.
  - `stderr` includes the config file path, the short summary, and the parser or validation detail when available.
  - `stderr` includes the first consequence sentence explaining that defaults or partial settings are being used.
  - `stderr` does not include the UI-only consequence text about the file not being saved or transient changes being lost after reload.
  - The command exits without starting a tray instance.

### GF-MAN-CLI-008 - Inline `--annotate` Happy Path And Padding Edge Coverage

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Run `greenflame.exe --region 100,100,220,160 --output "%TEMP%\greenflame-inline-line.png" --overwrite --annotate "{\"annotations\":[{\"type\":\"line\",\"start\":{\"x\":0,\"y\":0},\"end\":{\"x\":219,\"y\":159},\"size\":4,\"color\":\"#ff0000\"}]}"`.
  2. Run `greenflame.exe --region 100,100,220,160 --padding 32 --padding-color "#202020" --output "%TEMP%\greenflame-inline-padding.png" --overwrite --annotate "{\"annotations\":[{\"type\":\"rectangle\",\"left\":-16,\"top\":-12,\"width\":120,\"height\":72,\"size\":3,\"color\":\"#00ff00\"},{\"type\":\"bubble\",\"center\":{\"x\":-4,\"y\":-4},\"size\":12}]}"`.
- Expected:
  - Step 1 exits successfully and draws a red diagonal line across the saved capture.
  - Step 2 exits successfully and draws both annotations over the final padded image, including the portions that extend into the padding fill.
  - The saved outputs keep the same anti-aliased annotation edges as interactive export, including the diagonal line in step 1.
  - The output images are written exactly to the requested paths.
  - No tray instance remains running after either one-shot command.

### GF-MAN-CLI-009 - Fixture-Based `--annotate` Coverage

- Priority: `P1`
- Run on: `ENV-A`, `ENV-B`
- Steps:
1. Run `greenflame.exe --region 100,100,240,180 --padding 40 --padding-color "#202020" --output "%TEMP%\greenflame-local-mixed.png" --overwrite --annotate ".\schemas\examples\cli_annotations\local_mixed_edge_cases.json"`.
2. Run `greenflame.exe --desktop --padding 64 --padding-color "#101010" --output "%TEMP%\greenflame-global-padding.png" --overwrite --annotate ".\schemas\examples\cli_annotations\global_padding_edge_cases.json"`.
3. Run `greenflame.exe --region 100,100,240,180 --padding 48 --padding-color "#202020" --output "%TEMP%\greenflame-brush-padding.png" --overwrite --annotate ".\schemas\examples\cli_annotations\brush_padding_edge_cases.json"`.
4. Run `greenflame.exe --region 100,100,240,180 --output "%TEMP%\greenflame-single-obfuscate.png" --overwrite --annotate ".\schemas\examples\cli_annotations\single_obfuscate.json"`.
5. Run `greenflame.exe --region 100,100,240,180 --output "%TEMP%\greenflame-brush-obfuscate.png" --overwrite --annotate ".\schemas\examples\cli_annotations\brush_with_obfuscate_overlay.json"`.
6. Run `greenflame.exe --region 100,100,240,180 --output "%TEMP%\greenflame-obfuscate-stack.png" --overwrite --annotate ".\schemas\examples\cli_annotations\alternating_obfuscate_stack.json"`.
- Expected:
  - The local-space fixture renders the mixed annotation set relative to the capture origin, including text, bubbles, and out-of-bounds geometry.
  - The global-space fixture renders annotations relative to the virtual-desktop origin, including negative or off-screen coordinates where applicable.
  - The brush fixture renders a continuous neon-magenta stroke that starts in the upper-left padding, passes through the captured content, and exits into the lower-right padding without being clipped at the original capture boundary.
  - The single-obfuscate fixture renders one committed obfuscate rectangle using block pixelation over the captured image.
  - The brush-plus-obfuscate fixture renders the brush squiggle first, then obfuscates the covered portion of that squiggle rather than drawing the squiggle on top of the obfuscation.
  - The alternating fixture preserves paint order across `annotation -> obfuscate -> annotation -> obfuscate`, including blur mode when `size == 1` on the final obfuscate.
  - Diagonal and curved annotation edges remain anti-aliased in all six outputs, including where geometry extends into padding.
  - In all six cases, annotations that land in padded areas remain visible on top of the padding color.
  - Bubble numbering matches annotation order among bubbles only: first bubble is `1`, second bubble is `2`, and so on.

### GF-MAN-CLI-010 - Invalid `--annotate` Inputs Fail With Exit `14`

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Run `greenflame.exe --desktop --output "%TEMP%\greenflame-missing-file.png" --overwrite --annotate ".\schemas\examples\cli_annotations\does_not_exist.json"`.
  2. Run `greenflame.exe --desktop --output "%TEMP%\greenflame-malformed-json.png" --overwrite --annotate "{\"annotations\":[{\"type\":\"line\",\"start\":{\"x\":0,\"y\":0},\"end\":{\"x\":10,\"y\":10}}"`.
  3. Run `greenflame.exe --region 100,100,220,160 --output "%TEMP%\greenflame-invalid-unknown-key.png" --overwrite --annotate ".\schemas\examples\cli_annotations\invalid_unknown_key.json"`.
  4. Run `greenflame.exe --region 100,100,220,160 --output "%TEMP%\greenflame-invalid-font.png" --overwrite --annotate ".\schemas\examples\cli_annotations\invalid_missing_font_family.json"`.
- Expected:
  - Each command exits with code `14`.
  - The missing-file case reports that the annotation file could not be read.
  - The malformed inline JSON case reports a JSON syntax error rooted at `--annotate`.
  - The unknown-key fixture reports a strict validation failure pointing at the offending property path.
  - The missing-font fixture reports that the explicit font family is not installed.
  - None of the four commands leaves behind a partially written output file.

### GF-MAN-CLI-011 - CLI Window Capture Backends

- Priority: `P2`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. For one visible unobscured window, run:
     `greenflame.exe --window "<unique-title>" --window-capture gdi --output "%TEMP%\greenflame-window-gdi-visible.png" --overwrite`
  2. Without moving the window, run:
     `greenflame.exe --window "<unique-title>" --window-capture wgc --output "%TEMP%\greenflame-window-wgc-visible.png" --overwrite`
  3. Without moving the window, run:
     `greenflame.exe --window "<unique-title>" --window-capture auto --output "%TEMP%\greenflame-window-auto-visible.png" --overwrite`
  4. Fully obscure the same target window with another window, then rerun the `gdi` and `wgc` commands with new output names.
  5. Move the same target window so part of it sits outside the visible desktop, then rerun:
     `greenflame.exe --window "<unique-title>" --window-capture gdi --padding 32 --output "%TEMP%\greenflame-window-gdi-offscreen.png" --overwrite`
     and
     `greenflame.exe --window "<unique-title>" --window-capture wgc --padding 32 --output "%TEMP%\greenflame-window-wgc-offscreen.png" --overwrite`
  6. Rerun once with:
     `greenflame.exe --window-hwnd <hex> --window-capture wgc --output "%TEMP%\greenflame-window-wgc-hwnd.png" --overwrite`
  7. Rerun once with:
     `greenflame.exe --window "<unique-title>" --window-capture wgc --padding 32 --annotate ".\schemas\examples\cli_annotations\local_mixed_edge_cases.json" --output "%TEMP%\greenflame-window-wgc-annotated.png" --overwrite`
  8. Minimize the target window and run:
     `greenflame.exe --window "<unique-title>" --window-capture wgc --output "%TEMP%\greenflame-window-wgc-minimized.png" --overwrite`
  9. Create two windows whose titles both match the same `--window` query, leave one visible, minimize the other, and run:
     `greenflame.exe --window "<shared-title>" --window-capture wgc --output "%TEMP%\greenflame-window-wgc-minimized-match-warning.png" --overwrite`
  10. Minimize every matching window for that same title query and rerun the same command with a new output name.
- Expected:
  - `gdi` continues to reflect current visible-desktop limitations for unobscured, obscured, and partially off-screen windows.
  - `wgc` captures the target window itself for unobscured, obscured, and partially off-screen cases, without the usual GDI warning text.
  - `auto` behaves like `wgc` when WGC succeeds.
  - The partially off-screen `wgc` case still adds only synthetic outer padding; it does not fill missing source pixels inside the nominal window image.
  - The `--window-hwnd` `wgc` path behaves the same as the title-based `wgc` path for the same target window.
  - The annotated `wgc` capture renders annotations over the final padded image using the same semantics as other CLI captures.
  - The minimized-window `wgc` command still fails with exit code `13`.
  - When one visible title match and one or more minimized title matches coexist, the `wgc` title-based command still succeeds and `stderr` warns that the minimized matches were skipped.
  - When all title matches are minimized, the `wgc` title-based command exits with code `13` and reports that matching windows were minimized rather than saying no window matched.
  - Record whether any yellow capture border appears on screen or in the saved output while `wgc` is active.

### GF-MAN-CLI-012 - `--input` Validation And One-Shot Console Behavior

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Run `greenflame.exe --input "%TEMP%\greenflame-source.png"`.
  2. Run `greenflame.exe --input "%TEMP%\greenflame-source.png" --annotate "{\"annotations\":[]}"`.
  3. Run `greenflame.exe --input "%TEMP%\greenflame-source.png" --annotate "{\"coordinate_space\":\"global\",\"annotations\":[]}" --overwrite`.
  4. Run `greenflame.exe --input "%TEMP%\greenflame-source.png" --annotate "{\"annotations\":[]}" --overwrite --cursor`.
  5. Run `greenflame.exe --input "%TEMP%\greenflame-source.png" --annotate "{\"annotations\":[]}" --overwrite --no-cursor`.
  6. After each command, inspect the tray area.
- Expected:
  - Step 1 fails validation because `--annotate` is required.
  - Step 2 fails validation because either `--output` or `--overwrite` is required.
  - Step 3 fails with exit code `14` because `global` coordinates are not supported with `--input`.
  - Steps 4 and 5 fail validation because `--input` is incompatible with `--cursor` and `--no-cursor`.
  - None of the five commands starts or leaves behind a tray instance.

### GF-MAN-CLI-013 - `--input` In-Place Overwrite And Explicit Output

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create an opaque PNG or JPEG input image such as `%TEMP%\greenflame-source.png`.
  2. Run `greenflame.exe --input "%TEMP%\greenflame-source.png" --overwrite --annotate "{\"annotations\":[{\"type\":\"line\",\"start\":{\"x\":0,\"y\":0},\"end\":{\"x\":40,\"y\":20},\"size\":3}]}"`.
  3. Recreate the original source image, then run `greenflame.exe --input "%TEMP%\greenflame-source.png" --output "%TEMP%\greenflame-annotated.png" --annotate "{\"annotations\":[{\"type\":\"line\",\"start\":{\"x\":0,\"y\":0},\"end\":{\"x\":40,\"y\":20},\"size\":3}]}"`.
  4. Recreate the original source image again, then run `greenflame.exe --input "%TEMP%\greenflame-source.jpg" --output "%TEMP%\greenflame-annotated" --annotate "{\"annotations\":[]}" --overwrite`.
- Expected:
  - Step 2 succeeds and overwrites the input file in place.
  - Step 3 succeeds and writes only the explicit output path.
  - Step 4 succeeds and writes `%TEMP%\greenflame-annotated.jpg`, preserving the probed input format for the extensionless explicit output path.
  - The annotated `--input` outputs preserve the same anti-aliased annotation rendering semantics as interactive export.
  - The commands exit without starting a tray instance.

### GF-MAN-CLI-014 - `--input` Transparent Image Rejection

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create a PNG input with at least one transparent pixel.
  2. Run `greenflame.exe --input "%TEMP%\greenflame-transparent.png" --overwrite --annotate "{\"annotations\":[]}"`.
- Expected:
  - The command fails with exit code `16`.
  - `stderr` reports that image transparency is not supported with `--input` in V1.
  - The source image is left unchanged.

### GF-MAN-CLI-015 - Uncapturable Window Rejection

- Priority: `P1`
- Run on: `ENV-A`
- Setup: Have Signal Desktop (or any app that sets `WDA_EXCLUDEFROMCAPTURE`) running and visible.
- Steps:
  1. Run `greenflame.exe --window "Signal" --output "%TEMP%\signal.png"`.
  2. Run `greenflame.exe --window "Signal" --output "%TEMP%\signal.png"` while another window with "Signal" in its title is also open (e.g. "Signal Beta").
  3. Note the HWND printed in the candidate list from step 2, then run `greenflame.exe --window-hwnd <hex-hwnd> --output "%TEMP%\signal.png"` using the Signal HWND.
  4. Start an interactive capture and move the cursor over the Signal window; try Ctrl+click on it.
  5. Start an interactive capture and drag the selection border near the Signal window edge.
- Expected:
  1. Exits with code `17`. `stderr` says the window is protected from screen capture by the application.
  2. Exits with code `17`. `stderr` includes `[uncapturable]` on the Signal candidate line and lists the other candidate without the marker.
  3. Exits with code `17`. `stderr` says the window is protected from screen capture by the application.
  4. Ctrl+click does not select the Signal window; either the window behind it is selected or no window preview appears.
  5. Signal's window edges do not appear as snap candidates during border dragging.

## Security And Lifetime Regressions

### GF-MAN-SEC-001 - Modal Dialog Teardown Without Crash

- Priority: `P0`
- Run on: `ENV-A`
- Steps:
  1. Pin a screenshot to the desktop, right-click the pin to open its context menu (or open its Save As dialog), then trigger tray `Exit`.
  2. Start an interactive capture, select a region, press `Ctrl + Shift + S` to open Save As, then trigger tray `Exit` (or change display layout) while the Save As dialog or its overwrite confirmation is open.
- Expected:
  - Greenflame exits cleanly with no crash, access violation, or dangling window.
  - When a close is requested during Save As, no file is written even if the dialog returns.

### GF-MAN-SEC-002 - Installer De-Elevation And Unexpanded PATH Preservation

- Priority: `P0`
- Run on: `ENV-A`
- Steps:
  1. Confirm `HKCU\Environment\Path` or `HKLM\SYSTEM\CurrentControlSet\Control\Session Manager\Environment\Path` contains an unexpanded `%VAR%` entry (e.g., `%SystemRoot%\system32`).
  2. Run the NSIS installer as an administrator with `Add greenflame to PATH` and `Start greenflame now` checked.
  3. Inspect the launched `greenflame.exe` process integrity level and inspect the raw `REG_EXPAND_SZ` `Path` registry value (using `reg query`).
  4. Uninstall greenflame and re-check the raw `REG_EXPAND_SZ` `Path` value.
- Expected:
  - The launched `greenflame.exe` process runs at Medium integrity level (not elevated).
  - Existing `%VAR%` placeholders in `REG_EXPAND_SZ` `Path` remain unexpanded after install and uninstall.

### GF-MAN-SEC-003 - Oversized Clipboard And Pinned Zoom Handling

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Copy >4 MB of rich text (e.g., Word document with embedded images) to the clipboard, start an interactive text annotation, and press `Ctrl + V`. Verify other applications can still read and write the clipboard afterward.
  2. Pin a large (4K+) capture and zoom in repeatedly with the mouse wheel to maximum scale.
- Expected:
  - Oversized rich clipboard payloads are rejected cleanly without locking the system clipboard.
  - Pinned zoom stops cleanly at the surface size limit without corrupting or wedging the pin window.

### GF-MAN-SEC-004 - Console-Detach Relaunch Uses Explicit Executable Path

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Copy `greenflame.exe` into a directory path containing spaces (for example `C:\Temp\greenflame test\greenflame.exe`), and place a decoy benign executable at `C:\Temp\greenflame.exe` if testing space-splitting.
  2. Launch the copy inside the space-containing path from `cmd.exe` or PowerShell without CLI capture flags so the console-detach relaunch path executes.
  3. Inspect the running process path via `Get-Process greenflame | Select-Object Id, Path`.
- Expected:
  - The detached tray process is the exact `greenflame.exe` binary launched in step 2, not any space-split decoy executable.
  - The console prompt returns immediately while greenflame remains resident in the tray.

### GF-MAN-SEC-005 - Atomic Config Saves And Non-Throwing Config Access

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Start greenflame in tray mode and run 4+ concurrent CLI captures (`greenflame.exe --desktop --output "%TEMP%\race-N.png" --overwrite`) that each save `greenflame.json` on exit while toggling `Include captured cursor` from the tray menu.
  2. Inspect `%USERPROFILE%\.config\greenflame\greenflame.json` and the config directory after all runs complete.
  3. Temporarily deny read/traverse permissions on `%USERPROFILE%\.config\greenflame`, then right-click the tray icon and choose `Open config file...` and trigger a config reload. Restore permissions afterward.
- Expected:
  - `greenflame.json` remains valid, non-truncated JSON with no leftover `.tmp` files in `%USERPROFILE%\.config\greenflame`.
  - Permission errors during config existence checks do not crash or terminate the tray process across `WndProc`.

### GF-MAN-SEC-006 - Exclusive Save-Path Reservation And Long-Path Atomic Image Writes

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Run a CLI capture to an explicit output path without `--overwrite` where the destination fails or succeeds; while a capture is running to a reserved path, verify another process cannot replace or delete the reserved placeholder before save completes.
  2. Create a deep directory tree whose path length exceeds `MAX_PATH - 14` (e.g., > 250 characters) and run `greenflame.exe --desktop --output "<deep-dir>\out.png" --overwrite` (as well as `--input` in-place `--overwrite` in that directory).
  3. Place an existing valid image at `<deep-dir>\existing.png` and verify overwriting it uses a sibling temp file and never truncates the existing image if the write fails.
- Expected:
  - Reserved paths cannot be swapped out during the capture window and are removed cleanly on failure without deleting an unrelated target.
  - Long-path saves above `MAX_PATH - 14` still write through a unique sibling temp file and atomically replace the target rather than falling back to direct symlink-following writes.

### GF-MAN-SEC-007 - Debug Log Symlink Rejection, Lock-Free Crash Write, And Spell Redaction

- Priority: `P2`
- Run on: `ENV-A`
- Prerequisite: a diagnostic log build (`GREENFLAME_ENABLE_DEBUG_LOG=ON`; see "Diagnostic log build" in [testing.md](testing.md)).
- Steps:
  1. Delete `%TEMP%\greenflame-debug.log` if present, then create a symbolic link at `%TEMP%\greenflame-debug.log` pointing to a sentinel file (e.g., `%TEMP%\greenflame-sentinel.txt`).
  2. Launch the diagnostic build, perform a capture and text annotation, then inspect `%TEMP%\greenflame-sentinel.txt`.
  3. Remove the symbolic link, relaunch the diagnostic build, create a text annotation containing distinctive words (such as `SECRET_ANNOTATION_TEXT_47`) so spell-check runs, and inspect `%TEMP%\greenflame-debug.log`.
  4. Trigger a controlled crash in a disposable test run if testing the SEH crash handler and inspect the `[crash]` line in `%TEMP%\greenflame-debug.log`.
- Expected:
  - With the symbolic link in place, `%TEMP%\greenflame-sentinel.txt` is never created or modified.
  - Spell-check log lines record only checker count, text length, and error count — never `SECRET_ANNOTATION_TEXT_47` or any plaintext annotation content.
  - The SEH unhandled exception filter writes a complete `[crash]` line directly to the pre-opened file handle without deadlocking or allocating heap memory.

### GF-MAN-SEC-008 - Known-Folder Failure Fallback And Save As Long-Path Extension Preservation

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Create a deep directory path where `<dir>\<filename>` is near 258 characters (so appending `.png` exceeds `MAX_PATH` = 260 characters).
  2. Start an interactive capture, select a region, press `Ctrl + Shift + S` (Save As), navigate into that directory, type an extensionless name near the boundary, and confirm. Repeat with a pinned image's `Save to file` action.
  3. Verify under a restricted environment where `CSIDL_MYPICTURES` is unavailable that greenflame falls back to `<USERPROFILE>\greenflame` (or fails cleanly when neither can be resolved) instead of creating `\greenflame` at the current drive root.
- Expected:
  - Both overlay `Save As` and pinned-image `Save to file` preserve the full `.png`/`.jpg`/`.bmp` extension without silently truncating at 259 characters.
  - Missing `CSIDL_MYPICTURES` never writes to `\greenflame` at the drive root.

## Performance Regressions

### GF-MAN-PERF-001 - Deleted Config Directory Does Not Spin CPU

- Priority: `P0`
- Run on: `ENV-A`
- Steps:
  1. Launch `greenflame.exe` in tray mode and verify idle CPU usage in Task Manager is ~0%.
  2. Delete the `%USERPROFILE%\.config\greenflame` directory while greenflame is running.
  3. Observe greenflame's CPU usage in Task Manager for 10 seconds, then exit cleanly from the tray.
- Expected:
  - CPU usage stays near 0% (no busy-wait loop on an invalidated directory-change handle).
  - The tray icon remains responsive and exits cleanly.

### GF-MAN-PERF-002 - Async Ctrl-Hover WGC Preview Responsiveness And Cleanup

- Priority: `P0`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Open 4+ overlapping windows (including a large 4K or partially obscured window).
  2. Start interactive capture, hold `Ctrl`, and sweep the cursor rapidly across all windows without pausing.
  3. Pause over one partially obscured window until its lifted preview appears, then release `Ctrl` without clicking.
  4. Hold `Ctrl` over a window and immediately `Ctrl`-click before the lifted preview appears.
- Expected:
  - Sweeping the cursor with `Ctrl` held stays smooth and responsive with no UI freeze.
  - Pausing over a window lifts it cleanly; releasing `Ctrl` immediately drops the preview and releases its captured bitmap memory.
  - Fast `Ctrl`-click still captures and commits the target window cleanly.

### GF-MAN-PERF-003 - Multi-Monitor Mixed-Refresh Overlay Smoothness

- Priority: `P1`
- Run on: `ENV-B` (ideally with one high-refresh monitor such as 144 Hz and one 60 Hz monitor)
- Steps:
  1. Start interactive capture across both monitors and commit a region on the higher-refresh monitor.
  2. Draw freehand strokes, move annotations, move cursor previews, and type in a text annotation on the active monitor.
- Expected:
  - Interaction on the active monitor remains smooth and is not throttled by the untouched monitor.
  - Both monitors display accurate pixels when selection or edits span across the monitor seam.

### GF-MAN-PERF-004 - Pinned Image Window Focus And Opacity Fast Paths

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Pin a large (e.g. 4K or zoomed) capture to the desktop.
  2. Repeatedly click between the pinned window and another window to toggle active focus.
  3. Adjust pinned window opacity rapidly with `Ctrl + Mouse Wheel` (or opacity hotkeys).
  4. Copy the unrotated pinned image to the clipboard and verify its pixels in Paint.
- Expected:
  - Toggling focus updates the halo cleanly with no visible stutter or image resampling flicker.
  - Changing opacity updates smoothly without lag or GDI handle growth.
  - Copying an unrotated pin preserves exact pixel content.

### GF-MAN-PERF-005 - Debounced Tool-Size Config Saves And Self-Reload Suppression

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Configure valid `spell_check_languages` (e.g. `["en-US"]`) in `%USERPROFILE%\.config\greenflame\greenflame.json` and launch `greenflame.exe` in tray mode.
  2. Open the overlay, select a region, activate the brush tool (`B`), and rapidly scroll the mouse wheel 10+ notches while watching `greenflame.json` modification timestamps (e.g. with Process Monitor or repeated directory polling).
  3. Wait 1 second after scrolling stops, then confirm the final `brush.size` is persisted in `greenflame.json`.
  4. Reopen the overlay, scroll the brush size by 2 notches, and immediately close with `Esc` (within 200 ms, before the 500 ms debounce elapses). Check `greenflame.json`.
  5. While a text annotation draft is open in the overlay with spell checking active, trigger an external edit to `greenflame.json` that changes only a non-spell-check setting (e.g. `ui.show_balloons`), and then an external edit that changes `tools.text.spell_check_languages`.
- Expected:
  - Rapid wheel scrolling updates the tool size smoothly without saving `greenflame.json` on every notch; a single coalesced write occurs after the 500 ms debounce pause.
  - Closing the overlay immediately after scrolling flushes the pending tool-size save so the updated size is never lost.
  - Self-triggered saves do not trigger a config reload or COM spell-checker teardown; non-spell-check external edits apply without recreating spell checkers, while external changes to `spell_check_languages` rebuild and validate spell checkers cleanly.

### GF-MAN-PERF-006 - Single-Decode CLI `--input`, Clipboard Copy, And BMP Export Parity

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Run `greenflame.exe --input <large_4k.png> --annotate <valid_annotations.json> --output <out.bmp> --overwrite` and also test `--output <out.png>` and `--output <out.jpg>`.
  2. Open the overlay, select a large region, copy to clipboard (`Ctrl + C`), and paste into Paint.
  3. Open the overlay, select a large region, and save as `.bmp` via Save As (`Ctrl + Shift + S`). Open the saved `.bmp` in Paint and Windows Photos.
- Expected:
  - CLI `--input` produces exact annotated outputs across PNG, JPEG, and BMP with no extra decode pass (observable via Process Monitor file-read counts) and clean exit code `0`.
  - Clipboard copy (`CF_DIB`) and BMP export produce exact, uncorrupted pixel output with no GDI or memory leaks.

### GF-MAN-PERF-007 - Overlay Animation Timers Pause When Locked, Display-Off, Or Under Modal Dialogs

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Open the overlay, select a region, draw a rectangle, and select it so the dashed selection marquee animates.
  2. Lock the Windows session (`Win + L`) for 10 seconds, then unlock.
  3. Start editing a text annotation so the text caret blinks; open the hotkey help overlay (`Ctrl + H`) for 5 seconds, then close it. Repeat while locking the session (`Win + L`) or waiting for display sleep, then wake/unlock.
- Expected:
  - While the session is locked, the display is off, or a top-layer modal dialog (hotkey help / obfuscate warning) is visible, marquee and caret blink timers stop firing (no background CPU/repaint churn).
  - Upon unlocking, waking the display, or dismissing the modal dialog, marquee animation and caret blinking resume cleanly and the overlay repaints normally.

### GF-MAN-PERF-008 - Tray Overflow `Capture current window` Timer Deferral

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Move the greenflame tray icon into the Windows taskbar overflow flyout (`^` chevron).
  2. Open a recognizable target window (e.g. Notepad), click the taskbar overflow chevron, right-click the greenflame icon, and choose `Capture current window`.
  3. Paste the clipboard image into Paint and observe CPU usage in Task Manager.
- Expected:
  - Greenflame waits for the overflow flyout to close via a 50 ms Win32 timer (no zero-delay `PostMessage` busy-spin) and captures the underlying target window cleanly without including the overflow flyout.

## Overlay State Integrity And Resource Cleanup Regressions

### GF-MAN-STATE-001 - Cross-Session Overlay Dialog Cleanup On Abrupt Close

- Priority: `P0`
- Run on: `ENV-A`, `ENV-B`
- Steps:
  1. Ensure `obfuscate_risk_acknowledged` is `false` in `%USERPROFILE%\.config\greenflame\greenflame.json` (or delete the setting), then open the overlay, select a region, and press `O` to open the obfuscate warning dialog.
  2. While the obfuscate warning dialog is visible, close the overlay abruptly with `Alt + F4`.
  3. Reopen the overlay immediately and drag a new selection, press hotkeys, and interact normally.
  4. Repeat steps 1–3, closing the overlay via a display-layout change (`WM_DISPLAYCHANGE`, e.g., toggling a monitor or changing display scaling/resolution) while the obfuscate warning dialog is open.
  5. Open the overlay, select a region, press `Ctrl + H` to open the hotkey help overlay, and close the overlay with `Alt + F4` (and again via `WM_DISPLAYCHANGE`).
  6. Reopen the overlay and drag a new selection immediately.
- Expected:
  - In every reopen after `Alt + F4` or `WM_DISPLAYCHANGE`, neither the obfuscate warning dialog nor the hotkey help overlay reappears from the previous session.
  - Mouse drags, keyboard shortcuts, and toolbar buttons work immediately without being blocked by stale dialog state.

### GF-MAN-STATE-002 - Thumbnail Creation And Clipboard Copy Resource Integrity

- Priority: `P1`
- Run on: `ENV-A`
- Steps:
  1. Enable the `GDI Objects` and `Handles` columns in Task Manager (Details tab) for `greenflame.exe`.
  2. Perform 10 consecutive interactive region saves (`Ctrl + S`) so save-toast thumbnails are scaled via `Scale_bitmap_to_thumbnail`, including very small (1×1 or narrow 1×200) and large full-desktop selections.
  3. Perform 10 consecutive clipboard copies (`Ctrl + C` in the overlay and `Ctrl + C` on a pinned image), pasting each into Paint to confirm pixel integrity.
  4. Observe `GDI Objects` and `Handles` after toasts dismiss and overlay closes.
- Expected:
  - Every toast displays a clean thumbnail (or omits the thumbnail cleanly on GDI failure rather than showing uninitialized garbage pixels).
  - Every clipboard copy pastes accurately into Paint.
  - `GDI Objects` and `Handles` return to baseline after the overlay and toasts close (no leaked DCs, bitmaps, or global clipboard memory).

### GF-MAN-STATE-003 - Escape Reverts Active Annotation Edits And Restores Re-Edited Text

- Priority: `P0`
- Run on: `ENV-A`
- Steps:
  1. Open the overlay, select a region, draw a rectangle, a line, an arrow, and a text annotation (`"hello"`), then disarm the active tool.
  2. Drag the rectangle to a new location and press `Esc` before releasing the mouse button; then release the mouse button.
  3. Select the line, drag one endpoint handle, and press `Esc` before releasing the mouse button.
  4. Double-click the `"hello"` text annotation to re-edit it, type `" world"`, and press `Esc`.
  5. Repeat step 4, select all text (`Ctrl + A`), delete it, and click outside the text box.
  6. Deselect annotations (`Esc`), clear the selection (`Esc`), then press `Ctrl + Z` and `Ctrl + Shift + Z`.
- Expected:
  - Pressing `Esc` during move, resize, or endpoint drags reverts the annotation to its original geometry without deselecting it or clearing the capture region.
  - Pressing `Esc` during text re-edit (or clicking outside after emptying text) immediately makes the original `"hello"` text reappear on screen.
  - After clearing the selection with `Esc`, `Ctrl + Z` and `Ctrl + Shift + Z` do not resurrect deleted or cleared annotations onto an empty selection.
