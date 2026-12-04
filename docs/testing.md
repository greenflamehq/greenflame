---
title: Testing Guide
summary: Test philosophy, framework, and execution for Greenflame unit tests.
audience: contributors
status: authoritative
owners:
  - core-team
last_updated: 2026-10-08
tags:
  - tests
  - ctest
  - gtest
---

# Testing Guide

This document is authoritative for building and running tests in Greenflame.

## Unit test philosophy

The test suite serves as **behavioral documentation**: it captures what the system is designed
to do so that future refactors have a solid, verifiable foundation. Tests are written for
behaviors that have been manually verified and consciously decided to be correct.

- The GUI executable (`greenflame`) must remain a thin Win32 shell — testable logic must not live there
- Tests MUST NOT depend on Win32 UI, GDI capture, or WGC
- Win32 service calls must be abstracted behind mockable service interfaces; mocking is the
  approved way to test orchestration logic that would otherwise require real Win32 APIs
- Tests are required for:
  - geometry and math
  - DPI and coordinate conversions
  - cross-monitor selection rules
  - string utilities, window filtering, output path logic
  - app-level orchestration: capture flows, last-capture state, CLI mode, output path resolution

## Build tests

Tests are enabled via CMake's standard `BUILD_TESTING` option (ON by default).

```bat
cmake --preset x64-debug
cmake --build --preset x64-debug
```

## Run tests

```bat
ctest --test-dir build\x64-debug
```

If using a multi-config generator (Visual Studio):

```bat
ctest --test-dir build\x64-debug -C Debug
```

For Clang debug builds:

```bat
ctest --test-dir build\x64-debug-clang
```

For Codex sandboxed command-runner sessions, follow the Build Runner Reliability policy in [docs/build.md](build.md).

Test must be run and must pass before any task is considered complete. This is a hard requirement.

## GoogleTest integration (authoritative)

- Test framework: **GoogleTest**
- Integration method: **CMake FetchContent** in `tests/CMakeLists.txt` (tag v1.14.0). First configure (or when the FetchContent cache is missing) **requires network**; request network permission for that configure step in sandboxed/CI environments.
- No global install and no vcpkg requirement
- The test binary is: `greenflame_tests`
- Link targets: `GTest::gtest_main`, `GTest::gmock` (gmock ships with the same FetchContent pull)

## Where to add tests

