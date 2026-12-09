---
title: Resource Processing
summary: How to prepare embedded runtime assets such as alpha-mask toolbar glyphs.
audience: contributors
status: reference
owners:
  - core-team
last_updated: 2026-12-09
tags:
  - resources
  - icons
  - imagemagick
---

# Resource Processing

This document describes the workflow for preparing runtime resource assets that are
embedded into `greenflame.exe`.

## Resource location

- Store embedded runtime assets under `resources/`.
- Keep original source artwork when it may be reused or revised later.
- Check in the derived runtime asset that the executable actually embeds.
- Do not introduce build-time image conversion steps for these assets.

## Application icon (#7B)

The approved #7B/E artwork lives in `resources/greenflame.svg`: light-gray
brackets (`#98998a`), the brand-green flame (`#77ca00`), and its beige
(`#eeecdf`) background. Keep `resources/greenflame-transparent.svg` alongside it
for future website use; both contain the same flame and selection brackets.

To regenerate the checked-in assets with Node.js and ImageMagick 7:

```powershell
node scripts/generate_app_icon.mjs
node scripts/generate_app_icon.mjs --check
```

This produces the application/installer `resources/greenflame.ico` at 16, 20,
24, 32, 40, 48, 64, 96, 128, and 256 pixels, the README image
`images/greenflame_256.png`, and a 16/32/48-pixel `images/favicon.ico` ready for
the website. The beige SVG can also be used directly as an SVG favicon.
The generator verifies opacity, size coverage, source agreement, and clear beige
margins (including one whole pixel at 16 × 16). It is not part of normal builds.

The resource compiler explicitly depends on the ICO. When changing the icon,
verify that an incremental build recompiles `greenflame.rc` and relinks the app;
compare the embedded icon frames with the new ICO, not just the source images.

## Toolbar glyphs

Toolbar glyphs are monochrome alpha masks, tinted at draw time by the button
(`FillOpacityMask`). The shape is the design; colour stays with the button.

- Source: `resources/<name>.svg`, a `viewBox="0 0 20 20"` drawing filled or
  stroked in black (stroke 2 on the 20-unit grid; the bubble uses 1.3). Partial
  opacity carries into the mask: obfuscate's `opacity="0.35"` cells become alpha 89.
- Embedded: `resources/<name>-mask.png`, 20 × 20, 8-bit gray+alpha, gray all
  white, alpha = the SVG's coverage.
- Size: a mask is drawn 1:1, never resampled. The overlay draws in physical
  pixels at every DPI, and the glyph box is `kToolbarButtonSizePx` (36) minus
  2 × `kButtonGlyphInsetD2D` (8) = 20 px. If either constant changes, the masks
  must be regenerated at the new size.

To regenerate the masks with Node.js and ImageMagick 7 (librsvg delegate):

```powershell
node scripts/generate_toolbar_glyphs.mjs
node scripts/generate_toolbar_glyphs.mjs --check
```

The generator reads each SVG as `RSVG:resources/<name>.svg`, pinning librsvg:
ImageMagick's own `MSVG` renderer gives different coverage, and a build without
librsvg fails rather than switching renderers. `--check` verifies size, format and
that every mask matches its SVG. It is not part of normal builds.

`ctest` runs `greenflame_toolbar_glyph_assets`, which needs no tools: 14 masks,
each 20 × 20 gray+alpha with its SVG source.

The resource compiler explicitly depends on every mask (`OBJECT_DEPENDS` on
`greenflame.rc` in `CMakeLists.txt`): Ninja's RC dependency scan does not see
`RCDATA` files, so without it an incremental build embeds stale glyphs.

## Embedding rule

- Embed the derived asset from `resources/` via `resources/greenflame.rc.in`.
- Load and decode the embedded asset once at runtime, then reuse the cached result.
- Tint the glyph at draw time instead of baking a final color into the asset.

## Future icons

Adding a toolbar glyph touches:

1. `resources/<name>.svg`: the source, on the 20-unit grid.
2. `scripts/generate_toolbar_glyphs.mjs`: add the name, run it, then `--check`.
3. `scripts/check_toolbar_glyphs.cmake`: raise the expected mask count.
4. `resources/greenflame.rc.in`: a new `IDR_..._TOOL_GLYPH` `RCDATA` id.
5. `CMakeLists.txt`: the `GREENFLAME_..._TOOL_GLYPH_PATH` variable and its entry
   in the `greenflame.rc` `OBJECT_DEPENDS`.
6. `src/greenflame/win/`: the `OverlayToolbarGlyphId` value, its resource id constant
   in `overlay_window.cpp` and its `kToolbarGlyphResourceSpecs` entry.
