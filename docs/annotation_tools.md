---
title: Annotation Tools
summary: Architecture and behavioral reference for Greenflame's overlay annotation system.
audience: contributors
status: authoritative
owners:
  - core-team
last_updated: 2026-12-29
tags:
  - overlay
  - annotations
  - tools
  - undo
---

# Annotation Tools

This document describes the annotation-tool system used by Greenflame's overlay.
It is intended as the primary reference for future contributors and agents working in
this area.

## Scope

The annotation system applies only to the interactive overlay flow.

- Annotation tools are inactive until a capture region exists.
- The capture-region selection flow remains the outer interaction model.
- Annotations are stored in **physical pixels** in overlay/virtual-desktop coordinates.
- Annotations are **absolute with respect to the desktop**, not relative to the
  capture region.
- Only the portion of annotations intersecting the capture region is included in
  the saved/copied output.

## Current behavior

### Region interaction

- Before a region exists, the overlay behaves exactly like the original capture
  selector.
- After a region exists, border/corner drag still resizes the selection.
- When no annotation tool is selected, the overlay is in its default interaction
  mode:
  - click and drag a covered annotation pixel to select it; once selected,
    dragging anywhere inside its selection box moves it
  - `Ctrl+click` toggles the topmost covered annotation in or out of the current
    selection
  - `Ctrl+drag` draws an additive marquee; any annotation whose selection frame is
    touched by that marquee is added to the current selection
  - when multiple annotations are selected, dragging anywhere inside the union
    selection box moves the whole group
  - if exactly one selected annotation is a line, drag either endpoint handle to
    edit it, click either outward endpoint arrowhead cap badge to toggle that
    endpoint's arrowhead directly, or convert it into a natural cubic spline via
    Magnetic Rail:
    - hold `Alt` while hovering the selected line/arrow curve to show a magnetic
      `+` preview dot along the curve; `Alt+drag` inserts and drags a new interior
      bend point in one gesture
    - `Double-click` anywhere along the selected line/arrow curve also inserts a
      bend point without holding `Alt`
    - drag any circular interior bend handle to reshape the spline; arrowheads and
      endpoint arrowhead cap badges automatically follow the curve's endpoint
      directions
    - `Right-click`, `Alt+click`, or `Double-click` an interior bend handle to
      remove it (removing the last interior bend point reverts to a straight line;
      right-clicking elsewhere opens the color wheel)
  - click and drag empty space inside the selection to move the selection
  - clicking empty space outside the selection clears the selected annotation
    selection
- When an annotation tool is active, ordinary clicks are routed to that tool instead
  of the default selection/move behavior.
- If a gesture is already in progress, competing resize, selection-move, and
  annotation-move, and line-endpoint interactions do not steal that gesture.

### Tool interaction

- Default mode: no tool selected
- Registered tools:
  - `Brush tool` hotkey `B`
  - `Highlighter tool` hotkey `H`
  - `Line / Arrow tool` (unified tool with four arrowhead presets: `None`, `End`,
    `Start`, `Both`; hotkeys `L` plain line, `A` end arrow, `Shift+A` both arrows,
    `Shift+L` cycle all four modes)
  - `Rectangle tool` hotkey `R`
  - `Filled rectangle tool` hotkey `Shift+R`
  - `Ellipse tool` hotkey `E`
  - `Filled ellipse tool` hotkey `Shift+E`
  - `Obfuscate tool` hotkey `O`
  - `Text tool` hotkey `T`
  - `Bubble tool` hotkey `N`
- The toolbar is anchored to the current selection border.
- The stable-selection toolbar layout is
  `[annotation tools][spacer][cursor][pin][spacer][help]`.
- When `Line / Arrow`, `Rectangle`, and `Ellipse` are inactive, the collapsed
  toolbar displays **8** annotation tool buttons (11 buttons total with cursor,
  pin, and help):
  `[Brush] [Highlighter] [Line/Arrow] [Rectangle] [Ellipse] [Obfuscate] [Text] [Bubble] | [Cursor] [Pin] | [Help]`.
- Three multi-variant tools expand inline inside translucent `#EEECDF` paper rails
  (92% alpha, 1 px `#1A1B17` border, `#77CA00` active ring) using the existing
  toolbar placement solver unchanged (contiguous collinear runs split cleanly
  around corners and monitor-seam gaps):
  - `Line / Arrow` expands inline into four preset buttons (`Line (L)`,
    `End arrow (A)`, `Start arrow (Shift+L)`, `Both arrows (Shift+A)`), raising
    the toolbar to 11 annotation buttons (14 total).
  - `Rectangle` expands inline into two preset buttons (`Rectangle (R)`,
    `Filled rectangle (Shift+R)`), raising the toolbar to 9 annotation buttons
    (12 total).
  - `Ellipse` expands inline into two preset buttons (`Ellipse (E)`,
    `Filled ellipse (Shift+E)`), raising the toolbar to 9 annotation buttons
    (12 total).