- Add new test files under `tests/`
- Register them in `tests/CMakeLists.txt` as sources of `greenflame_tests`
- Tests must only link against `greenflame_core` and the testable logic library — never against `greenflame` directly
- `ctest` also runs smoke and regression tests of `greenflame_render_bench` on WARP (see [Overlay performance](#overlay-performance-opt-in)). That tool links `greenflame_render`; the rule above is about `greenflame_tests`

## Source coverage

LLVM-based source coverage for `greenflame_core` can be generated with:

```powershell
.\scripts\coverage.ps1
```

See [docs/coverage.md](coverage.md) for prerequisites and details.

## Manual verification coverage

Some Win32 overlay behaviors cannot be exercised in the unit-test binary because `greenflame_tests`
must not depend on the GUI executable. For those cases, add or update the detailed case coverage in
[manual_test_plan.md](manual_test_plan.md) and run the applicable cases when the affected feature changes.

### Diagnostic log build

Manual cases that read `%TEMP%\greenflame-debug.log` (for example `GF-MAN-SEL-007`
and `GF-MAN-ANN-002E`, brush stroke point counts) need a build with
`GREENFLAME_ENABLE_DEBUG_LOG` (default `OFF`, set by no preset). Use a separate build
directory so the option does not stick in a preset's cache:

```bat
cmake --preset x64-release-pdb -B build\x64-release-pdb-log -DGREENFLAME_ENABLE_DEBUG_LOG=ON
cmake --build build\x64-release-pdb-log --target greenflame
```

Each brush stroke writes one `freehand` line: `raw_points`, `history_points` (points
recovered from the mouse history), `gaps` (history overflowed, movement lost) and
`fallbacks` (no history, message point only).

Each overlay open writes one `overlay` line, `Overlay session: mode=per-monitor|span
adapter="..." windows=... primary=...`, with the fallback reason when the overlay fell
back to one window over the desktop. Each press-to-release gesture writes one `frames`
line: the active tool, the mode, the frame count, frame-interval p50/p95/max in ms,
the share of frames within 33.3 ms, and why the intervals over 50 ms were long, as
`kind=count/max` for four kinds:

- `idle`: the frame came within 50 ms of the first input since the frame before it
  that asked for a paint (a mouse move that changes nothing drawn is not counted).
  The interval was a pause of the hand, not a slow frame: a frame is painted only
  when input asks for one.
- Otherwise, the largest part of the time from that input to the frame's end:
  - `wait`: the frame-latency wait (DWM, present, the GPU);
  - `paint`: drawing the frame, wait excluded;
  - `late`: from the input until the paint started (the message loop).

A close after a failure writes `Overlay closed: ...`.

### Overlay debug hooks

Debug builds, and builds with `GREENFLAME_ENABLE_DEBUG_LOG`, have hooks for the
overlay's close paths (`GF-MAN-PMW-014`, `GF-MAN-PMW-015`, `GF-MAN-ANN-004C`).
Release builds do not.

- Ctrl+Shift+Alt+F10: the next obfuscate preview build, during an annotation edit or
  for an obfuscate draft, fails, so the overlay closes.
- Ctrl+Shift+Alt+F11: the next paint reports a lost graphics device.
- Ctrl+Shift+Alt+F12: the next paints report frame-wait timeouts, enough to close.
- `GREENFLAME_FORCE_SPAN_FALLBACK=1` in Greenflame's environment: per-monitor setup
  fails after its first window, so the overlay falls back to one window over the
  desktop.

## Writing a test

Use GoogleTest macros for plain logic tests:

```cpp
TEST(Suite, Name)
{
    EXPECT_EQ(1 + 1, 2);
}
```

Use GoogleMock for tests that require injected service dependencies.
`gmock/gmock.h` must be added to `tests/pch.h` (not included directly in source files):

```cpp
// In tests/pch.h: #include <gmock/gmock.h>

class MockDisplayQueries : public IDisplayQueries {
  public:
    MOCK_METHOD(core::RectPx, Get_virtual_desktop_bounds_px, (), (const, override));
    // ...
};

TEST(AppControllerTest, CopiesDesktopBounds)
{
    MockDisplayQueries display;
    EXPECT_CALL(display, Get_virtual_desktop_bounds_px())
        .WillOnce(testing::Return(core::RectPx::From_ltrb(0, 0, 1920, 1080)));
    // ...
}
```

## Running tests directly

You can run the test executable (useful for filters):

```bat
build\x64-debug\bin\greenflame_tests.exe
```

Run a subset via GoogleTest filters:

```bat
build\x64-debug\bin\greenflame_tests.exe --gtest_filter="RectPx*"
```

`ctest` registers `greenflame_tests` as one test that runs the whole binary (about 2 seconds), so a full
`ctest` run is fast. When it fails, `--output-on-failure` prints GoogleTest's output, which names each
failing test. A crash or hang shows up as the last `[ RUN ]` line, which names the test. Use direct
execution to filter, since `ctest -R` matches only the whole-binary entry.

## Freehand CPU performance check (opt-in)

The disabled `freehand_smoothing.LongStrokePerformance` test times the production
smoother on a fixed 8,192-point stroke. It reports microseconds per call and output
point count, then the live preview's incremental smoother's microseconds per appended
point over the first and the last 1,024 points (these two should match: the cost per
append must not grow with the stroke). There is no machine-dependent timing assertion:

```bat
build\x64-release\bin\greenflame_tests.exe --gtest_filter=freehand_smoothing.DISABLED_LongStrokePerformance --gtest_also_run_disabled_tests --gtest_repeat=5
```

Compare the median of repeated optimized runs on the same machine, after builds
finish. This measures CPU smoothing cost only, not input-to-display latency or GPU
frame pacing. Interactive coverage is `GF-MAN-ANN-002C` in
[manual_test_plan.md](manual_test_plan.md).

## Overlay performance (opt-in)

`greenflame_render_bench` drives the real overlay paint code (`Paint_d2d_frame`,
linked from `greenflame_render`) with synthetic input. It is built by default
(`GREENFLAME_BUILD_BENCH=ON`), except in the `x64-release` preset. Measure with the
`x64-release-pdb` build; debug builds turn on the D3D debug layer and their numbers
mean nothing.

```bat
cmake --preset x64-release-pdb
cmake --build --preset x64-release-pdb
build\x64-release-pdb\bin\greenflame_render_bench.exe --layout jocelyn-desk --scenario all
```

### Render bench (offscreen)

No window and no present: each frame paints into an offscreen bitmap the size of the
virtual desktop, or with `--split-monitors` into one offscreen bitmap per monitor.

- `--layout`: `jocelyn-desk` (1920x1200 laptop left of two 2560x1440 panels, 7040x1440),
  `4k-desk` (same with 3840x2160 panels, 9600x2160), `single-1080`, or `current`
  (the real monitors).
- `--adapter default|N|warp`: `default` is what the app uses. `--list-adapters`
  prints the indexes.
- `--scenario hover|select|brush|highlighter|line|shape|obfuscate|steady|all`:
  crosshair sweep, live selection drag, growing freehand strokes (`--step`,
  `--smooth on|off`, `--points-per-frame`), a line tool drag from the selection's
  top-left to its bottom-right, a rectangle or ellipse draft (`--edit-kind
  rect|filled-rect|ellipse|filled-ellipse`, `--opacity`) growing from near the
  selection's top-left toward its bottom-right for half the run and shrinking back,
  an obfuscate draft sliding across the desktop's middle row, idle selection, or all
  of them.
- `--scenario move|commit` (not in `all`): `move` drags one committed annotation
  across the selection's middle row, as an annotation edit does: each frame fills the
  edit previews and builds the obfuscate preview patches through the same code as the
  overlay (timed with the frame), and the release commits the edit and rebuilds the
  obfuscates it can reach, as the controller does (`Obfuscates_to_rebuild`; the
  release line says how many). `commit` commits a new selection every frame through
  a real overlay controller and applies the action it returns to the caches.
  Options:
  - `--edit-kind rect|filled-rect|ellipse|filled-ellipse|line|arrow|brush|highlighter|obfuscate|text|bubble`
    (default `rect`): the moved annotation. Text and bubble carry stand-in rasters.
  - `--multi`: also move an ellipse below it, as a multi-selection body move.
  - `--resize`: drag the right edge of a box annotation instead of the body.
  - `--obfuscations K`: K committed obfuscates across the middle row, above the moved
    annotation (`--obfuscate-below`: below it).
  - `--stroke-points N` (default 64): points per `--annotated` stroke, and per moved
    brush or highlighter.
  - `--strokes-above`: the `--annotated` strokes sit above the moved annotation, so
    every edit frame draws them. `--all-highlighters`: every `--annotated` stroke is
    a highlighter, not only the last.
  - `--reverse-drag`: the drag runs from the end of its path back to its start; with
    `--off-edge`, the moved annotation starts partly off the desktop.
  - `--edit-dynamic`: edit frames take the full annotation rebuild and the dynamic
    path, and every highlighter mask is drawn from its points. `--verify-edit`: every
    frame is drawn again that way and the run fails unless the two match at
    tolerance 0. It also fails unless the edit fast paths ran: the changed-area path
    on some frame (on none with `--lifted` or `--stale-frozen`) and, with
    `--annotated`, the below-edit cache (not with `--strokes-above`). With at least
    256 `--stroke-points`, with `--strokes-above` every edit frame after the first
    must copy `--mask-hits-per-frame N` (default 1) highlighters from their cached
    masks, and a moved highlighter must be copied from its mask moved. Each move
    frame also gets the privacy check: every obfuscate is rebuilt from scratch with
    no cache, and each preview patch, and each obfuscate with no patch, must equal
    its rebuild. Then the patch cache runs again on the unchanged frame and must
    keep every patch, the redraw with the uploads kept must upload no obfuscate
    raster, and a second redraw with every upload dropped is the one compared.
    `ctest` runs it on WARP, in one target on `single-1080`, for a rectangle,
    obfuscates below, a multi-selection, a resize, a resized obfuscate, a moved
    obfuscate, a highlighter, a 256-point moved highlighter (also dragged off the
    left edge, and with `--reverse-drag` from it), 256-point strokes above a
    rectangle (also all highlighters, more than the mask cache holds), `--lifted`,
    `--stale-frozen`, `--click-first` and `--click-moved` (a rectangle with and
    without an obfuscation, and a moved obfuscate), and `--stacked`; and one per
    monitor on `jocelyn-desk` for the rectangle, the moved obfuscate and
    `--click-first`. Each uses 3 frames (the middle one under the obfuscate) and
    at most one obfuscation, to keep `ctest` fast. Run the heavier variants by
    hand when edit drawing changes: every `--edit-kind`, both layouts,
    `--obfuscations 3`, `--stroke-points 10000`, and more `--frames`.
  - `--click-first`: before the drag, a click on the annotation that moves
    nothing (the edit ends with no rebuild), an idle frame, then a selection drag
    and commit. The drag must still take the changed-area path.
  - `--click-moved` (with `--click-first`): the click's painted frame shows the
    annotation moved, and the release (back at the start) does nothing. The steady
    frame after the selection commit must match one with every cache rebuilt.
  - `--raster-load`: 3 obfuscates of 1600x400 and 3 texts of 1600x200 below the
    moved annotation, off its path, to measure large rasters (`--raster-above`:
    above it, so they draw every edit frame).
  - `--dump-frame` equal to `--frames` writes the frame after the release.
  - `--full-rebuild`: the release (and `--undo`) rebuild every obfuscate, as the
    controller did before it narrowed the rebuild. `ctest` dumps the release frame
    with and without it and requires them to match at tolerance 0, on WARP and
    `single-1080`, where the release reaches obfuscates: `--obfuscations 1
    --stacked --resize --raster-load` (a resized rectangle under an obfuscate with
    another stacked on it, over three large obfuscates below it: 2 of 5 rebuilt) and
    `--obfuscations 3` (3 of 3: the rectangle starts under the first, ends under the
    third, and the three overlap in a chain). Use it for A/B timings in one binary.
  - `--undo`: after the release, one more timed frame that undoes it: the document
    as before the drag, the obfuscates the step can change rebuilt (all of them with
    `--full-rebuild`). It prints an `undo:` line like the release line. Timing
    only: the undo's pixels are covered by `greenflame_tests`.
  - `--stacked` (with `--obfuscations 1`): a second obfuscate above the first,
    overlapping it but off the move's path. Its source holds the first one's new
    raster, so it must get a patch too.
  - `--full-preview`: every obfuscate gets a fresh preview patch every frame (a
    forced full rebuild); frames must match without it.
  - `--recapture`: after the scene is committed, the obfuscate source switches to
    other pixels and every obfuscate is rebuilt through the commit path, as Ctrl+K
    does. `--alt-source` builds the scene on those pixels from the start. `ctest`
    checks that the two runs' first frames and `--capture-before` outputs match.
  - `--capture-dump FILE.bmp`: after the release, writes what Save and Copy produce
    for the selection (the screenshot with the annotations rendered in through the
    software renderer), and prints how many annotations straddle a monitor edge.
    `--capture-whole` uses the whole desktop as the selection; `--capture-before`
    writes it before the drag instead, before any edit rebuilds an obfuscate.
- `--off-edge left|right|top|bottom|selection-right` (move): the drag ends with the
  moved annotation's centre on that edge of the desktop (or of the selection), half
  of it past the capture. `ctest` runs it with `--verify-edit` for a moved
  obfuscate at the desktop's left and bottom edges, and with `--lifted` at the
  selection's (the window capture's) edge followed by `--reselect` and
  `--capture-dump`.
- `--reselect` (move, with `--lifted`): after the release the window selection
  becomes a region over the desktop and every obfuscate is rebuilt from the desktop,
  as the overlay does. `--capture-dump` fails the run when any pixel of an
  obfuscate in the output equals the clear capture under it.
- `--expect-draw-failure`: paints an obfuscate one pixel wider than the device's
  largest bitmap and succeeds only if the paint reports `DrawFailed` and the
  software renderer (Save and Copy) fails or draws it. It also renders a text and a
  bubble annotation whose pixel buffer is too short or empty with real content, and
  requires Save and Copy's renderer to fail on each. `ctest` runs it on WARP.
- `--draft-source` (obfuscate): the draft's raster is built every frame from the
  screenshot and the `--annotated` strokes under it, through the overlay's builder.
- `--points-per-frame N` (default 1): freehand points added per frame, as coalesced
  mouse input delivers them. Larger values draw a longer stroke that wraps into rows
  and crosses itself.
- `--annotated`: steady and freehand scenarios use a selection inset by an eighth of
  the desktop and committed brush and highlighter strokes crossing its edge, so
  frames carry dimmed pixels and annotations.
- `--opacity N` (default 100 for the brush and the shape, 33 for the highlighter):
  stroke opacity percent, set on the style and, for freehand, as the blit opacity, as
  the app does. Below 100 shows double compositing that an opaque stroke hides.
- `--straighten-at K`: highlighter only. From frame K the stroke is its first and
  newest point, as after a pause-to-straighten. Dump frame F with `--straighten-at K`
  (K < F) and with `--straighten-at F`: the two must match at tolerance 0.
- `--diagonal` (freehand): the points run from the selection's top-left to its
  bottom-right instead of a wave. With `--straighten-at`, the bar is a long diagonal.
- `--reverse` (freehand): the stroke runs right to left.
- `--split-monitors`: each frame goes through `Paint_d2d_frame`'s target loop into
  one offscreen target per monitor of the layout, as the per-monitor overlay draws
  it. `--dump-frame` stitches the targets into one desktop-sized image (pixels no
  monitor covers stay black). On `jocelyn-desk` the stitched frames must match the
  one-target frames on every monitor pixel at tolerance 0: `ctest` runs this on WARP
  for hover, select, brush and highlighter in both directions, a straightened
  highlighter, an arrow, obfuscate, `--annotated --lifted`, steady and
  `select --annotated --resize`.
- `--resize` (select): resize a committed selection, inset by an eighth of the
  desktop on each side, by a handle, instead of dragging a new one.
- `--select-dynamic` (select): the frozen frame reads stale every frame, so the
  drag takes the dynamic path instead of the fully dimmed frozen frame outside the
  selection; the two runs' frames must match at tolerance 0 (`ctest` runs this on
  WARP on `jocelyn-desk`, one target and one per monitor, for a drag, a drag over
  annotations and a resize over annotations).
