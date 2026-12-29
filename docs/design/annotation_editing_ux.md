---
title: Annotation Editing UX
summary: Unified minimal UX specification and phased implementation plan for editing existing annotations with the slim property pill, color-only radial wheel, swatch strip, and font combo box.
audience:
  - contributors
status: design
owners:
  - core-team
last_updated: 2026-12-29
tags:
  - overlay
  - annotations
  - ux
  - editing
  - fonts
---

# Annotation Editing UX

This document captures the approved minimal UX architecture and phased rollout
plan for editing committed annotations in greenflame, combining a unified slim
property pill, classic font combo box, pill-aligned swatch strip, and a focused
color-only radial wheel on right-click / `Tab`.

Visual reference: Figma exploration (`08 · Minimal Hybrid (Refined)`).

## Goals

- Allow editing committed annotations' properties after placement:
  - **Brush:** color, stroke width (`1..50`)
  - **Highlighter:** color (6-slot palette), opacity (`25/33/50/66/75%`), stroke
    width (`1..50`)
  - **Line / Arrow:** color, arrowheads (`None`, `End`, `Start`, `Both` plus
    direct endpoint arrowhead caps), stroke width (`1..50`)
  - **Rectangle & Ellipse:** color, `Outlined <-> Filled`, border width
    (`1..50`, hidden when filled)
  - **Obfuscate:** `Blur (1) <-> Pixelate (2..50)`, block size (`1..50`)
  - **Text:** color, font family, point size (`5..288 pt`) — both when selected
    as an object and while live-typing / double-click re-editing
- Keep **Bubble** annotations non-editable after commit (move and delete only).
- Defer **multi-selection** property editing in the UI for now while keeping the
  core mutation layer span-ready so multi-select can be added later without
  refactoring `greenflame_core`.
- Keep visual chrome minimal and faithful to greenflame's Paper (`#EEECDF`),
  Ink (`#1A1B17`), and Green (`#77CA00`) Direct2D palette.

## UX Contract

### 1. Collapsed Toolbar With Inline-Expanding Paper Rails

The stable collapsed toolbar reduces from 10 annotation tools to **8** (11
buttons total with Cursor, Pin, and Help):

`[Brush] [Highlighter] [Line/Arrow] [Rectangle] [Ellipse] [Obfuscate] [Text] [Bubble] | [Cursor] [Pin] | [Help]`

Three multi-variant tools expand inline inside translucent `#EEECDF` paper rails
using the existing `toolbar_placement.cpp` corner-wrapping solver:

- **Line / Arrow:** expands inline into **4** presets (`Line`, `End arrow`,
  `Start arrow`, `Both arrows`; hotkeys `L`, `A`, `Shift+A`, `Shift+L`,
  persisting `tools.line.arrow_start` and `tools.line.arrow_end`).
- **Rectangle:** expands inline into **2** presets (`Outlined`, `Filled`;
  hotkeys `R`, `Shift+R`, persisting `tools.rect.filled`).
- **Ellipse:** expands inline into **2** presets (`Outlined`, `Filled`;
  hotkeys `E`, `Shift+E`, persisting `tools.ellipse.filled`).

Clicking the active preset disarms and collapses back to the single button.

### 2. Unified Slim Pill (`32 px` Tall)

One compact Paper & Ink pill serves both creation mode and selection edit mode:

- **Creation mode (tool armed):** Docks cleanly outside the capture border on
  the dimmed margin (zero pixels covered inside the capture). Because
  Line/Arrow, Rectangle, and Ellipse already expose their variants in the inline
  toolbar rail, their creation pill shows only non-duplicated controls (color
  dot + size chip, with size omitted when a filled shape is active).
- **Selection edit mode (single editable annotation selected, no tool armed):**
  Floats `10 px` above the selected annotation's marquee, left-anchored to the
  annotation's left edge, flipping below if clipped by the top edge or toolbar,
  auto-docking to the outer capture border on narrow captures (`< 280 px`), and
  hiding during active drags/resizes. While editing the same selected annotation
  (switching Line/Arrow modes, toggling `Outline <-> Filled`, stepping size, or
  previewing fonts), the pill locks its `(left, top)` anchor so controls never
  shift horizontally or vertically under the pointer as items appear/disappear
  or visual bounds change.