- Toolbar buttons display a tool glyph when one is available.
- Hovering a toolbar button shows an opaque tooltip with the tool or help name and
  its associated hotkey in parentheses.
- The captured-cursor button sits in the trailing utility cluster, followed
  immediately by the pin button, with `Help` staying last on the right.
- The last toolbar button on the right opens the keyboard-shortcuts help overlay on
  button release and does not toggle any tool state.
- Pressing `Ctrl+P` or clicking the pin button creates a pinned-image window from
  the current rendered selection and closes the overlay on success.
- The pin button tooltip is `Pin to desktop (Ctrl+P)`.
- Pressing `B` or clicking the `Brush tool` toolbar button toggles that tool on or
  off.
- Pressing `H` or clicking the `Highlighter tool` toolbar button toggles that tool on
  or off.
- Clicking the collapsed `Line / Arrow` toolbar button expands the inline preset
  group and arms the last-used persisted preset (default `End`). Clicking another
  preset switches immediately and persists the mode; clicking the active preset
  again disarms and collapses back to the single button.
- Pressing `L` toggles plain line (`None`), `A` toggles end arrow (`End`),
  `Shift+A` toggles double-headed arrow (`Both`), and `Shift+L` cycles
  `None → End → Start → Both → None` (arming the tool if inactive).
- Pressing `R` or clicking the `Rectangle tool` toolbar button toggles that tool on
  or off.
- Pressing `Shift+R` or clicking the `Filled rectangle tool` toolbar button toggles
  that tool on or off.
- Pressing `E` or clicking the `Ellipse tool` toolbar button toggles that tool on or
  off.
- Pressing `Shift+E` or clicking the `Filled ellipse tool` toolbar button toggles that
  tool on or off.
- Pressing `O` or clicking the `Obfuscate tool` toolbar button toggles that tool on
  or off.
- Pressing `T` or clicking the `Text tool` toolbar button toggles that tool on or
  off.
- Pressing `N` or clicking the `Bubble tool` toolbar button toggles that tool on or
  off.
- A unified `32 px` Paper & Ink property pill surfaces controls for both creation
  mode and single-selection editing (Bubbles and multi-selections do not show an
  edit pill):
  - **Creation mode (tool armed):** Docks outside the capture border on the dimmed
    margin and updates persisted tool defaults.
  - **Selection edit mode (single editable annotation selected, no tool armed):**
    Floats `10 px` above the selected annotation's marquee (left-anchored and
    session-locked while editing styles, flipping below on clip/toolbar overlap,
    auto-docking on narrow `< 280 px` crops, and hiding during drags). Edits are
    strictly scoped to the selected annotation and never mutate persisted tool
    defaults.
  - **Live Text editing:** Pins overhead with `B I U S` toggles alongside color,
    font combo box, and point size.
- While a non-Obfuscate annotation tool is armed, a single editable non-Obfuscate
  annotation is selected, or a live text draft is open:
  - Right-click (off spline interior bend handles) or bare `Tab` opens the
    color-only radial wheel centered on the cursor.
  - Clicking the pill's color dot toggles the pill-aligned single-row swatch strip.
  - Hovering or keyboard-navigating colors live-previews on selected annotations
    and live text drafts; clicking or pressing `Enter` commits; `Esc`, `Tab`, or
    clicking outside reverts any preview and dismisses.
- Standard tools and editable non-highlighter annotations use the configurable
  8-slot annotation palette plus the persisted 9th custom-color slot (at 6 o'clock
  on the radial wheel, with dual curved outer Color Picker and Eyedropper action
  tabs below 6 o'clock; with dedicated Picker and Eyedropper buttons on the swatch
  strip).
- Highlighter (creation or selected) uses its own configurable 6-slot palette (no
  custom slot or outer tabs), with `25% / 33% / 50% / 66% / 75%` opacity presets
  directly on the property pill.
- Text (creation, selected, or live draft) and creation-mode Bubble use a classic
  DirectWrite `[Font v]` combo box inside the pill (listing the 4 configured
  `tools.font.*` defaults above a divider and installed Windows fonts sorted A–Z
  with type-to-filter and live preview).