- `--stale-frozen`: before the run, build the frozen frame for no selection, as a
  selection drag leaves it. Frames must still match the run without it at tolerance
  0 (`ctest` runs this on WARP for `steady --annotated`). With `move`, the frozen
  frame is built from the annotations moved halfway instead, as a frozen rebuild in
  the middle of an edit leaves it; edit frames must not take it for the edit's start.
- `--arrow` (line): the line has an arrow head. `--flat` (line): it runs left to
  right along the selection's middle row. `--past-selection` (line, shape): the
  cursor runs past the selection's bottom-right (a shape's corner past the desktop's
  too), so with `--annotated` the draft crosses the dim.
- `--obfuscations K` (line, shape, obfuscate): K committed obfuscates across the
  selection's middle row, under the draft.
- `--draft-dynamic` (line, shape, obfuscate): the frozen frame reads stale during
  each paint, so the draft takes the dynamic path instead of drawing over the frozen
  frame. Use it for before-and-after numbers in one build.
- `--verify-draft` (line, shape, obfuscate): every frame must take the frozen-frame
  path, and is drawn again through the dynamic path; the run fails unless the two
  match at tolerance 0. Pixel identity is guaranteed on WARP. On hardware a
  translucent stroked ellipse can differ by a few levels on antialiased edges (up to
  7/255 in tens of pixels on NVIDIA); other drafts match there too. `ctest` runs it on WARP with `--annotated --obfuscations 1`
  on `single-1080` for a diagonal arrow, a flat arrow past the selection, each shape
  kind past the selection (two at `--opacity 50`) and an obfuscate draft with
  `--draft-source`; and split per monitor on `jocelyn-desk` for a rectangle and the
  obfuscate.