- **Live Text editing:** The Text pill stays pinned overhead while typing or
  double-click re-editing (appending `B I U S` buttons while typing).
- **Bubbles & multi-selection:** No edit pill is shown when a Bubble or `2+`
  annotations are selected.

### 3. Color-Only Radial Wheel (Right-Click / `Tab`) And Pill Swatch Strip (`34 px`)

Two complementary color pickers share the same scoped target logic and live
hover preview:

- **Color-only radial wheel (Right-click or `Tab`):** Opens centered on the
  cursor for fast, low-travel radial selection (no font or opacity hubs — those
  live on the slim pill).
  - **Standard tools / non-highlighter selected annotations / live Text:**
    9-slot color ring (8 configured `tools.colors` presets + persisted custom
    slot at 6 o'clock) plus dual curved outer action tabs below 6 o'clock
    (rainbow **Color Picker** on the left, **Eyedropper** on the right).
  - **Highlighter (creation or selected):** 6 configured
    `tools.highlighter.colors` slots with no custom slot or outer tabs.
  - **Navigation:** pointer hover/click, `Up`/`Down`/`Left`/`Right` or
    mouse-wheel, `Enter` to confirm, `Esc`/`Tab` to revert live preview and
    dismiss.
- **Single-row swatch strip (`34 px` tall, clicking the pill's color dot):**
  Opens aligned to the pill's color dot with the same palette slots (plus
  divider + custom slot + Color Picker and Eyedropper icon buttons for
  non-highlighters). Supports `1`–`9`, arrow keys, mouse-wheel, `Enter`, and
  `Esc`.

### 4. Classic Font Combo Box

Replaces the 4 rigid `Sans / Serif / Mono / Art` wheel segments with a compact
`[Font v]` combo box inside the Text pill (and creation-mode Bubble pill):

- Opens **away from the text** (upward when the pill sits above the text box,
  downward when the pill is below or docked at the top border) so live font
  hover previews are never obscured.
- Lists the 4 configured defaults from `tools.font.*` at top, followed by a
  `1 px` hairline divider and installed Windows fonts (DirectWrite
  `GetSystemFontCollection`) sorted A–Z with type-to-filter and live preview.
- Backwards compatible with existing `greenflame.json` configs and CLI
  `--annotate` JSON.

### 5. Direct Endpoint Arrowhead Caps

Selected Line / Arrow annotations display clickable arrowhead cap satellites at
both endpoints (`Start` and `End`). Clicking either cap toggles an arrowhead on
that specific endpoint directly, eliminating `Start` vs. `End` ambiguity.

### 6. Strictly Scoped Selection Edits & Invariant Hotkeys

- **Scoped edits:** Editing a selected annotation never mutates persisted
  `greenflame.json` tool defaults. Creation-mode edits continue to persist tool
  defaults as before.
- **Invariant tool hotkeys:** Pressing `B`, `H`, `L`, `A`, `Shift+A`,
  `Shift+L`, `R`, `Shift+R`, `E`, `Shift+E`, `O`, `T`, or `N` always deselects
  and arms that creation tool rather than mutating the selected annotation.
- **Direct sizing:** In default mode with one size-editable annotation selected,
  mouse-wheel and `Ctrl+=` / `Ctrl+-` live-adjust that annotation's size step
  (stroke width, text point size step, or obfuscate block size), update the
  size readout in the slim property pill directly (the redundant transient
  center size overlay is retired, while legacy `ui.tool_size_overlay_duration_ms`
  in existing configs is accepted silently), and coalesce consecutive ticks
  within an 800 ms quiet window into a single Undo step.

## Core Architecture & Undo Coalescing

### Scoped Style Mutation Engine (`greenflame_core`)

- `Annotation_is_style_editable(Annotation const &)` returns `true` for
  Freehand, Line, Rectangle, Ellipse, Obfuscate, and Text; `false` for Bubble.
- `Annotation_size_step(Annotation const &)` returns the editable `1..50` size
  step for Freehand, Line, outlined Rectangle/Ellipse, Obfuscate, and Text (via
  `Text_size_step_from_point_size`), and `std::nullopt` for Bubble and filled
  Rectangle/Ellipse.
- `SelectedAnnotationStyleMutation` expresses color, size step / size delta,
  highlighter opacity, line arrow mode, shape filled flag, text font choice /
  explicit font family, obfuscate blur toggle, undo coalescing flag, and command
  description.
- `AnnotationController::Apply_style_mutation_to_annotations(...)` accepts a
  `std::span<const uint64_t>` of target ids (span-ready for future multi-select),
  re-rasterizes modified Text annotations through `ITextLayoutEngine`, rebuilds
  modified and reactively affected higher Obfuscate annotations in ascending
  z-order (failing closed on rebuild failure), and pushes one
  `EditAnnotationsCommand`.
- `EditAnnotationsCommand` stores both primary annotation `(before, after)`
  pairs and reactive obfuscate `(before, after)` pairs, implementing
  `ICommand::Try_merge(...)` keyed by a monotonic coalesce id so rapid scroll or
  `Ctrl+=` / `Ctrl+-` bursts undo/redo as one atomic step even when growing a
  stroke pulls additional higher obfuscates into the reactive set.
- `UndoStack::Push_coalescable(...)` merges into the top command only when no
  redo tail is pending and the top command accepts `Try_merge`. Any selection
  change, manipulation, undo/redo, tool change, or size-overlay timeout breaks
  coalescing.

## Phased Delivery Status (Implemented)

All four phases are implemented on this branch:

1. **Phase 1 — Core Scoped Mutation Engine & Direct Sizing:**
   - `Text_size_step_from_point_size` inverse lookup helper.
   - `ICommand::Try_merge`, `UndoStack::Push_coalescable`, and
     `EditAnnotationsCommand`.
   - `SelectedAnnotationStyleMutation` and `AnnotationController` /
     `OverlayController` scoped edit APIs (all editable kinds, Bubble excluded,
     span-ready, reactive obfuscate rebuild + fail-closed handling).
   - Direct mouse-wheel and `Ctrl+=` / `Ctrl+-` sizing on single-selected
     editable annotations in `OverlayWindow` (strictly scoped, never mutating
     `AppConfig`).
2. **Phase 2 — Unified Pill, Swatch Strip, Color-Only Radial Wheel & Inline
   Rect/Ellipse Rails:**
   - Core placement, hit-testing, and keyboard navigation engine in
     `overlay_property_ui.*` for docked creation pill, left-anchored and
     session-locked floating selection pill (with `< 280 px` narrow-crop
     auto-dock), and pill-aligned single-row swatch strip.
   - Lean color-only radial wheel geometry in `selection_wheel.*` for
     right-click / `Tab` (9-slot ring + dual custom tabs for standard tools,
     6-slot ring for highlighters; no font/opacity hubs), with live hover
     preview and scoped editing.
   - Inline-expanding paper rails for Rectangle and Ellipse on the 8-tool
     toolbar, persisting `tools.rect.filled` and `tools.ellipse.filled`.
   - Retirement of the transient center size overlay (superseded by the live
     size readout in the property pill, keeping an invisible 800 ms Undo
     coalescing timer and silent legacy parsing of
     `ui.tool_size_overlay_duration_ms`).
3. **Phase 3 — DirectWrite Font Combo Box & Live Text Base-Style Editing:**
   - System font enumeration (`D2DTextLayoutEngine::Enumerate_system_font_families`),
     classic upward/downward combo box dropdown with type-to-filter, scrolling,
     LRU DirectWrite preview layout caching, and backwards-compatible
     `tools.text.font_family` / `tools.bubble.font_family` persistence.
   - Live Text base-style editing (`Set_active_text_draft_*`,
     `Adjust_active_text_draft_size`, `Toggle_active_text_draft_style`) with
     strictly scoped re-edits and new-draft default syncing.
4. **Phase 4 — Direct Endpoint Arrowhead Caps:**
   - Tangent-offset endpoint cap geometry and hit-testing
     (`Compute_line_arrow_cap`, `Hit_test_line_arrow_caps`) plus Direct2D
     rotated chevron cap badges on single-selected Line / Arrow annotations.