- The Obfuscate tool has no color UI; its pill toggles `Blur` (`1`) ↔ `Pixelate`
  (`2..50`) and block size.
- While a size-editable tool is armed, a single size-editable annotation is
  selected, or a live text draft is open, mouse-wheel up/down, `Ctrl+=` /
  `Ctrl+-`, or the pill's `−` / `+` stepper adjusts the size step within `1..50`
  (updating the pill's live size readout; consecutive ticks on a selected
  annotation within 800 ms coalesce into a single Undo step).
- For Obfuscate, `block_size == 1` is blur mode and `2..50` is block-pixelation.
- While the Brush tool is active, the overlay draws an anti-aliased circular size
  preview around the cursor hotspot.
- While the Highlighter tool is active, the overlay draws an anti-aliased
  axis-aligned square size preview around the cursor hotspot.
- While the Line / Arrow tool is active in plain mode (`None`), the overlay draws
  an anti-aliased axis-aligned square size preview around the cursor hotspot; in
  arrow modes (`End`, `Start`, `Both`), it draws a miniature arrow cursor preview
  matching the active arrowhead configuration.
- While the Rectangle, Ellipse, or Obfuscate tool is active, the overlay draws an
  axis-aligned square size preview around the cursor hotspot.
- While the Bubble tool is active, the overlay draws an anti-aliased circular size
  preview around the cursor hotspot.
- While the Text tool is active, the overlay draws a text cursor preview using the
  current font and point-size mapping.
- The Filled rectangle and Filled ellipse tools do not draw a cursor size preview
  overlay.
- Per-tool size settings persist in JSON at `tools.<tool>.size`, except Obfuscate,
  which persists at `tools.obfuscate.block_size`. The unified Line / Arrow tool
  persists `tools.line.size`, `tools.line.arrow_start` (default `false`), and
  `tools.line.arrow_end` (default `true`); legacy `tools.arrow.size` is still read
  as a fallback when `tools.line.size` is omitted. Rectangle and Ellipse persist
  `tools.rect.filled` and `tools.ellipse.filled`.
- The annotation color-wheel and swatch-strip preset palette persists in
  `tools.colors` using slot-index keys (`0..7`) and `#rrggbb` values.