- `--lifted` (needs `--annotated`): a lifted window capture with its own pixels shown
  over the selection, as a Ctrl-click window selection does. With
  `--lifted-as-screenshot` instead, there is no lifted window and the screenshot
  itself has those pixels inside the selection. The two runs' frames must match at
  tolerance 0 (highlighters tint the capture, not the screenshot under it); `ctest`
  runs this on WARP for a live and a committed highlighter.
- `--dab N` (freehand): before the measured stroke, draw and commit an N-point stroke
  from the same start point, as a quick click followed by a fast stroke. With
  `--dab-no-draft` the short stroke is committed without being drawn. The two runs'
  frames must match at tolerance 0; `ctest` runs this on WARP for both tools.
- `--dump-frame K FILE.bmp`: writes frame K of run 1. For a freehand scenario,
  K equal to `--frames` writes the release frame, and `FILE.bmp.rebuild.bmp` the same
  frame with the annotations rebuilt from scratch (as after undo and redo).
- `--frames N` (default 300, after 5 warm-up frames), `--repeat N`, `--csv FILE`.

Per scenario it prints p50/p90/p95/p99/max and the share of frames within 33.3 ms and
16.7 ms for:

- `cpu`: QPC around the cache rebuild and `Paint_d2d_frame`;
- `gpu`: D3D11 timestamp queries (`n/a` when the GPU reports them disjoint);
- `frame`: from frame start until the GPU has finished it. The bench sets a 1 ms
  timer resolution; at the default 15.6 ms tick the wait for the GPU rounds every
  frame up to a tick multiple.

It also prints the pixels shaded per frame (`PSInvocations`, compared with the desktop
area; WARP counts only effect passes, so most scenarios read 0 there), the obfuscate
raster uploads per frame and their megabytes, `move`'s patch cache builds and hits,
and for freehand
the cost by stroke length and a `release` line. Next to CPU milliseconds these print
`(N Mcycles)`: the thread's CPU cycles over the same span (`QueryThreadCycleTime`).
Cycles leave out time the thread waits or is preempted, so they hold up on a loaded
machine where milliseconds do not. The `release` line covers committing the stroke,
rebuilding the caches and painting the frame with no draft (`cpu` until
`Paint_d2d_frame` returns, `frame` until the GPU has finished). The
`rebuild (undo/redo)` line then rebuilds the annotations from scratch, with no draft
left to reuse, as undo, redo and edits do (`cpu` and cycles for the rebuild, `gpu done`
until the GPU has finished it). The verdict uses the `frame` p95: `PASS-60` at or under 16.7 ms, `PASS-30` at or under 33.3 ms, else `FAIL`.

The bench does not see presentation, the compositor or input coalescing. A `PASS`
here does not mean the screen keeps up; see the present probe.

### Present probe (real windows)

```bat
build\x64-release-pdb\bin\greenflame_render_bench.exe --probe-present --passes 3
```