- The persisted custom annotation color (9th wheel slot at 6 o'clock) persists in
  `tools.custom_color` as `#rrggbb` (default `#ff8000`).
- The currently selected annotation color slot persists in `tools.current_color`
  (`0..7` or `"custom"`).
- The Highlighter palette persists in `tools.highlighter.colors`.
- The currently selected Highlighter slot persists in
  `tools.highlighter.current_color`.
- Highlighter opacity persists in `tools.highlighter.opacity_percent`.
- Brush smoothing persists in `tools.brush.smoothing_mode`.
- Highlighter freehand smoothing persists in `tools.highlighter.smoothing_mode`.
- Text and Bubble font defaults persist in `tools.text.current_font` /
  `tools.text.font_family` and `tools.bubble.current_font` /
  `tools.bubble.font_family`, while pinned preset family names persist in
  `tools.font.*`.
- Legacy `ui.tool_size_overlay_duration_ms` is accepted silently on load and
  omitted on save (the transient center size overlay has been retired in favor of
  the property pill's live size readout).
- Completing an annotation does not change the active tool.
- Starting a selection move clears the selected annotation selection.

### Selection and deletion

- Selection uses topmost-first hit-testing.
- Hit-testing is pixel-accurate against the annotation's rendered coverage.
- In default mode, clicking a covered pixel both selects the topmost annotation and
  begins moving it immediately.
- `Ctrl+click` toggles membership of the topmost covered annotation.
- `Ctrl+drag` adds every touched annotation to the current selection.
- The live `Ctrl+drag` additive marquee uses the same animated selected-annotation
  marquee styling as committed annotation selection, not the green capture-region
  border.
- That live marquee begins animating as soon as the additive drag marquee appears
  and stays animated while the drag remains active, even if `Ctrl` is still held.
- The live `Ctrl+drag` marquee is not clipped to the captured screenshot region; it
  can extend onto the dimmed overlay, limited only by the virtual desktop bounds.
- Selected annotations show a clockwise animated marquee around the union of their
  selection frames.
- Rectangle, ellipse, and obfuscate selection frames sit 1 px outside the visible
  shape or stamp so the marquee does not cover content pixels.
- When exactly one annotation is selected:
  - line and arrow selections show 10 px hollow square endpoint handles with a 1 px
    white inner and outer halo, plus 10 px circular handles for any interior spline
    control points (highlighted in green when hovered or dragged)
  - straight two-point highlighter selections show the same endpoint handles
  - rectangle, ellipse, and obfuscate selections show eight resize handles when
    space permits; corner handles take precedence over side handles when the bounds
    are too small to show all handles without overlap
- When more than one annotation is selected, no annotation-edit handles are shown
  and the group is move-only.
- `Delete` removes the full selected annotation set in one undo step.
- Deletion is undoable and redoable.

## Architecture

## Top-level ownership

- `greenflame::OverlayWindow`
  - Win32 shell
  - collects mouse/keyboard input
  - owns capture bitmap and output save/copy/pin plumbing
  - owns toolbar UI objects
  - delegates behavior to `greenflame::core::OverlayController`

- `greenflame::core::OverlayController`
  - session-level coordinator
  - still owns capture-region selection state and the unified `UndoStack`
  - owns `AnnotationController`
  - decides whether an event is handled by region logic or annotation-tool logic

- `greenflame::core::AnnotationController`
  - annotation-session state
  - optional active tool
  - ordered annotation list
  - selected annotation ids
  - annotation drag state
  - in-progress freehand draft points and style

## Tool registry and tool objects

The registry lives in core.

- `AnnotationToolRegistry`
  - stores tool objects in display order
  - resolves by id and hotkey
  - builds toolbar button view models

- The default select/move behavior is intentionally **not** a registered tool.
  It is the controller's fallback mode when no annotation tool is active.

- `IAnnotationTool`
  - interface implemented by each tool object
  - current concrete tools:
    - `FreehandAnnotationTool` configured for brush strokes
    - `FreehandAnnotationTool` configured for highlighter strokes
    - `LineAnnotationTool` for lines and arrows (reads `LineArrowMode` from host)
    - `RectangleAnnotationTool` configured for outlined rectangles
    - `RectangleAnnotationTool` configured for filled rectangles
    - `EllipseAnnotationTool` configured for outlined ellipses
    - `EllipseAnnotationTool` configured for filled ellipses
    - `ObfuscateAnnotationTool`
    - `TextAnnotationTool`
    - `BubbleAnnotationTool`

Tools are objects so behavior remains encapsulated and future tools can be added
without pushing per-tool logic into the Win32 layer.

## Document and annotation model

- `AnnotationDocument`
  - ordered `annotations`
  - `selected_annotation_ids`
  - `next_annotation_id`

- `Annotation`
  - holds an `id` and an `AnnotationData` payload
  - `AnnotationData` is `std::variant<FreehandStrokeAnnotation, LineAnnotation,
    RectangleAnnotation, EllipseAnnotation, ObfuscateAnnotation,
    TextAnnotation, BubbleAnnotation>`; all dispatch is done with
    `std::visit(Overloaded{...}, annotation.data)`
  - `AnnotationKind` enum exists separately; `Annotation::kind()` derives it from
    the active variant alternative
  - adding a new alternative to the variant causes every `std::visit` site that
    does not cover it to become a compile error, which is the intended enforcement
    mechanism

- `FreehandStrokeAnnotation`
  - raw/smoothed points in physical pixels
  - stroke style
  - cached raster coverage
  - committed on mouse-up, then becomes undoable

- Freehand draft state
  - raw draft points live in `AnnotationController`
  - draft style is exposed separately from committed annotations
  - committed raster coverage is built only when the stroke is finalized

- `LineAnnotation`
  - start/end points and optional interior `control_points` in physical pixels
  - empty `control_points` renders as a classic straight line; non-empty
    `control_points` renders as a $C^2$ natural cubic spline with centripetal knot
    spacing (`line_spline.*`), analytically converted to Direct2D cubic Bézier
    segments
  - stroke style
  - optional filled arrowheads at either or both endpoints (`arrow_start`,
    `arrow_end`), aligned along the curve's arc-length chord over `head_length`
    with short double-headed lines/splines clamping each head length to half the
    total length so the two bases never overlap
  - committed on mouse-up, then becomes undoable

- `RectangleAnnotation`
  - outer bounds in physical pixels using inclusive-dragged corners mapped to an
    exclusive right/bottom rect
  - stroke style and fill flag
  - outlined rectangles draw their border fully inward from the dragged outer edge
  - cached raster coverage
  - committed on mouse-up, then becomes undoable

- `EllipseAnnotation`
  - outer bounds in physical pixels using inclusive-dragged corners mapped to an
    exclusive right/bottom rect
  - stroke style and fill flag
  - outlined ellipses draw their border inward from the dragged outer edge
  - cached raster coverage
  - committed on mouse-up, then becomes undoable

- `ObfuscateAnnotation`
  - outer bounds in physical pixels using an exclusive right/bottom rect
  - persisted `block_size` where `1` means blur and `2..50` means pixelation
  - committed BGRA bitmap stamp sampled from the composited image under those
    bounds
  - committed on mouse-up and recomputed on later lower-layer edits that intersect
    it

- `TextAnnotation`
  - anchor point, text layout, style, and committed BGRA bitmap
  - committed when the draft editor is confirmed, then becomes undoable

- `BubbleAnnotation`
  - center point, counter value, text style, and committed BGRA bitmap
  - committed on mouse-up, then becomes undoable

## Rasterization, preview, and hit-testing

Pixel accuracy for committed annotations is achieved by using one shared core raster
path for selection, output compositing, and committed annotation paint.

- `Rasterize_freehand_stroke(...)`
  - converts a stroke polyline into a local coverage mask and bounds

- `Rasterize_obfuscate(...)`
  - converts a composited BGRA source bitmap into either a blur stamp
    (`block_size == 1`) or a block-pixelated stamp (`2..50`)

- `Annotation_hits_point(...)`
  - answers whether a given overlay pixel belongs to the annotation

- `Index_of_topmost_annotation_at(...)`
  - scans annotations back-to-front for topmost selection

- `Blend_annotations_onto_pixels(...)`
  - composites committed annotations into a BGRA buffer for:
    - live overlay paint
    - cropped save output
    - clipboard output

### Draft freehand preview

The in-progress Brush and Highlighter strokes are intentionally different from
committed annotations:

- raw draft points remain the controller's source of truth during the gesture
- the Win32 paint layer splits the stroke into a body and a moving end:
  - an incremental smoother turns the body into final points that never change;
    each is drawn once into a body bitmap (append only, full opacity, max blend)
  - with smoothing `smooth`, the moving end is the smoother's provisional points
    plus the newest raw tail, so the tip stays on the pointer without lag; with
    smoothing `off`, every point is final at once
  - a straightened highlighter (two points) stays entirely in the moving end
- a cached frame (`live_base`: screenshot, annotations, body, dim) is updated only
  where new body pieces land; each paint copies it and recomposites only around the
  moving end, from the sources, so clip edges cannot show seams
- the brush draws body and moving end inside one layer at the stroke opacity
- the highlighter records the body and moving end as one opaque command-list mask
  and multiplies once, with the opacity as k1, so overlapping pieces do not darken
- the preview still respects the active stroke style, including round vs square tip
  shape and opacity
- the stroke is rasterized in core only on commit (`mouse-up`)
- hit-testing and save/copy never use the draft preview path

Important rule: committed annotations must not gain a separate Win32-only paint path
that diverges from core hit-testing. Paint, hit-testing, and output must agree on
coverage once an annotation is committed.

### Draft line and arrow preview

The in-progress Line and Arrow previews reuse the committed core raster path:

- the draft line or arrow is rasterized in core during the gesture
- the overlay composites that draft raster above committed annotations
- hit-testing and save/copy still ignore the draft until mouse-up commits it

### Draft rectangle preview

The Rectangle and Filled rectangle tools also reuse the committed core raster path:

- the draft rectangle is rasterized in core during the gesture
- the overlay composites that draft raster above committed annotations
- hit-testing and save/copy still ignore the draft until mouse-up commits it

### Draft ellipse preview

The Ellipse and Filled ellipse tools also reuse the committed core raster path:

- the draft ellipse is rasterized in core during the gesture
- the overlay composites that draft raster above committed annotations
- hit-testing and save/copy still ignore the draft until mouse-up commits it

### Draft obfuscate preview

The Obfuscate tool also reuses the committed core rasterizer, but its source is the
composited image underneath the obfuscate bounds rather than a geometric shape:

- on commit, core asks the host for a composited BGRA source image covering the
  obfuscate bounds, then calls `Rasterize_obfuscate(...)`
- the committed BGRA stamp is cached on the annotation and reused for steady-state
  overlay paint, save output, and clipboard output
- during live preview, the Win32 paint path rebuilds the draft obfuscate stamp from
  the current composited source
- while moving or resizing an obfuscate, or while editing a lower annotation beneath
  existing obfuscates, the preview path rebuilds the affected higher obfuscates in
  ascending z-order so stacked previews stay visually correct

## Freehand smoothing

Smoothing is intentionally abstracted.

- Brush and Highlighter each expose a config-backed `smoothing_mode`.
- Accepted values are `off` and `smooth`.
- Defaults are `smooth` for both tools.
- Smoothing is shared across interactive commit and CLI point-list import so both
  paths produce the same committed geometry for the same tool config.

Current modes:

- `off`
  - exact pass-through of the collected points
- `smooth`
  - duplicate-point removal
  - corner-aware distance decimation
  - centripetal Catmull-Rom resampling between preserved anchors

Commit-time behavior:

- freehand Brush strokes are smoothed according to `tools.brush.smoothing_mode`
- freehand Highlighter strokes are smoothed according to
  `tools.highlighter.smoothing_mode`
- straightened highlighter bars bypass freehand smoothing and keep the existing
  start/end path

## Undo and redo

The overlay uses one chronological undo stack for both region operations and
annotation operations.

Current command types:

- selection draw / create via `ModificationCommand<RectPx>`
- selection move / resize via `ModificationCommand<RectPx>`
- annotation add via `AddAnnotationCommand`
- annotation delete via `DeleteAnnotationCommand`
- annotation move / edit via `UpdateAnnotationCommand`
- grouped annotation mutations via `CompoundCommand`

Tool switching is **not** currently part of undo history.

Reactive obfuscate recomputes are folded into the same undo record as the
underlying add, delete, move, or resize that caused them.

## Rendering and output

### Live overlay

The overlay paint path draws in this order:

1. captured desktop image
2. capture-region dim/border chrome
3. committed annotations
4. in-progress annotation preview
   - freehand preview is drawn from raw draft points when smoothing is `off`
   - with `smooth`, freehand preview uses a smoothed stable body plus a
     raw tail near the cursor
   - line and arrow previews are composited from the draft core raster
   - rectangle and filled-rectangle previews are composited from the draft core
     raster
   - ellipse and filled-ellipse previews are composited from the draft core raster
   - obfuscate previews are rebuilt from the current composited source using the
     same core rasterizer as the committed path
5. selection labels / crosshair / region handles
6. selected-annotation markers
   - freehand uses bounding-box corners
   - line and arrow use endpoint handles
   - rectangle uses corner/side resize handles
   - ellipse uses corner/side resize handles on its bounding rect
   - obfuscate uses corner/side resize handles on its bounding rect
7. toolbar buttons and tooltip
8. selection wheel, when visible

### Saved/copied/pinned image

The output pipeline is:

1. crop the original desktop capture to the selected region
2. if the captured cursor is currently shown, composite it into the cropped
   screenshot
3. composite committed annotations whose bounds intersect that region
4. either encode, copy, or pin the composited bitmap

The overlay UI chrome itself is not included in output.

Pinning reuses this same rendered output bitmap. The pinned-image window adds its
own always-visible halo chrome around that bitmap, but the halo is not part of the
exported pixels.

## Adding a new tool

To add a future tool:

1. Add a new tool id and descriptor metadata.
2. Implement a new `IAnnotationTool`.
3. Register it in `AnnotationToolRegistry` in the desired toolbar order.
4. If the tool produces a new annotation shape, add a new payload struct and extend
   `AnnotationData` in `annotation_types.h`:
   - define the new `XxxAnnotation` struct with its fields and `operator==`
   - add it to the `std::variant` alias `AnnotationData`
   - add it to `AnnotationKind` and add an arm to `Annotation::kind()`
   - decide how that kind participates in selection-frame bounds and whether
     single-selection handles are needed
   - all `std::visit(Overloaded{...}, annotation.data)` call sites that are missing
     an arm will now fail to compile — fix each one
5. Add raster/hit-test/composite support in core.
6. Decide whether the tool needs a lightweight live-preview path distinct from its
   committed raster path.
7. Add undo commands for create/delete/edit operations.
8. Add controller tests covering tool behavior.
9. Update this document and the overlay help content.

## Non-negotiable rules

- Internal coordinate truth is physical pixels.
- Annotation storage is absolute to the overlay/virtual-desktop coordinate space.
- Topmost annotation wins selection.
- Hit-testing must remain pixel-accurate to rendered coverage.
- Win32 code stays a shell; core owns the behavior.
- Save/copy output must use the same coverage model as committed annotation
  selection.
- If a live-preview path differs from the committed path, the committed path is the
  source of truth.