It puts topmost windows over every monitor for a few seconds (no capture, no input).
It reports the frame interval p50/p95 and fps of steady frames for three arrangements:

- `span`: one window over the whole desktop, through the app's `Create_hwnd_rt`;
- `per-monitor-shared`: one window and swap chain per monitor, all on one adapter
  (`--shared-adapter default|N`, default what the app uses; indexes from
  `--list-adapters`), one `Paint_d2d_frame` over all of them per frame: one wait on
  every waitable, then each window draws the same scene translated to its monitor
  (the per-monitor overlay's own path);
- `per-monitor`: one window and swap chain per monitor, each on the adapter that drives
  that monitor.

`--passes N` adds N-1 full-surface blits per frame.

### Comparing two builds

1. Build `x64-release-pdb` in both trees (base and change).
2. Run the same command in each, alternating A, B, A, B in one session, for example
   `--layout jocelyn-desk --scenario all --repeat 5`. Compare the
   `median of 5 frame p95s` lines. Note the power source, power plan and GPU state
   (`nvidia-smi -q -d PERFORMANCE`); numbers from different sessions do not compare.
3. Check pixels: `--scenario <s> --dump-frame 150 base.bmp` in one tree and
   `--dump-frame 150 new.bmp` in the other, then
   `--diff base.bmp new.bmp [--tolerance T] [--max-pixels N]`. It exits non-zero
   when more than N pixels (default 0) have a channel that differs by more than T
   (default 0). `--mask-monitors` compares only pixels on `--layout`'s monitors.
4. Run the present probe once per session.

Interactive coverage is `GF-MAN-PERF-001` in [manual_test_plan.md](manual_test_plan.md).
