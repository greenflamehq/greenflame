#include "fake_spell_check_service.h"
#include "fake_text_layout_engine.h"
#include "greenflame_core/modification_command.h"
#include "greenflame_core/monitor_rules.h"
#include "greenflame_core/overlay_controller.h"
#include "greenflame_core/snap_edge_builder.h"

using namespace greenflame::core;

// ---------------------------------------------------------------------------
// Fixture helpers
// ---------------------------------------------------------------------------

namespace {

MonitorWithBounds Make_monitor(int32_t x, int32_t y, int32_t w, int32_t h,
                               int32_t scale_pct = 100) {
    MonitorWithBounds m;
    m.bounds = RectPx::From_ltrb(x, y, x + w, y + h);
    m.info.dpi_scale.percent = scale_pct;
    m.info.orientation = MonitorOrientation::Landscape;
    return m;
}

std::vector<MonitorWithBounds> Single_monitor() {
    return {Make_monitor(0, 0, 1920, 1080)};
}

std::vector<MonitorWithBounds> Dual_same_dpi() {
    return {Make_monitor(0, 0, 1920, 1080), Make_monitor(1920, 0, 1920, 1080)};
}

std::vector<MonitorWithBounds> Dual_diff_dpi() {
    return {Make_monitor(0, 0, 1920, 1080, 100),
            Make_monitor(1920, 0, 1920, 1080, 150)};
}

std::vector<MonitorWithBounds> Triple_with_left_monitor() {
    return {Make_monitor(-1920, 0, 1920, 1080), Make_monitor(0, 0, 1920, 1080),
            Make_monitor(1920, 0, 1920, 1080)};
}

struct FakeObfuscateSourceProvider final : public IObfuscateSourceProvider {
    [[nodiscard]] std::optional<BgraBitmap> Build_composited_source(
        RectPx bounds, std::span<const Annotation> /*lower_annotations*/) override {
        ++requests;
        RectPx const normalized_bounds = bounds.Normalized();
        if (normalized_bounds.Is_empty() || fail) {
            return std::nullopt;
        }

        int32_t const width = normalized_bounds.Width();
        int32_t const height = normalized_bounds.Height();
        int32_t const row_bytes = width * 4;
        return BgraBitmap{
            .width_px = width,
            .height_px = height,
            .row_bytes = row_bytes,
            .premultiplied_bgra = std::vector<uint8_t>(
                static_cast<size_t>(row_bytes) * static_cast<size_t>(height), fill),
        };
    }

    uint8_t fill = 0xCC; // the source the rasters are built from
    bool fail = false;   // no source can be built
    size_t requests = 0; // sources asked for
};

class OpaqueTextLayoutEngine final : public ITextLayoutEngine {
  public:
    [[nodiscard]] int32_t Line_ascent(TextAnnotationBaseStyle const &) override {
        return 0;
    }

    [[nodiscard]] DraftTextLayoutResult Build_draft_layout(TextDraftBuffer const &buf,
                                                           PointPx origin) override {
        constexpr int32_t char_width_px = 10;
        constexpr int32_t line_height_px = 20;

        std::wstring const text = Flatten_text(buf.runs);
        DraftTextLayoutResult result{};
        std::vector<int32_t> const starts = Line_starts(text);

        int32_t max_line_length = 0;
        for (int32_t const start : starts) {
            max_line_length = std::max(max_line_length, Line_end(text, start) - start);
        }
        if (!text.empty()) {
            result.visual_bounds = RectPx::From_ltrb(
                origin.x, origin.y, origin.x + max_line_length * char_width_px,
                origin.y + static_cast<int32_t>(starts.size()) * line_height_px);
        }

        int32_t const active_line =
            Line_index_for_offset(text, buf.selection.active_utf16);
        int32_t const active_column = std::clamp(buf.selection.active_utf16, 0,
                                                 static_cast<int32_t>(text.size())) -
                                      starts[static_cast<size_t>(active_line)];
        int32_t const caret_left = origin.x + active_column * char_width_px;
        int32_t const caret_top = origin.y + active_line * line_height_px;
        result.caret_rect = RectPx::From_ltrb(caret_left, caret_top, caret_left + 1,
                                              caret_top + line_height_px);
        result.overwrite_caret_rect =
            RectPx::From_ltrb(caret_left, caret_top, caret_left + char_width_px,
                              caret_top + line_height_px);
        result.preferred_x_px = active_column * char_width_px;
        return result;
    }

    [[nodiscard]] int32_t Hit_test_point(TextDraftBuffer const &buf, PointPx origin,
                                         PointPx point) override {
        constexpr int32_t char_width_px = 10;
        constexpr int32_t line_height_px = 20;

        std::wstring const text = Flatten_text(buf.runs);
        std::vector<int32_t> const starts = Line_starts(text);
        int32_t const line = std::clamp((point.y - origin.y) / line_height_px, 0,
                                        static_cast<int32_t>(starts.size()) - 1);
        int32_t const line_start = starts[static_cast<size_t>(line)];
        int32_t const line_end = Line_end(text, line_start);
        int32_t const column = std::max(0, (point.x - origin.x) / char_width_px);
        return std::clamp(line_start + column, line_start, line_end);
    }

    [[nodiscard]] int32_t Move_vertical(TextDraftBuffer const &buf, PointPx origin,
                                        int32_t offset, int delta_lines,
                                        int32_t preferred_x_px) override {
        constexpr int32_t char_width_px = 10;
        (void)origin;

        std::wstring const text = Flatten_text(buf.runs);
        std::vector<int32_t> const starts = Line_starts(text);
        int32_t const current_line = Line_index_for_offset(text, offset);
        int32_t const target_line = std::clamp(current_line + delta_lines, 0,
                                               static_cast<int32_t>(starts.size()) - 1);
        int32_t const column = std::max(0, preferred_x_px / char_width_px);
        int32_t const line_start = starts[static_cast<size_t>(target_line)];
        return std::clamp(line_start + column, line_start, Line_end(text, line_start));
    }

    void Rasterize(TextAnnotation &annotation) override {
        annotation.bitmap_width_px = std::max(0, annotation.visual_bounds.Width());
        annotation.bitmap_height_px = std::max(0, annotation.visual_bounds.Height());
        annotation.bitmap_row_bytes = annotation.bitmap_width_px * 4;
        std::vector<uint8_t> pixels(
            static_cast<size_t>(annotation.bitmap_row_bytes) *
                static_cast<size_t>(annotation.bitmap_height_px),
            0);
        for (size_t index = 3; index < pixels.size(); index += 4u) {
            pixels[index] = 255u;
        }
        annotation.premultiplied_bgra.Assign(std::move(pixels));
    }

    void Rasterize_bubble(BubbleAnnotation &annotation) override {
        int32_t const diameter = annotation.diameter_px;
        annotation.bitmap_width_px = diameter;
        annotation.bitmap_height_px = diameter;
        annotation.bitmap_row_bytes = diameter * 4;
        annotation.premultiplied_bgra.Assign(
            static_cast<size_t>(diameter) * static_cast<size_t>(diameter) * 4u, 0);
    }
};

OverlayController
Make_controller(std::vector<MonitorWithBounds> monitors = Single_monitor()) {
    return OverlayController(std::move(monitors));
}

OverlayModifierState No_mods() { return {}; }
OverlayModifierState Shift_only() { return {true, false, false}; }
OverlayModifierState Ctrl_only() { return {false, true, false}; }
OverlayModifierState Shift_ctrl() { return {true, true, false}; }
OverlayModifierState Alt_only() { return {false, false, true}; }

// Convenience: build screen-space snap edges already including the monitor bounds
// (as the Win32 layer would).
SnapEdges Make_snap_edges(OverlayController const &c,
                          std::vector<RectPx> window_rects = {}) {
    for (auto const &m : c.State().cached_monitors) {
        window_rects.push_back(m.bounds);
    }
    return Build_snap_edges_from_screen_rects(window_rects, 0, 0);
}

// Shorthand for a fresh-drag press with no snap-relevant rects.
OverlayAction Press(OverlayController &c, PointPx pt,
                    OverlayModifierState mods = No_mods(), int32_t ox = 0,
                    int32_t oy = 0) {
    return c.On_primary_press(mods, pt, pt, std::nullopt, std::nullopt, std::nullopt,
                              {}, Make_snap_edges(c), ox, oy);
}

OverlayAction Move(OverlayController &c, PointPx pt,
                   OverlayModifierState mods = No_mods()) {
    return c.On_pointer_move(mods, pt, pt, std::nullopt, {}, std::nullopt, 0, 0);
}

OverlayAction Release(OverlayController &c, PointPx pt,
                      OverlayModifierState mods = No_mods()) {
    return c.On_primary_release(mods, pt);
}

void Draw_filled_rectangle(OverlayController &c, PointPx start, PointPx end) {
    ASSERT_EQ(c.On_primary_press(No_mods(), start, start, std::nullopt, std::nullopt,
                                 std::nullopt, {}, Make_snap_edges(c), 0, 0),
              OverlayAction::Repaint);
    ASSERT_EQ(
        c.On_pointer_move(No_mods(), end, end, std::nullopt, {}, std::nullopt, 0, 0),
        OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(No_mods(), end),
              OverlayAction::InvalidateFrozenCache);
}

} // namespace

// ===========================================================================
// Group A — Initial State
// ===========================================================================

TEST(overlay_controller, A_InitialState_AllDragsFalse) {
    auto c = Make_controller();
    auto const &s = c.State();
    EXPECT_FALSE(s.dragging);
    EXPECT_FALSE(s.handle_dragging);
    EXPECT_FALSE(s.move_dragging);
    EXPECT_FALSE(s.modifier_preview);
}

TEST(overlay_controller, A_InitialState_RectsEmpty) {
    auto c = Make_controller();
    auto const &s = c.State();
    EXPECT_TRUE(s.live_rect.Is_empty());
    EXPECT_TRUE(s.final_selection.Is_empty());
}

TEST(overlay_controller, A_InitialState_SourceRegion) {
    auto c = Make_controller();
    EXPECT_EQ(c.State().selection_source, SaveSelectionSource::Region);
}

TEST(overlay_controller, A_InitialState_NoWindow) {
    auto c = Make_controller();
    EXPECT_FALSE(c.State().selection_window.has_value());
}

TEST(overlay_controller, A_InitialState_CachedMonitors) {
    auto monitors = Single_monitor();
    OverlayController c;
    c.Reset_for_session(monitors);
    EXPECT_EQ(c.State().cached_monitors.size(), 1u);
    EXPECT_EQ(c.State().cached_monitors[0].bounds,
              (RectPx::From_ltrb(0, 0, 1920, 1080)));
}

// ===========================================================================
// Group B — Fresh Drag
// ===========================================================================

TEST(overlay_controller, B_Press_SetsDraggingAndReturnsRepaint) {
    auto c = Make_controller();
    OverlayAction action = Press(c, {100, 200});
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_TRUE(c.State().dragging);
    EXPECT_EQ(c.State().start_px, (PointPx{100, 200}));
}

TEST(overlay_controller, B_Move_UpdatesLiveRect) {
    auto c = Make_controller();
    Press(c, {100, 200});
    Move(c, {300, 400});
    auto const &s = c.State();
    EXPECT_EQ(s.live_rect.left, 100);
    EXPECT_EQ(s.live_rect.top, 200);
    EXPECT_EQ(s.live_rect.right, 300);
    EXPECT_EQ(s.live_rect.bottom, 400);
}

TEST(overlay_controller, B_Release_CommitsFinalSelection) {
    auto c = Make_controller();
    Press(c, {100, 200});
    Move(c, {300, 400});
    OverlayAction action = Release(c, {300, 400});
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_FALSE(c.State().dragging);
    EXPECT_EQ(c.State().final_selection, (RectPx::From_ltrb(100, 200, 300, 400)));
    EXPECT_EQ(c.State().selection_source, SaveSelectionSource::Region);
}

TEST(overlay_controller, B_DragPastDesktop_ClipsSelectionToDesktopBounds) {
    auto c = Make_controller();
    Press(c, {100, 200});
    Move(c, {2500, 1400});

    EXPECT_EQ(c.State().live_rect, (RectPx::From_ltrb(100, 200, 1920, 1080)));

    OverlayAction action = Release(c, {2500, 1400});
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_EQ(c.State().final_selection, (RectPx::From_ltrb(100, 200, 1920, 1080)));
}

TEST(overlay_controller, B_NegativeOriginDrag_StillReachesRightmostMonitor) {
    auto c = Make_controller(Triple_with_left_monitor());
    OverlayAction action = Press(c, {4000, 100}, No_mods(), -1920, 0);
    EXPECT_EQ(action, OverlayAction::Repaint);
    ASSERT_TRUE(c.State().dragging);

    Move(c, {5000, 300});
    EXPECT_EQ(c.State().live_rect, (RectPx::From_ltrb(4000, 100, 5000, 300)));

    action = Release(c, {5000, 300});
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_EQ(c.State().final_selection, (RectPx::From_ltrb(4000, 100, 5000, 300)));
}

TEST(overlay_controller, B_Release_SelectionWindowIsNullopt) {
    auto c = Make_controller();
    Press(c, {100, 200});
    Release(c, {300, 400});
    EXPECT_FALSE(c.State().selection_window.has_value());
    EXPECT_FALSE(c.State().selection_monitor_index.has_value());
}

TEST(overlay_controller, B_SnapOn_NearEdgeSnaps) {
    auto c = Make_controller();
    SnapEdges const snap_edges =
        Make_snap_edges(c, {RectPx::From_ltrb(200, 200, 400, 400)});
    // Fresh-drag start uses the fullscreen idle crosshair rule, so the window span
    // on the opposite axis does not matter.
    std::ignore = c.On_primary_press(No_mods(), {207, 100}, {207, 100}, std::nullopt,
                                     std::nullopt, std::nullopt, {}, snap_edges, 0, 0);
    EXPECT_EQ(c.State().start_px.x, 200); // snapped to edge
}

TEST(overlay_controller, B_SnapOff_AltHeld_NearEdgeDoesNotSnap) {
    auto c = Make_controller();
    SnapEdges const snap_edges =
        Make_snap_edges(c, {RectPx::From_ltrb(200, 200, 400, 400)});
    std::ignore = c.On_primary_press(Alt_only(), {207, 100}, {207, 100}, std::nullopt,
                                     std::nullopt, std::nullopt, {}, snap_edges, 0, 0);
    EXPECT_EQ(c.State().start_px.x, 207); // not snapped
}

TEST(overlay_controller, B_DualSameDpi_SelectionAllowed) {
    auto c = Make_controller(Dual_same_dpi());
    Press(c, {100, 100});
    Release(c, {2000, 800}); // spans both monitors
    EXPECT_FALSE(c.State().final_selection.Is_empty());
    EXPECT_GT(c.State().final_selection.Width(), 1500); // not clamped
}

TEST(overlay_controller, B_DualDiffDpi_SelectionClampedToStartMonitor) {
    auto c = Make_controller(Dual_diff_dpi());
    Press(c, {100, 100});    // start on monitor 0 (100 DPI)
    Release(c, {2100, 800}); // end on monitor 1 (150 DPI) — different DPI, clamped
    auto const &sel = c.State().final_selection;
    EXPECT_FALSE(sel.Is_empty());
    EXPECT_LE(sel.right, 1920); // clamped to monitor 0
}

// ===========================================================================
// Group C — Modifier Preview
// ===========================================================================

TEST(overlay_controller, C_Ctrl_SetsModifierPreview) {
    auto c = Make_controller();
    RectPx win_screen = RectPx::From_ltrb(100, 50, 400, 300);
    OverlayAction action = c.On_modifier_changed(Ctrl_only(), {200, 150}, win_screen,
                                                 {}, std::nullopt, 0, 0);
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_TRUE(c.State().modifier_preview);
    // live_rect should be win_screen offset to client coords (origin 0,0 → same)
    EXPECT_EQ(c.State().live_rect, win_screen);
}

TEST(overlay_controller, C_CtrlPreview_ClipsOffscreenWindowToVisibleDesktop) {
    auto c = Make_controller();
    RectPx const offscreen_window = RectPx::From_ltrb(-10, 50, 400, 300);

    OverlayAction const action = c.On_modifier_changed(
        Ctrl_only(), {100, 150}, offscreen_window, {}, std::nullopt, 0, 0);

    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_TRUE(c.State().modifier_preview);
    EXPECT_EQ(c.State().live_rect, (RectPx::From_ltrb(0, 50, 400, 300)));
}

TEST(overlay_controller, C_Shift_SetsModifierPreview_MonitorBounds) {
    auto c = Make_controller(); // 1920x1080 monitor at 0,0
    OverlayAction action = c.On_modifier_changed(Shift_only(), {500, 300}, {}, {},
                                                 std::optional<size_t>{0u}, 0, 0);
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_TRUE(c.State().modifier_preview);
    EXPECT_EQ(c.State().live_rect, (RectPx::From_ltrb(0, 0, 1920, 1080)));
}

TEST(overlay_controller, C_ShiftCtrl_SetsDesktopPreview) {
    auto c = Make_controller(Dual_same_dpi());
    RectPx vdesk = RectPx::From_ltrb(0, 0, 3840, 1080);
    OverlayAction action =
        c.On_modifier_changed(Shift_ctrl(), {1000, 500}, {}, vdesk, std::nullopt, 0, 0);
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_TRUE(c.State().modifier_preview);
    EXPECT_EQ(c.State().live_rect, vdesk);
}

TEST(overlay_controller, C_ShiftReleased_ClearsModifierPreview) {
    auto c = Make_controller();
    // Establish shift preview
    std::ignore = c.On_modifier_changed(Shift_only(), {500, 300}, {}, {},
                                        std::optional<size_t>{0u}, 0, 0);
    ASSERT_TRUE(c.State().modifier_preview);
    // Release shift (new_mods has no shift or ctrl)
    OverlayAction action = c.On_modifier_changed(No_mods(), {}, {}, {}, {}, 0, 0);
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_FALSE(c.State().modifier_preview);
    EXPECT_TRUE(c.State().live_rect.Is_empty());
}

TEST(overlay_controller, C_NoPreviewWhileDragging) {
    auto c = Make_controller();
    Press(c, {100, 100});
    ASSERT_TRUE(c.State().dragging);
    // Shift key-down while dragging — should not set preview
    std::ignore = c.On_modifier_changed(Shift_only(), {500, 300}, {}, {},
                                        std::optional<size_t>{0u}, 0, 0);
    EXPECT_FALSE(c.State().modifier_preview);
}

TEST(overlay_controller, C_NoPreviewWhileHandleDragging) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300}); // commit selection
    // Start handle drag at TopLeft corner
    std::ignore =
        c.On_primary_press(No_mods(), {100, 100}, {100, 100}, std::nullopt,
                           std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0, 0);
    ASSERT_TRUE(c.State().handle_dragging);
    std::ignore = c.On_modifier_changed(Shift_only(), {500, 300}, {}, {},
                                        std::optional<size_t>{0u}, 0, 0);
    EXPECT_FALSE(c.State().modifier_preview);
}

TEST(overlay_controller, C_NoPreviewWhenFinalSelectionNonEmpty) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_FALSE(c.State().final_selection.Is_empty());
    std::ignore = c.On_modifier_changed(
        Ctrl_only(), {200, 200},
        std::optional<RectPx>{RectPx::From_ltrb(50, 50, 200, 200)}, {}, std::nullopt, 0,
        0);
    EXPECT_FALSE(c.State().modifier_preview);
}

// ===========================================================================
// Group D — Commit During Preview
// ===========================================================================

TEST(overlay_controller, D_CtrlPreview_PressCommitsWindow) {
    auto c = Make_controller();
    RectPx win_screen = RectPx::From_ltrb(100, 50, 400, 300);
    std::ignore = c.On_modifier_changed(Ctrl_only(), {200, 150}, win_screen, {},
                                        std::nullopt, 0, 0);
    ASSERT_TRUE(c.State().modifier_preview);

    HWND fake_hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(0xABCD));
    OverlayAction action = c.On_primary_press(
        Ctrl_only(), {200, 150}, {200, 150}, std::optional<HWND>{fake_hwnd},
        std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0, 0);

    EXPECT_EQ(action, OverlayAction::InvalidateFrozenCache);
    EXPECT_FALSE(c.State().modifier_preview);
    EXPECT_EQ(c.State().final_selection, win_screen);
    EXPECT_EQ(c.State().selection_source, SaveSelectionSource::Window);
    EXPECT_EQ(c.State().selection_window, std::optional<HWND>{fake_hwnd});
    EXPECT_FALSE(c.State().dragging);
}

TEST(overlay_controller, D_CtrlPreview_PressCommitsFullWindowCaptureMetadata) {
    auto c = Make_controller();
    RectPx const offscreen_window = RectPx::From_ltrb(-10, 50, 400, 300);
    std::ignore = c.On_modifier_changed(Ctrl_only(), {100, 150}, offscreen_window, {},
                                        std::nullopt, 0, 0);
    ASSERT_TRUE(c.State().modifier_preview);

    HWND const fake_hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(0xBCDE));
    OverlayAction const action = c.On_primary_press(
        Ctrl_only(), {100, 150}, {100, 150}, std::optional<HWND>{fake_hwnd},
        std::nullopt, offscreen_window, {}, Make_snap_edges(c), 0, 0, true);

    EXPECT_EQ(action, OverlayAction::InvalidateFrozenCache);
    EXPECT_EQ(c.State().final_selection, (RectPx::From_ltrb(0, 50, 400, 300)));
    EXPECT_EQ(c.State().selection_source, SaveSelectionSource::Window);
    EXPECT_EQ(c.State().selection_window, std::optional<HWND>{fake_hwnd});
    EXPECT_EQ(c.State().selection_capture_rect_screen, offscreen_window);
    EXPECT_EQ(c.State().selection_capture_offset_px, (PointPx{10, 0}));
    EXPECT_TRUE(c.State().selection_uses_full_window_capture);
    EXPECT_TRUE(c.State().selection_has_offscreen_capture);
}

TEST(overlay_controller,
     D_CtrlPreview_PressWithoutFullCaptureCommitsVisibleWindowSelectionOnly) {
    auto c = Make_controller();
    RectPx const offscreen_window = RectPx::From_ltrb(-10, 50, 400, 300);
    std::ignore = c.On_modifier_changed(Ctrl_only(), {100, 150}, offscreen_window, {},
                                        std::nullopt, 0, 0);
    ASSERT_TRUE(c.State().modifier_preview);

    HWND const fake_hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(0xBCDF));
    OverlayAction const action = c.On_primary_press(
        Ctrl_only(), {100, 150}, {100, 150}, std::optional<HWND>{fake_hwnd},
        std::nullopt, offscreen_window, {}, Make_snap_edges(c), 0, 0, false);

    EXPECT_EQ(action, OverlayAction::InvalidateFrozenCache);
    EXPECT_EQ(c.State().final_selection, (RectPx::From_ltrb(0, 50, 400, 300)));
    EXPECT_EQ(c.State().selection_source, SaveSelectionSource::Window);
    EXPECT_EQ(c.State().selection_window, std::optional<HWND>{fake_hwnd});
    EXPECT_FALSE(c.State().selection_uses_full_window_capture);
    EXPECT_FALSE(c.State().selection_has_offscreen_capture);
    EXPECT_TRUE(c.State().selection_capture_rect_screen.Is_empty());
}

TEST(overlay_controller, D_ShiftPreview_PressCommitsMonitor) {
    auto c = Make_controller();
    std::ignore = c.On_modifier_changed(Shift_only(), {500, 300}, {}, {},
                                        std::optional<size_t>{0u}, 0, 0);
    ASSERT_TRUE(c.State().modifier_preview);

    OverlayAction action = c.On_primary_press(
        Shift_only(), {500, 300}, {500, 300}, std::nullopt, std::optional<size_t>{0u},
        std::nullopt, {}, Make_snap_edges(c), 0, 0);

    EXPECT_EQ(action, OverlayAction::InvalidateFrozenCache);
    EXPECT_EQ(c.State().selection_source, SaveSelectionSource::Monitor);
    EXPECT_EQ(c.State().selection_monitor_index, std::optional<size_t>{0u});
    EXPECT_FALSE(c.State().dragging);
}

TEST(overlay_controller, D_ShiftCtrlPreview_PressCommitsDesktop) {
    auto c = Make_controller(Dual_same_dpi());
    RectPx vdesk = RectPx::From_ltrb(0, 0, 3840, 1080);
    std::ignore =
        c.On_modifier_changed(Shift_ctrl(), {1000, 500}, {}, vdesk, std::nullopt, 0, 0);
    ASSERT_TRUE(c.State().modifier_preview);

    OverlayAction action =
        c.On_primary_press(Shift_ctrl(), {1000, 500}, {1000, 500}, std::nullopt,
                           std::nullopt, std::nullopt, vdesk, Make_snap_edges(c), 0, 0);

    EXPECT_EQ(action, OverlayAction::InvalidateFrozenCache);
    EXPECT_EQ(c.State().selection_source, SaveSelectionSource::Desktop);
    EXPECT_FALSE(c.State().dragging);
}

TEST(overlay_controller,
     D_FullWindowCapture_AnnotationPressOutsideVisibleRegionIsBlocked) {
    auto c = Make_controller();
    RectPx const offscreen_window = RectPx::From_ltrb(-10, 50, 400, 300);
    std::ignore = c.On_modifier_changed(Ctrl_only(), {100, 150}, offscreen_window, {},
                                        std::nullopt, 0, 0);
    HWND const fake_hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(0xBCE0));
    std::ignore = c.On_primary_press(
        Ctrl_only(), {100, 150}, {100, 150}, std::optional<HWND>{fake_hwnd},
        std::nullopt, offscreen_window, {}, Make_snap_edges(c), 0, 0, true);
    ASSERT_TRUE(c.State().selection_uses_full_window_capture);
    ASSERT_EQ(c.State().final_selection, (RectPx::From_ltrb(0, 50, 400, 300)));

    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R'), OverlayAction::Repaint);

    // Press outside visible region with active annotation tool → blocked
    EXPECT_EQ(c.On_primary_press(No_mods(), {450, 150}, {450, 150}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::None);

    // Press inside visible region with active annotation tool → proceeds
    EXPECT_EQ(c.On_primary_press(No_mods(), {200, 150}, {200, 150}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
}

TEST(overlay_controller, D_FullWindowCapture_LineAnnotationEndpointClamped) {
    auto c = Make_controller();
    RectPx const offscreen_window = RectPx::From_ltrb(-10, 50, 400, 300);
    std::ignore = c.On_modifier_changed(Ctrl_only(), {100, 150}, offscreen_window, {},
                                        std::nullopt, 0, 0);
    HWND const fake_hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(0xBCE1));
    std::ignore = c.On_primary_press(
        Ctrl_only(), {100, 150}, {100, 150}, std::optional<HWND>{fake_hwnd},
        std::nullopt, offscreen_window, {}, Make_snap_edges(c), 0, 0, true);
    ASSERT_EQ(c.State().final_selection, (RectPx::From_ltrb(0, 50, 400, 300)));
    ASSERT_TRUE(c.State().selection_uses_full_window_capture);

    ASSERT_EQ(c.On_annotation_tool_hotkey(L'L'), OverlayAction::Repaint);

    ASSERT_EQ(c.On_primary_press(No_mods(), {200, 150}, {200, 150}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_pointer_move(No_mods(), {500, 200}, {500, 200}, std::nullopt, {},
                                std::nullopt, 0, 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(No_mods(), {500, 200}),
              OverlayAction::InvalidateFrozenCache);

    ASSERT_EQ(c.Annotations().size(), 1u);
    auto const &line = std::get<LineAnnotation>(c.Annotations()[0].data);
    EXPECT_EQ(line.start, (PointPx{200, 150}));
    // right edge of final_selection is 400; clamped x = right-1 = 399
    EXPECT_EQ(line.end, (PointPx{399, 200}));
}

TEST(overlay_controller, D_FullWindowCapture_SelectionStateUndoRedoRoundtrip) {
    auto c = Make_controller();
    OverlaySelectionState const empty_state = c.Selection_state();
    ASSERT_TRUE(empty_state.final_selection.Is_empty());
    ASSERT_FALSE(empty_state.selection_uses_full_window_capture);

    RectPx const offscreen_window = RectPx::From_ltrb(-10, 50, 400, 300);
    std::ignore = c.On_modifier_changed(Ctrl_only(), {100, 150}, offscreen_window, {},
                                        std::nullopt, 0, 0);
    HWND const fake_hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(0xBCE2));
    std::ignore = c.On_primary_press(
        Ctrl_only(), {100, 150}, {100, 150}, std::optional<HWND>{fake_hwnd},
        std::nullopt, offscreen_window, {}, Make_snap_edges(c), 0, 0, true);
    OverlaySelectionState const window_state = c.Selection_state();
    ASSERT_TRUE(window_state.selection_uses_full_window_capture);
    ASSERT_EQ(window_state.selection_capture_rect_screen, offscreen_window);

    c.Push_command(std::make_unique<ModificationCommand<OverlaySelectionState>>(
        "test", [&c](OverlaySelectionState const &s) { c.Restore_selection_state(s); },
        empty_state, window_state));

    c.Undo();
    EXPECT_EQ(c.Selection_state(), empty_state);
    EXPECT_FALSE(c.State().selection_uses_full_window_capture);
    EXPECT_TRUE(c.State().final_selection.Is_empty());

    c.Redo();
    EXPECT_EQ(c.Selection_state(), window_state);
    EXPECT_TRUE(c.State().selection_uses_full_window_capture);
    EXPECT_EQ(c.State().selection_capture_rect_screen, offscreen_window);
    EXPECT_EQ(c.State().selection_capture_offset_px, (PointPx{10, 0}));
}

// ===========================================================================
// Group E — Handle Drag
// ===========================================================================

TEST(overlay_controller, E_PressNearHandle_StartsHandleDrag) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_FALSE(c.State().final_selection.Is_empty());

    // Press exactly on TopLeft handle (100,100)
    OverlayAction action =
        c.On_primary_press(No_mods(), {100, 100}, {100, 100}, std::nullopt,
                           std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0, 0);

    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_TRUE(c.State().handle_dragging);
    EXPECT_EQ(c.State().resize_handle,
              std::optional<SelectionHandle>{SelectionHandle::TopLeft});
}

TEST(overlay_controller, E_HandleMove_UpdatesLiveRect) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    std::ignore =
        c.On_primary_press(No_mods(), {100, 100}, {100, 100}, std::nullopt,
                           std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0, 0);
    ASSERT_TRUE(c.State().handle_dragging);

    Move(c, {50, 50});
    EXPECT_FALSE(c.State().live_rect.Is_empty());
    EXPECT_EQ(c.State().live_rect.left, 50);
    EXPECT_EQ(c.State().live_rect.top, 50);
}

TEST(overlay_controller, E_HandleRelease_CommitsFinalSelection) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    std::ignore =
        c.On_primary_press(No_mods(), {100, 100}, {100, 100}, std::nullopt,
                           std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0, 0);
    Move(c, {50, 50});
    OverlayAction action = Release(c, {50, 50});
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_FALSE(c.State().handle_dragging);
    EXPECT_FALSE(c.State().final_selection.Is_empty());
}

TEST(overlay_controller, E_ResizeRelease_ConvertsWindowBackedSelectionToRegion) {
    auto c = Make_controller();
    RectPx const offscreen_window = RectPx::From_ltrb(-10, 50, 400, 300);
    std::ignore = c.On_modifier_changed(Ctrl_only(), {100, 150}, offscreen_window, {},
                                        std::nullopt, 0, 0);
    HWND const fake_hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(0xBCF1));
    std::ignore = c.On_primary_press(
        Ctrl_only(), {100, 150}, {100, 150}, std::optional<HWND>{fake_hwnd},
        std::nullopt, offscreen_window, {}, Make_snap_edges(c), 0, 0, true);
    ASSERT_TRUE(c.State().selection_uses_full_window_capture);

    ASSERT_EQ(c.On_primary_press(No_mods(), {0, 50}, {0, 50}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_TRUE(c.State().handle_dragging);
    ASSERT_EQ(c.On_pointer_move(No_mods(), {20, 70}, {20, 70}, std::nullopt, {},
                                std::nullopt, 0, 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(No_mods(), {20, 70}), OverlayAction::Repaint);

    EXPECT_EQ(c.State().selection_source, SaveSelectionSource::Region);
    EXPECT_FALSE(c.State().selection_window.has_value());
    EXPECT_FALSE(c.State().selection_uses_full_window_capture);
    EXPECT_FALSE(c.State().selection_has_offscreen_capture);
    EXPECT_TRUE(c.State().selection_capture_rect_screen.Is_empty());
}

TEST(overlay_controller,
     E_ResizeMove_ConvertsWindowBackedSelectionToRegionImmediately) {
    auto c = Make_controller();
    RectPx const offscreen_window = RectPx::From_ltrb(-10, 50, 400, 300);
    std::ignore = c.On_modifier_changed(Ctrl_only(), {100, 150}, offscreen_window, {},
                                        std::nullopt, 0, 0);
    HWND const fake_hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(0xBCF3));
    std::ignore = c.On_primary_press(
        Ctrl_only(), {100, 150}, {100, 150}, std::optional<HWND>{fake_hwnd},
        std::nullopt, offscreen_window, {}, Make_snap_edges(c), 0, 0, true);
    ASSERT_TRUE(c.State().selection_uses_full_window_capture);

    ASSERT_EQ(c.On_primary_press(No_mods(), {0, 50}, {0, 50}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_TRUE(c.State().handle_dragging);
    ASSERT_EQ(c.On_pointer_move(No_mods(), {20, 70}, {20, 70}, std::nullopt, {},
                                std::nullopt, 0, 0),
              OverlayAction::Repaint);

    EXPECT_EQ(c.State().selection_source, SaveSelectionSource::Region);
    EXPECT_FALSE(c.State().selection_window.has_value());
    EXPECT_FALSE(c.State().selection_uses_full_window_capture);
    EXPECT_FALSE(c.State().selection_has_offscreen_capture);
    EXPECT_TRUE(c.State().selection_capture_rect_screen.Is_empty());
}

TEST(overlay_controller, E_HandleDragPastDesktop_ClipsSelectionToDesktopBounds) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    std::ignore =
        c.On_primary_press(No_mods(), {100, 100}, {100, 100}, std::nullopt,
                           std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0, 0);
    ASSERT_TRUE(c.State().handle_dragging);

    Move(c, {-50, -50});
    EXPECT_EQ(c.State().live_rect, (RectPx::From_ltrb(0, 0, 300, 300)));

    OverlayAction action = Release(c, {-50, -50});
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_EQ(c.State().final_selection, (RectPx::From_ltrb(0, 0, 300, 300)));
}

TEST(overlay_controller, E_CancelHandleDrag_FinalSelectionUnchanged) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    RectPx const original_sel = c.State().final_selection;

    std::ignore =
        c.On_primary_press(No_mods(), {100, 100}, {100, 100}, std::nullopt,
                           std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0, 0);
    Move(c, {50, 50});
    OverlayAction action = c.On_cancel();
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_FALSE(c.State().handle_dragging);
    EXPECT_TRUE(c.State().live_rect.Is_empty());
    EXPECT_EQ(c.State().final_selection, original_sel); // unchanged
}

// ===========================================================================
// Group F — Move Drag
// ===========================================================================

TEST(overlay_controller, F_ClickInsideSelection_StartsMoveDragInDefaultMode) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    OverlayAction action =
        c.On_primary_press(No_mods(), {200, 200}, {200, 200}, std::nullopt,
                           std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0, 0);

    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_TRUE(c.State().move_dragging);
}

TEST(overlay_controller, F_MoveDoc_MovesRect) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    std::ignore =
        c.On_primary_press(No_mods(), {200, 200}, {200, 200}, std::nullopt,
                           std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0, 0);

    Move(c, {250, 250});
    auto const &s = c.State();
    EXPECT_FALSE(s.live_rect.Is_empty());
    // grab offset = (200-100, 200-100) = (100,100); new cursor 250,250 → rect at
    // (150,150)
    EXPECT_EQ(s.live_rect.left, 150);
    EXPECT_EQ(s.live_rect.top, 150);
}

TEST(overlay_controller, F_MoveRelease_CommitsFinalSelection) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    std::ignore =
        c.On_primary_press(No_mods(), {200, 200}, {200, 200}, std::nullopt,
                           std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0, 0);
    Move(c, {250, 250});
    OverlayAction action = Release(c, {250, 250});
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_FALSE(c.State().move_dragging);
    EXPECT_FALSE(c.State().final_selection.Is_empty());
}

TEST(overlay_controller, F_MoveRelease_ConvertsWindowBackedSelectionToRegion) {
    auto c = Make_controller();
    RectPx const offscreen_window = RectPx::From_ltrb(-10, 50, 400, 300);
    std::ignore = c.On_modifier_changed(Ctrl_only(), {100, 150}, offscreen_window, {},
                                        std::nullopt, 0, 0);
    HWND const fake_hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(0xBCF0));
    std::ignore = c.On_primary_press(
        Ctrl_only(), {100, 150}, {100, 150}, std::optional<HWND>{fake_hwnd},
        std::nullopt, offscreen_window, {}, Make_snap_edges(c), 0, 0, true);
    ASSERT_TRUE(c.State().selection_uses_full_window_capture);

    ASSERT_EQ(c.On_primary_press(No_mods(), {100, 150}, {100, 150}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_TRUE(c.State().move_dragging);
    ASSERT_EQ(c.On_pointer_move(No_mods(), {140, 180}, {140, 180}, std::nullopt, {},
                                std::nullopt, 0, 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(No_mods(), {140, 180}), OverlayAction::Repaint);

    EXPECT_EQ(c.State().selection_source, SaveSelectionSource::Region);
    EXPECT_FALSE(c.State().selection_window.has_value());
    EXPECT_FALSE(c.State().selection_uses_full_window_capture);
    EXPECT_FALSE(c.State().selection_has_offscreen_capture);
    EXPECT_TRUE(c.State().selection_capture_rect_screen.Is_empty());
}

TEST(overlay_controller, F_MoveDrag_ConvertsWindowBackedSelectionToRegionImmediately) {
    auto c = Make_controller();
    RectPx const offscreen_window = RectPx::From_ltrb(-10, 50, 400, 300);
    std::ignore = c.On_modifier_changed(Ctrl_only(), {100, 150}, offscreen_window, {},
                                        std::nullopt, 0, 0);
    HWND const fake_hwnd = reinterpret_cast<HWND>(static_cast<uintptr_t>(0xBCF2));
    std::ignore = c.On_primary_press(
        Ctrl_only(), {100, 150}, {100, 150}, std::optional<HWND>{fake_hwnd},
        std::nullopt, offscreen_window, {}, Make_snap_edges(c), 0, 0, true);
    ASSERT_TRUE(c.State().selection_uses_full_window_capture);

    ASSERT_EQ(c.On_primary_press(No_mods(), {100, 150}, {100, 150}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_TRUE(c.State().move_dragging);
    ASSERT_EQ(c.On_pointer_move(No_mods(), {140, 180}, {140, 180}, std::nullopt, {},
                                std::nullopt, 0, 0),
              OverlayAction::Repaint);

    EXPECT_EQ(c.State().selection_source, SaveSelectionSource::Region);
    EXPECT_FALSE(c.State().selection_window.has_value());
    EXPECT_FALSE(c.State().selection_uses_full_window_capture);
    EXPECT_FALSE(c.State().selection_has_offscreen_capture);
    EXPECT_TRUE(c.State().selection_capture_rect_screen.Is_empty());
}

TEST(overlay_controller, F_MoveDragPastDesktop_ClampsInsideDesktopBounds) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    std::ignore =
        c.On_primary_press(No_mods(), {150, 150}, {150, 150}, std::nullopt,
                           std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0, 0);
    ASSERT_TRUE(c.State().move_dragging);

    Move(c, {0, 0});
    EXPECT_EQ(c.State().live_rect, (RectPx::From_ltrb(0, 0, 200, 200)));

    OverlayAction action = Release(c, {0, 0});
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_EQ(c.State().final_selection, (RectPx::From_ltrb(0, 0, 200, 200)));
}

TEST(overlay_controller, F_CancelMoveDrag_RestoresMoveAnchor) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    RectPx const original_sel = c.State().final_selection;

    std::ignore =
        c.On_primary_press(No_mods(), {200, 200}, {200, 200}, std::nullopt,
                           std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0, 0);
    Move(c, {400, 400});

    OverlayAction action = c.On_cancel();
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_FALSE(c.State().move_dragging);
    EXPECT_EQ(c.State().final_selection, original_sel);
}

TEST(overlay_controller, F_ClickOutsideSelection_DoesNotStartFreshDrag) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    std::ignore =
        c.On_primary_press(No_mods(), {50, 50}, {50, 50}, std::nullopt, std::nullopt,
                           std::nullopt, {}, Make_snap_edges(c), 0, 0);
    // With annotation tools available outside the region, this no longer starts a
    // replacement capture drag.
    EXPECT_FALSE(c.State().dragging);
    EXPECT_FALSE(c.State().move_dragging);
    EXPECT_EQ(c.State().final_selection, (RectPx::From_ltrb(100, 100, 300, 300)));
}

TEST(overlay_controller,
     F_ClickOnAnnotation_StartsAnnotationDragInsteadOfSelectionMove) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    EXPECT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);
    std::ignore =
        c.On_primary_press(No_mods(), {120, 120}, {120, 120}, std::nullopt,
                           std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0, 0);
    std::ignore = c.On_pointer_move(No_mods(), {140, 140}, {140, 140}, std::nullopt, {},
                                    std::nullopt, 0, 0);
    std::ignore = c.On_primary_release(No_mods(), {140, 140});
    ASSERT_EQ(c.Annotations().size(), 1u);
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);
    ASSERT_EQ(c.Active_annotation_tool(), std::nullopt);

    OverlayAction action =
        c.On_primary_press(No_mods(), {130, 130}, {130, 130}, std::nullopt,
                           std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0, 0);

    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_FALSE(c.State().move_dragging);
    EXPECT_TRUE(c.Is_annotation_dragging());
}

// ===========================================================================
// Group G — On_cancel Priority
// ===========================================================================

TEST(overlay_controller, G_Cancel_MoveDragging_Restores) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    std::ignore =
        c.On_primary_press(No_mods(), {200, 200}, {200, 200}, std::nullopt,
                           std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0, 0);
    ASSERT_TRUE(c.State().move_dragging);

    OverlayAction action = c.On_cancel();
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_FALSE(c.State().move_dragging);
    EXPECT_FALSE(c.State().final_selection.Is_empty()); // restored, not closed
}

TEST(overlay_controller, G_Cancel_HandleDragging_ClearsDrag) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    std::ignore =
        c.On_primary_press(No_mods(), {100, 100}, {100, 100}, std::nullopt,
                           std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0, 0);
    ASSERT_TRUE(c.State().handle_dragging);

    OverlayAction action = c.On_cancel();
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_FALSE(c.State().handle_dragging);
}

TEST(overlay_controller, G_Cancel_Dragging_ClearsDrag) {
    auto c = Make_controller();
    Press(c, {100, 100});
    ASSERT_TRUE(c.State().dragging);

    OverlayAction action = c.On_cancel();
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_FALSE(c.State().dragging);
}

TEST(overlay_controller, G_Cancel_FinalSelection_ClearsSelection) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_FALSE(c.State().final_selection.Is_empty());

    OverlayAction action = c.On_cancel();
    EXPECT_EQ(action, OverlayAction::InvalidateFrozenCache);
    EXPECT_TRUE(c.State().final_selection.Is_empty());
}

TEST(overlay_controller, G_Cancel_FinalSelectionAlsoClearsAnnotations) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_FALSE(c.State().final_selection.Is_empty());

    EXPECT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);
    std::ignore =
        c.On_primary_press(No_mods(), {120, 120}, {120, 120}, std::nullopt,
                           std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0, 0);
    std::ignore = c.On_pointer_move(No_mods(), {140, 140}, {140, 140}, std::nullopt, {},
                                    std::nullopt, 0, 0);
    std::ignore = c.On_primary_release(No_mods(), {140, 140});
    ASSERT_EQ(c.Annotations().size(), 1u);
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);
    ASSERT_EQ(c.Active_annotation_tool(), std::nullopt);

    OverlayAction action = c.On_cancel();
    EXPECT_EQ(action, OverlayAction::InvalidateFrozenCache);
    EXPECT_TRUE(c.State().final_selection.Is_empty());
    EXPECT_TRUE(c.Annotations().empty());
    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
}

TEST(overlay_controller, G_Cancel_ActiveTool_DeselectsBeforeClearingSelection) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);
    ASSERT_EQ(c.Active_annotation_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Freehand});

    EXPECT_EQ(c.On_cancel(), OverlayAction::Repaint);
    EXPECT_FALSE(c.State().final_selection.Is_empty());
    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);

    EXPECT_EQ(c.On_cancel(), OverlayAction::InvalidateFrozenCache);
    EXPECT_TRUE(c.State().final_selection.Is_empty());

    EXPECT_EQ(Press(c, {400, 400}), OverlayAction::Repaint);
    EXPECT_EQ(Release(c, {600, 600}), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
}

TEST(overlay_controller, G_Cancel_ActiveToolGesture_ClearsDraftKeepsTool) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);

    ASSERT_EQ(c.On_primary_press(No_mods(), {120, 120}, {120, 120}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_annotation_gesture());
    ASSERT_FALSE(c.Draft_freehand_points().empty());

    // First Esc: cancels gesture, tool stays selected.
    EXPECT_EQ(c.On_cancel(), OverlayAction::Repaint);
    EXPECT_FALSE(c.State().final_selection.Is_empty());
    EXPECT_FALSE(c.Has_active_annotation_gesture());
    EXPECT_TRUE(c.Draft_freehand_points().empty());
    EXPECT_TRUE(c.Annotations().empty());
    EXPECT_EQ(c.Active_annotation_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Freehand});

    // Second Esc: deselects tool.
    EXPECT_EQ(c.On_cancel(), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
}

TEST(overlay_controller, G_Cancel_ActiveToolGesture_SubsequentMoveAndReleaseAreNoOps) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);

    ASSERT_EQ(c.On_primary_press(No_mods(), {120, 120}, {120, 120}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_annotation_gesture());

    ASSERT_EQ(c.On_cancel(), OverlayAction::Repaint);
    ASSERT_FALSE(c.Has_active_annotation_gesture());
    ASSERT_TRUE(c.Draft_freehand_points().empty());

    // Mouse still physically held down: move and release should be no-ops.
    std::ignore = Move(c, {150, 150});
    EXPECT_TRUE(c.Draft_freehand_points().empty());
    EXPECT_TRUE(c.Annotations().empty());

    std::ignore = Release(c, {200, 200});
    EXPECT_TRUE(c.Annotations().empty());

    // Tool is still armed: a new press should start a fresh gesture.
    ASSERT_EQ(c.Active_annotation_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Freehand});
    ASSERT_EQ(c.On_primary_press(No_mods(), {130, 130}, {130, 130}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    EXPECT_TRUE(c.Has_active_annotation_gesture());
    EXPECT_FALSE(c.Draft_freehand_points().empty());
}

TEST(overlay_controller,
     G_BubbleTool_ShowsSingleDraftOnPressTracksDragAndCommitsAtMouseUp) {
    auto c = Make_controller();
    FakeTextLayoutEngine engine;
    c.Set_text_layout_engine(&engine);
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'N'), OverlayAction::Repaint);

    ASSERT_EQ(c.On_primary_press(No_mods(), {140, 140}, {140, 140}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_annotation_gesture());
    ASSERT_NE(c.Draft_annotation(), nullptr);
    EXPECT_TRUE(c.Annotations().empty());
    EXPECT_EQ(std::get<BubbleAnnotation>(c.Draft_annotation()->data).center,
              (PointPx{140, 140}));

    ASSERT_EQ(c.On_pointer_move(No_mods(), {200, 180}, {200, 180}, std::nullopt, {},
                                std::nullopt, 0, 0),
              OverlayAction::Repaint);
    ASSERT_NE(c.Draft_annotation(), nullptr);
    EXPECT_TRUE(c.Annotations().empty());
    EXPECT_EQ(std::get<BubbleAnnotation>(c.Draft_annotation()->data).center,
              (PointPx{200, 180}));

    EXPECT_EQ(c.On_primary_release(No_mods(), {220, 190}),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_FALSE(c.Has_active_annotation_gesture());
    EXPECT_EQ(c.Draft_annotation(), nullptr);
    ASSERT_EQ(c.Annotations().size(), 1u);
    EXPECT_EQ(std::get<BubbleAnnotation>(c.Annotations()[0].data).center,
              (PointPx{220, 190}));
}

TEST(overlay_controller, G_Cancel_SelectedAnnotation_DeselectsWithoutClearingRegion) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    // Draw a freehand stroke inside the selection.
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_press(No_mods(), {150, 150}, {150, 150}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    std::ignore = c.On_pointer_move(No_mods(), {200, 150}, {200, 150}, std::nullopt, {},
                                    std::nullopt, 0, 0);
    ASSERT_EQ(c.On_primary_release(No_mods(), {200, 150}),
              OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.Annotations().size(), 1u);
    // Deactivate the tool and click the stroke to select it.
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);
    ASSERT_EQ(c.Active_annotation_tool(), std::nullopt);
    ASSERT_EQ(c.On_primary_press(No_mods(), {175, 150}, {175, 150}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    std::ignore = c.On_primary_release(No_mods(), {175, 150});
    ASSERT_NE(c.Selected_annotation(), nullptr);
    ASSERT_FALSE(c.Has_active_annotation_gesture());

    // First ESC: deselects annotation, region stays.
    EXPECT_EQ(c.On_cancel(), OverlayAction::Repaint);
    EXPECT_EQ(c.Selected_annotation(), nullptr);
    EXPECT_FALSE(c.State().final_selection.Is_empty());

    // Second ESC: clears the region.
    EXPECT_EQ(c.On_cancel(), OverlayAction::InvalidateFrozenCache);
    EXPECT_TRUE(c.State().final_selection.Is_empty());
}

TEST(overlay_controller, G_Cancel_AllClear_ReturnsClose) {
    auto c = Make_controller();
    OverlayAction action = c.On_cancel();
    EXPECT_EQ(action, OverlayAction::Close);
}

// ===========================================================================
// Group H — Save / Copy
// ===========================================================================

TEST(overlay_controller, H_SaveDirect_WithSelection) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    EXPECT_EQ(c.On_save_requested(false, false), OverlayAction::SaveDirect);
}

TEST(overlay_controller, H_SaveDirectCopy_WithSelection) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    EXPECT_EQ(c.On_save_requested(false, true), OverlayAction::SaveDirectAndCopyFile);
}

TEST(overlay_controller, H_SaveAs_WithSelection) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    EXPECT_EQ(c.On_save_requested(true, false), OverlayAction::SaveAs);
}

TEST(overlay_controller, H_SaveAsCopy_WithSelection) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    EXPECT_EQ(c.On_save_requested(true, true), OverlayAction::SaveAsAndCopyFile);
}

TEST(overlay_controller, H_Copy_WithSelection) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    EXPECT_EQ(c.On_copy_to_clipboard_requested(), OverlayAction::CopyToClipboard);
}

TEST(overlay_controller, H_Pin_WithSelection) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    EXPECT_EQ(c.On_pin_requested(), OverlayAction::PinToDesktop);
}

TEST(overlay_controller, H_Save_EmptySelection_ReturnsNone) {
    auto c = Make_controller();
    EXPECT_EQ(c.On_save_requested(false, false), OverlayAction::None);
    EXPECT_EQ(c.On_save_requested(true, false), OverlayAction::None);
}

TEST(overlay_controller, H_Copy_EmptySelection_ReturnsNone) {
    auto c = Make_controller();
    EXPECT_EQ(c.On_copy_to_clipboard_requested(), OverlayAction::None);
}

TEST(overlay_controller, H_Pin_EmptySelection_ReturnsNone) {
    auto c = Make_controller();
    EXPECT_EQ(c.On_pin_requested(), OverlayAction::None);
}

// ===========================================================================
// Group I — Snap Edges
// ===========================================================================

TEST(overlay_controller, I_AfterPress_SnapEdgesPopulated) {
    auto c = Make_controller();
    SnapEdges const snap_edges =
        Make_snap_edges(c, {RectPx::From_ltrb(200, 200, 400, 400)});
    std::ignore = c.On_primary_press(No_mods(), {50, 50}, {50, 50}, std::nullopt,
                                     std::nullopt, std::nullopt, {}, snap_edges, 0, 0);
    EXPECT_FALSE(c.State().vertical_edges.empty());
    EXPECT_FALSE(c.State().horizontal_edges.empty());
}

TEST(overlay_controller, I_RefreshSnapEdges_PopulatesBeforeAnyPress) {
    auto c = Make_controller();
    SnapEdges snap_edges = Make_snap_edges(c, {RectPx::From_ltrb(200, 200, 400, 400)});

    c.Refresh_snap_edges(snap_edges, 0, 0);

    EXPECT_FALSE(c.State().vertical_edges.empty());
    EXPECT_FALSE(c.State().horizontal_edges.empty());
}

TEST(overlay_controller, I_SnapEdgesIncludeWindowEdges) {
    auto c = Make_controller();
    SnapEdges const snap_edges =
        Make_snap_edges(c, {RectPx::From_ltrb(200, 100, 400, 300)});
    std::ignore =
        c.On_primary_press(No_mods(), {50, 50}, {50, 50}, std::nullopt, std::nullopt,
                           std::nullopt, {}, snap_edges, 0, 0); // origin 0,0
    auto const &ve = c.State().vertical_edges;
    bool const has_200 =
        std::any_of(ve.begin(), ve.end(),
                    [](SnapEdgeSegmentPx const &edge) { return edge.line == 200; });
    bool const has_400 =
        std::any_of(ve.begin(), ve.end(),
                    [](SnapEdgeSegmentPx const &edge) { return edge.line == 400; });
    EXPECT_TRUE(has_200);
    EXPECT_TRUE(has_400);
}

TEST(overlay_controller, I_DragSnapsToEdge_WithinThreshold) {
    auto c = Make_controller();
    SnapEdges const snap_edges =
        Make_snap_edges(c, {RectPx::From_ltrb(200, 0, 400, 1080)});
    // Start drag far from edge
    std::ignore = c.On_primary_press(No_mods(), {50, 50}, {50, 50}, std::nullopt,
                                     std::nullopt, std::nullopt, {}, snap_edges, 0, 0);
    // Move right side near edge 200 (at 207 — within threshold 10)
    Move(c, {207, 300});
    Release(c, {207, 300});
    EXPECT_EQ(c.State().final_selection.right, 200); // snapped
}

TEST(overlay_controller, I_DragDoesNotSnapToSegmentOutsideVisibleSpan) {
    auto c = Make_controller();
    SnapEdges snap_edges = Make_snap_edges(c);
    snap_edges.vertical.push_back({200, 0, 100});

    std::ignore = c.On_primary_press(No_mods(), {50, 150}, {50, 150}, std::nullopt,
                                     std::nullopt, std::nullopt, {}, snap_edges, 0, 0);
    Move(c, {207, 300});
    Release(c, {207, 300});
    EXPECT_EQ(c.State().final_selection.right, 207);
}

// ===========================================================================
// Group K — Alt key
// ===========================================================================

TEST(overlay_controller, K_AltPress_AlwaysRepaint_NoPreviewChange) {
    auto c = Make_controller();
    OverlayAction action = c.On_modifier_changed(Alt_only(), {}, {}, {}, {}, 0, 0);
    EXPECT_EQ(action, OverlayAction::Repaint);
    EXPECT_FALSE(c.State().modifier_preview); // no preview state change
}

TEST(overlay_controller, K_AltRelease_AlwaysRepaint) {
    auto c = Make_controller();
    // Simulate alt was held, now released
    OverlayAction action = c.On_modifier_changed(No_mods(), {}, {}, {}, {}, 0, 0);
    EXPECT_EQ(action, OverlayAction::Repaint);
}

TEST(overlay_controller, AnnotationToolHotkey_TogglesFreehand) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Freehand});
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
}

TEST(overlay_controller, AnnotationToolHotkey_TogglesHighlighter) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'H'), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Highlighter});
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'H'), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
}

TEST(overlay_controller, AnnotationToolHotkey_TogglesLine) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'L'), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Line});
    EXPECT_EQ(c.Line_arrow_mode(), LineArrowMode::None);
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'L'), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
}

TEST(overlay_controller, AnnotationToolHotkey_TogglesArrowPresetsAndCyclesWithShiftL) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'A'), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Line});
    EXPECT_EQ(c.Line_arrow_mode(), LineArrowMode::End);

    EXPECT_EQ(c.On_annotation_tool_hotkey(L'A', true), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Line});
    EXPECT_EQ(c.Line_arrow_mode(), LineArrowMode::Both);

    EXPECT_EQ(c.On_annotation_tool_hotkey(L'L', true), OverlayAction::Repaint);
    EXPECT_EQ(c.Line_arrow_mode(), LineArrowMode::None);

    EXPECT_EQ(c.On_annotation_tool_hotkey(L'L', true), OverlayAction::Repaint);
    EXPECT_EQ(c.Line_arrow_mode(), LineArrowMode::End);

    EXPECT_EQ(c.On_annotation_tool_hotkey(L'A'), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
}

TEST(overlay_controller, AnnotationToolHotkey_TogglesRectangle) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'R'), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Rectangle});
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'R'), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
}

TEST(overlay_controller, AnnotationToolHotkey_TogglesFilledRectangle) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'R', true), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::FilledRectangle});
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'R', true), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
}

TEST(overlay_controller, AnnotationToolHotkey_TogglesEllipse) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'E'), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Ellipse});
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'E'), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
}

TEST(overlay_controller, AnnotationToolHotkey_TogglesFilledEllipse) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'E', true), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::FilledEllipse});
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'E', true), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
}

TEST(overlay_controller, AnnotationToolHotkey_TogglesText) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'T'), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Text});
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'T'), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
}

TEST(overlay_controller, AnnotationToolHotkey_TogglesObfuscate) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'O'), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Obfuscate});
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'O'), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
}

TEST(overlay_controller, CancelWithActiveTextDraft_CancelsDraftButKeepsToolArmed) {
    auto c = Make_controller();
    FakeTextLayoutEngine engine;
    c.Set_text_layout_engine(&engine);
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'T'), OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {140, 140}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_text_edit());

    c.Active_text_edit()->On_text_input(L"abc");
    EXPECT_EQ(c.On_cancel(), OverlayAction::Repaint);
    EXPECT_FALSE(c.Has_active_text_edit());
    EXPECT_EQ(c.Active_annotation_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Text});
    EXPECT_TRUE(c.Annotations().empty());
}

TEST(overlay_controller, CancelWithActiveTextDraft_DoesNotPushOverlayUndoStack) {
    auto c = Make_controller();
    FakeTextLayoutEngine engine;
    c.Set_text_layout_engine(&engine);
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'T'), OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {140, 140}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_text_edit());

    c.Active_text_edit()->On_text_input(L"seed");
    ASSERT_TRUE(c.Commit_active_text_edit());
    ASSERT_EQ(c.Annotations().size(), 1u);

    ASSERT_EQ(Press(c, {220, 220}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_text_edit());
    c.Active_text_edit()->On_text_input(L"draft");

    EXPECT_EQ(c.On_cancel(), OverlayAction::Repaint);
    EXPECT_FALSE(c.Has_active_text_edit());

    c.Undo();
    EXPECT_TRUE(c.Annotations().empty());

    c.Redo();
    ASSERT_EQ(c.Annotations().size(), 1u);
    EXPECT_EQ(Flatten_text(std::get<TextAnnotation>(c.Annotations()[0].data).runs),
              L"seed");
}

TEST(overlay_controller, AnnotationToolbar_TextDraftStaysVisibleButNonInteractive) {
    auto c = Make_controller();
    FakeTextLayoutEngine engine;
    c.Set_text_layout_engine(&engine);
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'T'), OverlayAction::Repaint);

    EXPECT_TRUE(c.Should_show_annotation_toolbar());
    EXPECT_TRUE(c.Can_interact_with_annotation_toolbar());

    ASSERT_EQ(Press(c, {150, 150}), OverlayAction::Repaint);
    EXPECT_TRUE(c.Should_show_annotation_toolbar());
    EXPECT_FALSE(c.Can_interact_with_annotation_toolbar());
}

TEST(overlay_controller, ToolSizeAdjust_OnlyChangesTextSizeWhileTextToolIsArmed) {
    auto c = Make_controller();
    FakeTextLayoutEngine engine;
    c.Set_text_layout_engine(&engine);

    EXPECT_EQ(c.Adjust_tool_size(1), std::nullopt);
    Press(c, {100, 100});
    Release(c, {300, 300});
    EXPECT_EQ(c.Adjust_tool_size(1), std::nullopt);

    ASSERT_EQ(c.On_annotation_tool_hotkey(L'T'), OverlayAction::Repaint);
    EXPECT_EQ(c.Text_point_size(), 14); // default step 10 = 14 pt
    EXPECT_EQ(c.Adjust_tool_size(1), std::optional<int32_t>{15}); // step 11 = 15 pt
    EXPECT_EQ(c.Text_point_size(), 15);

    ASSERT_EQ(Press(c, {150, 150}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_text_edit());
    EXPECT_EQ(c.Adjust_tool_size(1), std::nullopt);
    EXPECT_EQ(c.Text_point_size(), 15);
}

TEST(overlay_controller, ToolSizeAdjust_IsANoOpDuringAGesture) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {600, 600});

    for (wchar_t const hotkey : {L'B', L'R'}) {
        ASSERT_EQ(c.On_annotation_tool_hotkey(hotkey), OverlayAction::Repaint);
        AnnotationToolId const tool = *c.Active_annotation_tool();
        int32_t const step_before = c.Tool_size_step(tool);

        // Mid-gesture: the wheel and Ctrl+/- change nothing.
        ASSERT_EQ(Press(c, {200, 200}), OverlayAction::Repaint);
        ASSERT_TRUE(c.Has_active_annotation_gesture());
        (void)Move(c, {260, 240});
        EXPECT_EQ(c.Adjust_tool_size(1), std::nullopt);
        EXPECT_EQ(c.Adjust_tool_size(-1), std::nullopt);
        EXPECT_EQ(c.Tool_size_step(tool), step_before);

        // After release it works again.
        (void)Release(c, {300, 300});
        ASSERT_FALSE(c.Has_active_annotation_gesture());
        EXPECT_TRUE(c.Adjust_tool_size(1).has_value());
        EXPECT_EQ(c.Tool_size_step(tool), step_before + 1);
    }
}

TEST(overlay_controller, StyleSetters_AreNoOpsDuringAGesture) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {600, 600});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);
    ASSERT_TRUE(c.Set_brush_smoothing_mode(FreehandSmoothingMode::Smooth));
    COLORREF const brush_color = c.Brush_annotation_color();
    COLORREF const highlighter_color = c.Highlighter_color();
    int32_t const opacity = c.Highlighter_opacity_percent();
    ASSERT_TRUE(c.Set_text_current_font(TextFontChoice::Sans));
    ASSERT_TRUE(c.Set_bubble_current_font(TextFontChoice::Sans));
    COLORREF const other_color = RGB(0x12, 0x34, 0x56);
    int32_t const other_opacity = 40;

    ASSERT_EQ(Press(c, {200, 200}), OverlayAction::Repaint);
    (void)Move(c, {260, 240});
    ASSERT_TRUE(c.Has_active_annotation_gesture());
    EXPECT_FALSE(c.Set_annotation_color(other_color));
    EXPECT_FALSE(c.Set_brush_annotation_color(other_color));
    EXPECT_FALSE(c.Set_highlighter_color(other_color));
    EXPECT_FALSE(c.Set_highlighter_opacity_percent(other_opacity));
    EXPECT_FALSE(c.Set_brush_smoothing_mode(FreehandSmoothingMode::Off));
    EXPECT_FALSE(c.Set_highlighter_smoothing_mode(FreehandSmoothingMode::Off));
    EXPECT_FALSE(c.Set_text_current_font(TextFontChoice::Mono));
    EXPECT_FALSE(c.Set_bubble_current_font(TextFontChoice::Art));
    EXPECT_EQ(c.Brush_annotation_color(), brush_color);
    EXPECT_EQ(c.Highlighter_color(), highlighter_color);
    EXPECT_EQ(c.Highlighter_opacity_percent(), opacity);
    EXPECT_EQ(c.Draft_freehand_smoothing_mode(), FreehandSmoothingMode::Smooth);
    EXPECT_EQ(c.Text_current_font(), TextFontChoice::Sans);
    EXPECT_EQ(c.Bubble_current_font(), TextFontChoice::Sans);

    (void)Release(c, {300, 300});
    EXPECT_TRUE(c.Set_brush_annotation_color(other_color));
    EXPECT_TRUE(c.Set_highlighter_color(other_color));
    EXPECT_TRUE(c.Set_highlighter_opacity_percent(other_opacity));
    EXPECT_TRUE(c.Set_brush_smoothing_mode(FreehandSmoothingMode::Off));
    EXPECT_TRUE(c.Set_highlighter_smoothing_mode(FreehandSmoothingMode::Off));
    EXPECT_TRUE(c.Set_text_current_font(TextFontChoice::Mono));
    EXPECT_TRUE(c.Set_bubble_current_font(TextFontChoice::Art));
    EXPECT_EQ(c.Brush_annotation_color(), other_color);
    EXPECT_EQ(c.Highlighter_color(), other_color);
    EXPECT_EQ(c.Highlighter_opacity_percent(), other_opacity);
    EXPECT_EQ(c.Text_current_font(), TextFontChoice::Mono);
    EXPECT_EQ(c.Bubble_current_font(), TextFontChoice::Art);
    ASSERT_EQ(Press(c, {400, 400}), OverlayAction::Repaint);
    (void)Move(c, {420, 420});
    EXPECT_EQ(c.Draft_freehand_smoothing_mode(), FreehandSmoothingMode::Off);
    (void)Release(c, {420, 420});
}

TEST(overlay_controller, ToolChanges_AreNoOpsDuringAGesture) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {600, 600});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);

    ASSERT_EQ(Press(c, {200, 200}), OverlayAction::Repaint);
    (void)Move(c, {260, 240});
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'R'), OverlayAction::None);
    EXPECT_EQ(c.On_select_annotation_tool(AnnotationToolId::Highlighter),
              OverlayAction::None);
    EXPECT_EQ(c.Active_annotation_tool(), AnnotationToolId::Freehand);

    (void)Release(c, {300, 300});
    EXPECT_EQ(c.On_annotation_tool_hotkey(L'R'), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(), AnnotationToolId::Rectangle);
    EXPECT_EQ(c.On_select_annotation_tool(AnnotationToolId::Highlighter),
              OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(), AnnotationToolId::Highlighter);
}

TEST(overlay_controller, DocumentCommands_AreNoOpsDuringAGesture) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {600, 600});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R'), OverlayAction::Repaint);
    (void)Press(c, {150, 150});
    (void)Move(c, {200, 200});
    (void)Release(c, {200, 200});
    ASSERT_EQ(c.Annotations().size(), 1u);
    // Leave the tool and select the rectangle by its edge.
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R'), OverlayAction::Repaint);
    ASSERT_EQ(c.Active_annotation_tool(), std::nullopt);
    (void)Press(c, {150, 175});
    (void)Release(c, {150, 175});
    ASSERT_EQ(c.Selected_annotation_count(), 1u);

    // Dragging the rectangle: nothing else may act.
    (void)Press(c, {150, 175});
    (void)Move(c, {170, 195});
    ASSERT_TRUE(c.Is_manipulating());
    EXPECT_FALSE(c.Undo());
    EXPECT_FALSE(c.Redo());
    EXPECT_EQ(c.On_save_requested(false, false), OverlayAction::None);
    EXPECT_EQ(c.On_save_requested(true, true), OverlayAction::None);
    EXPECT_EQ(c.On_copy_to_clipboard_requested(), OverlayAction::None);
    EXPECT_EQ(c.On_pin_requested(), OverlayAction::None);
    EXPECT_EQ(c.On_delete_selected_annotation(), OverlayAction::None);
    EXPECT_EQ(c.Annotations().size(), 1u);

    (void)Release(c, {170, 195});
    ASSERT_FALSE(c.Is_manipulating());
    ASSERT_EQ(c.Annotations().size(), 1u);
    EXPECT_EQ(c.On_save_requested(false, false), OverlayAction::SaveDirect);
    EXPECT_EQ(c.On_copy_to_clipboard_requested(), OverlayAction::CopyToClipboard);
    EXPECT_EQ(c.On_pin_requested(), OverlayAction::PinToDesktop);
    ASSERT_EQ(c.Selected_annotation_count(), 1u);
    EXPECT_NE(c.On_delete_selected_annotation(), OverlayAction::None);
    EXPECT_EQ(c.Annotations().size(), 0u);
    EXPECT_TRUE(c.Undo());
    EXPECT_EQ(c.Annotations().size(), 1u);
    EXPECT_TRUE(c.Redo());
    EXPECT_EQ(c.Annotations().size(), 0u);
}

TEST(overlay_controller, IsManipulating_CoversDrawingAndSelectionDrags) {
    auto c = Make_controller();
    EXPECT_FALSE(c.Is_manipulating());
    Press(c, {100, 100});
    (void)Move(c, {300, 300});
    EXPECT_TRUE(c.Is_manipulating()); // selection drag
    Release(c, {600, 600});
    EXPECT_FALSE(c.Is_manipulating());
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);
    (void)Press(c, {200, 200});
    EXPECT_TRUE(c.Is_manipulating()); // drawing
    (void)Release(c, {200, 200});
    EXPECT_FALSE(c.Is_manipulating());
}

TEST(overlay_controller, IsManipulating_CoversMarqueeMoveAndResize) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {600, 600});
    ASSERT_EQ(c.Active_annotation_tool(), std::nullopt);

    // Ctrl-drag inside the selection: annotation marquee.
    (void)Press(c, {300, 300}, Ctrl_only());
    ASSERT_TRUE(c.State().annotation_selection_pending);
    (void)Move(c, {350, 350}, Ctrl_only());
    EXPECT_TRUE(c.Is_manipulating());
    EXPECT_FALSE(c.Undo());
    (void)Release(c, {350, 350}, Ctrl_only());
    EXPECT_FALSE(c.Is_manipulating());

    // Drag inside the selection: selection move.
    (void)Press(c, {300, 300});
    ASSERT_TRUE(c.State().move_dragging);
    (void)Move(c, {320, 320});
    EXPECT_TRUE(c.Is_manipulating());
    EXPECT_FALSE(c.Undo());
    (void)Release(c, {320, 320});
    EXPECT_FALSE(c.Is_manipulating());

    // Drag a selection corner: selection resize.
    RectPx const selection = c.State().final_selection;
    (void)Press(c, selection.Top_left());
    ASSERT_TRUE(c.State().handle_dragging);
    (void)Move(c, {selection.left - 10, selection.top - 10});
    EXPECT_TRUE(c.Is_manipulating());
    EXPECT_FALSE(c.Undo());
    (void)Release(c, {selection.left - 10, selection.top - 10});
    EXPECT_FALSE(c.Is_manipulating());
    EXPECT_TRUE(c.Undo());
}

TEST(overlay_controller, DoublePress_ActsAsAPressWhenAToolIsArmed) {
    auto c = Make_controller();
    EXPECT_FALSE(c.Double_press_is_press()); // no selection yet
    Press(c, {100, 100});
    Release(c, {600, 600});
    EXPECT_FALSE(c.Double_press_is_press()); // no tool: double-click keeps its role

    for (wchar_t const hotkey : {L'B', L'R', L'L'}) {
        ASSERT_EQ(c.On_annotation_tool_hotkey(hotkey), OverlayAction::Repaint);
        ASSERT_TRUE(c.Active_annotation_tool().has_value());
        size_t const count = c.Annotations().size();
        // First click: a press and release at one point.
        (void)Press(c, {200, 200});
        (void)Release(c, {200, 200});
        // The fast second click arrives as a double-click and must start a gesture.
        ASSERT_TRUE(c.Double_press_is_press());
        ASSERT_EQ(Press(c, {300, 300}), OverlayAction::Repaint);
        EXPECT_TRUE(c.Has_active_annotation_gesture());
        (void)Move(c, {340, 330});
        (void)Release(c, {340, 330});
        EXPECT_GT(c.Annotations().size(), count);
        ASSERT_EQ(c.On_annotation_tool_hotkey(hotkey), OverlayAction::Repaint);
        ASSERT_EQ(c.Active_annotation_tool(), std::nullopt);
    }
}

TEST(overlay_controller, DoublePress_WhileTypingIsNotAPress) {
    auto c = Make_controller();
    FakeTextLayoutEngine engine;
    c.Set_text_layout_engine(&engine);
    Press(c, {100, 100});
    Release(c, {600, 600});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'T'), OverlayAction::Repaint);
    EXPECT_TRUE(c.Double_press_is_press());
    ASSERT_EQ(Press(c, {150, 150}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_text_edit());
    EXPECT_FALSE(c.Double_press_is_press());
}

TEST(overlay_controller, BrushRelease_AtTheLastStrokePointAddsNoPoint) {
    // The window releases a brush stroke at the release message's point, which the
    // mouse history already fed as the last stroke point. The release must not add
    // another point; a release elsewhere would.
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {600, 600});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);
    ASSERT_TRUE(c.Set_brush_smoothing_mode(FreehandSmoothingMode::Off));
    std::vector<PointPx> const stroke = {{200, 200}, {210, 205}, {220, 215}};

    (void)Press(c, stroke[0]);
    (void)Move(c, stroke[1]);
    (void)Move(c, stroke[2]);
    (void)Release(c, stroke[2]);
    ASSERT_FALSE(c.Annotations().empty());
    auto const *const at_last =
        std::get_if<FreehandStrokeAnnotation>(&c.Annotations().back().data);
    ASSERT_NE(at_last, nullptr);
    EXPECT_EQ(at_last->points, stroke);

    (void)Press(c, stroke[0]);
    (void)Move(c, stroke[1]);
    (void)Move(c, stroke[2]);
    (void)Release(c, {260, 240});
    auto const *const past_last =
        std::get_if<FreehandStrokeAnnotation>(&c.Annotations().back().data);
    ASSERT_NE(past_last, nullptr);
    EXPECT_EQ(past_last->points.size(), stroke.size() + 1);
}

TEST(overlay_controller, TextEditSession_BlocksEveryStyleChangeButIsNotAManipulation) {
    auto c = Make_controller();
    FakeTextLayoutEngine engine;
    c.Set_text_layout_engine(&engine);
    Press(c, {100, 100});
    Release(c, {600, 600});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'T'), OverlayAction::Repaint);
    COLORREF const color = c.Annotation_color();
    COLORREF const other_color = RGB(0x13, 0x57, 0x9B);
    ASSERT_NE(color, other_color);
    ASSERT_TRUE(c.Set_text_current_font(TextFontChoice::Sans));
    int32_t const opacity = c.Highlighter_opacity_percent();
    int32_t const other_opacity = 30;
    ASSERT_NE(opacity, other_opacity);
    int32_t const text_size = c.Text_point_size();

    ASSERT_EQ(Press(c, {150, 150}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_text_edit());
    // Typing is not a manipulation: text keys and document commands still route.
    EXPECT_FALSE(c.Is_manipulating());
    EXPECT_FALSE(c.Set_annotation_color(other_color));
    EXPECT_FALSE(c.Set_brush_annotation_color(other_color));
    EXPECT_FALSE(c.Set_text_current_font(TextFontChoice::Mono));
    EXPECT_FALSE(c.Set_bubble_current_font(TextFontChoice::Art));
    EXPECT_FALSE(c.Set_highlighter_color(other_color));
    EXPECT_FALSE(c.Set_highlighter_opacity_percent(other_opacity));
    EXPECT_FALSE(c.Set_brush_smoothing_mode(FreehandSmoothingMode::Off));
    EXPECT_FALSE(c.Set_highlighter_smoothing_mode(FreehandSmoothingMode::Off));
    EXPECT_EQ(c.Adjust_tool_size(1), std::nullopt);
    EXPECT_EQ(c.Annotation_color(), color);
    EXPECT_EQ(c.Text_current_font(), TextFontChoice::Sans);
    EXPECT_EQ(c.Highlighter_opacity_percent(), opacity);
    EXPECT_EQ(c.Text_point_size(), text_size);

    c.Cancel_text_draft();
    ASSERT_FALSE(c.Has_active_text_edit());
    EXPECT_TRUE(c.Set_annotation_color(other_color));
    EXPECT_TRUE(c.Set_text_current_font(TextFontChoice::Mono));
    EXPECT_TRUE(c.Set_highlighter_opacity_percent(other_opacity));
    EXPECT_TRUE(c.Set_brush_smoothing_mode(FreehandSmoothingMode::Off));
    EXPECT_TRUE(c.Set_highlighter_smoothing_mode(FreehandSmoothingMode::Off));
    EXPECT_TRUE(c.Adjust_tool_size(1).has_value());
    EXPECT_EQ(c.Annotation_color(), other_color);
    EXPECT_EQ(c.Text_current_font(), TextFontChoice::Mono);
    EXPECT_EQ(c.Highlighter_opacity_percent(), other_opacity);
    EXPECT_GT(c.Text_point_size(), text_size);
}

TEST(overlay_controller, StyleSetters_AreNoOpsDuringASelectionDrag) {
    auto c = Make_controller();
    COLORREF const before = c.Brush_annotation_color();
    COLORREF const other_color = RGB(0x65, 0x43, 0x21);
    ASSERT_NE(before, other_color);
    Press(c, {100, 100});
    (void)Move(c, {300, 300});
    EXPECT_FALSE(c.Set_brush_annotation_color(other_color));
    EXPECT_EQ(c.Brush_annotation_color(), before);
    Release(c, {600, 600});
    EXPECT_TRUE(c.Set_brush_annotation_color(other_color));
    EXPECT_EQ(c.Brush_annotation_color(), other_color);
}

TEST(overlay_controller, DraftLocalUndoRedo_DoesNotPushOverlayUndoStack) {
    auto c = Make_controller();
    FakeTextLayoutEngine engine;
    c.Set_text_layout_engine(&engine);
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'T'), OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {140, 140}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_text_edit());

    c.Active_text_edit()->On_text_input(L"seed");
    ASSERT_TRUE(c.Commit_active_text_edit());
    ASSERT_EQ(c.Annotations().size(), 1u);

    ASSERT_EQ(Press(c, {220, 220}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_text_edit());
    c.Active_text_edit()->On_text_input(L"draft");
    EXPECT_EQ(Flatten_text(c.Active_text_edit()->Build_view().annotation->runs),
              L"draft");

    c.Active_text_edit()->Undo();
    EXPECT_EQ(Flatten_text(c.Active_text_edit()->Build_view().annotation->runs), L"");

    c.Active_text_edit()->Redo();
    EXPECT_EQ(Flatten_text(c.Active_text_edit()->Build_view().annotation->runs),
              L"draft");

    c.Cancel_text_draft();
    EXPECT_FALSE(c.Has_active_text_edit());

    c.Undo();
    EXPECT_TRUE(c.Annotations().empty());

    c.Redo();
    ASSERT_EQ(c.Annotations().size(), 1u);
    EXPECT_EQ(Flatten_text(std::get<TextAnnotation>(c.Annotations()[0].data).runs),
              L"seed");
}

TEST(overlay_controller, SetToolSizeStep_UpdatesTextSizeWithoutArmingTool) {
    auto c = Make_controller();

    EXPECT_EQ(c.Text_point_size(), 14); // default step 10 = 14 pt
    c.Set_tool_size_step(AnnotationToolId::Text, 12);
    EXPECT_EQ(c.Text_point_size(), 16); // step 12 = 16 pt
    c.Set_tool_size_step(AnnotationToolId::Text, 50);
    EXPECT_EQ(c.Text_point_size(), 288); // step 50 = 288 pt
}

TEST(overlay_controller, TextTool_OutsideClickOnEmptyDraftStartsNewDraftWithoutCommit) {
    auto c = Make_controller();
    FakeTextLayoutEngine engine;
    c.Set_text_layout_engine(&engine);
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'T'), OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {140, 140}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_text_edit());
    ASSERT_NE(c.Active_text_edit()->Build_view().annotation, nullptr);
    EXPECT_EQ(c.Active_text_edit()->Build_view().annotation->origin,
              (PointPx{151, 150}));

    EXPECT_EQ(Press(c, {220, 220}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_text_edit());
    ASSERT_NE(c.Active_text_edit()->Build_view().annotation, nullptr);
    EXPECT_EQ(c.Active_text_edit()->Build_view().annotation->origin,
              (PointPx{231, 230}));
    EXPECT_TRUE(c.Annotations().empty());
}

TEST(overlay_controller, TextTool_OutsideClickOnNonEmptyDraftCommitsAndStartsNewDraft) {
    auto c = Make_controller();
    FakeTextLayoutEngine engine;
    c.Set_text_layout_engine(&engine);
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'T'), OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {140, 140}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_text_edit());

    c.Active_text_edit()->On_text_input(L"abc");
    EXPECT_EQ(Press(c, {220, 220}), OverlayAction::InvalidateFrozenCache);

    ASSERT_EQ(c.Annotations().size(), 1u);
    EXPECT_EQ(c.Annotations()[0].Kind(), AnnotationKind::Text);
    EXPECT_EQ(Flatten_text(std::get<TextAnnotation>(c.Annotations()[0].data).runs),
              L"abc");
    ASSERT_TRUE(c.Has_active_text_edit());
    ASSERT_NE(c.Active_text_edit()->Build_view().annotation, nullptr);
    EXPECT_EQ(c.Active_text_edit()->Build_view().annotation->origin,
              (PointPx{231, 230}));
}

TEST(overlay_controller, TextTool_BorderClickOnEmptyDraftStartsNewDraftWithoutResize) {
    auto c = Make_controller();
    FakeTextLayoutEngine engine;
    c.Set_text_layout_engine(&engine);
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'T'), OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {140, 140}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_text_edit());

    EXPECT_EQ(Press(c, {100, 160}), OverlayAction::Repaint);
    EXPECT_TRUE(c.Annotations().empty());
    EXPECT_FALSE(c.State().handle_dragging);
    EXPECT_FALSE(c.State().move_dragging);
    ASSERT_TRUE(c.Has_active_text_edit());
    ASSERT_NE(c.Active_text_edit()->Build_view().annotation, nullptr);
    EXPECT_EQ(c.Active_text_edit()->Build_view().annotation->origin,
              (PointPx{111, 170}));
}

TEST(overlay_controller, TextTool_BorderClickOnNonEmptyDraftCommitsAndStartsNewDraft) {
    auto c = Make_controller();
    FakeTextLayoutEngine engine;
    c.Set_text_layout_engine(&engine);
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'T'), OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {140, 140}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_text_edit());

    c.Active_text_edit()->On_text_input(L"abc");
    EXPECT_EQ(Press(c, {100, 160}), OverlayAction::InvalidateFrozenCache);

    ASSERT_EQ(c.Annotations().size(), 1u);
    EXPECT_EQ(c.Annotations()[0].Kind(), AnnotationKind::Text);
    EXPECT_EQ(Flatten_text(std::get<TextAnnotation>(c.Annotations()[0].data).runs),
              L"abc");
    EXPECT_FALSE(c.State().handle_dragging);
    EXPECT_FALSE(c.State().move_dragging);
    ASSERT_TRUE(c.Has_active_text_edit());
    ASSERT_NE(c.Active_text_edit()->Build_view().annotation, nullptr);
    EXPECT_EQ(c.Active_text_edit()->Build_view().annotation->origin,
              (PointPx{111, 170}));
}

TEST(overlay_controller, ToolSizeAdjust_IgnoresWhenNoToolArmed) {
    auto c = Make_controller();

    EXPECT_EQ(c.Adjust_tool_size(1), std::nullopt);
    Press(c, {100, 100});
    Release(c, {300, 300});
    EXPECT_EQ(c.Adjust_tool_size(1), std::nullopt);
}

TEST(overlay_controller, ToolSizeAdjust_ClampsAndReturnsFreehandPhysicalPx) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);

    // default step 2 = 2 px for freehand
    EXPECT_EQ(c.Tool_size_step(AnnotationToolId::Freehand),
              StrokeStyle::kDefaultWidthPx);
    EXPECT_EQ(c.Adjust_tool_size(1), std::optional<int32_t>{3});
    EXPECT_EQ(c.Adjust_tool_size(100), std::optional<int32_t>{50});
    EXPECT_EQ(c.Adjust_tool_size(1), std::nullopt);
    EXPECT_EQ(c.Adjust_tool_size(-100), std::optional<int32_t>{1});
}

TEST(overlay_controller, ToolSizeAdjust_AppliesToHighlighterTool) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'H'), OverlayAction::Repaint);

    // default step 10, physical = step + 10 = 20 px
    EXPECT_EQ(c.Tool_physical_size(AnnotationToolId::Highlighter), 20);
    EXPECT_EQ(c.Adjust_tool_size(1), std::optional<int32_t>{21});
    EXPECT_EQ(c.Adjust_tool_size(-2), std::optional<int32_t>{19});
}

TEST(overlay_controller, ToolSizeAdjust_AppliesToLineTool) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'L'), OverlayAction::Repaint);

    EXPECT_EQ(c.Tool_size_step(AnnotationToolId::Line), StrokeStyle::kDefaultWidthPx);
    EXPECT_EQ(c.Adjust_tool_size(1), std::optional<int32_t>{3});
    EXPECT_EQ(c.Adjust_tool_size(-2), std::optional<int32_t>{1});
}

TEST(overlay_controller, ToolSizeAdjust_AppliesToArrowPresetOnLineTool) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'A'), OverlayAction::Repaint);

    EXPECT_EQ(c.Tool_size_step(AnnotationToolId::Line), StrokeStyle::kDefaultWidthPx);
    EXPECT_EQ(c.Adjust_tool_size(2), std::optional<int32_t>{4});
    EXPECT_EQ(c.Adjust_tool_size(-3), std::optional<int32_t>{1});
}

TEST(overlay_controller, ToolSizeAdjust_AppliesToRectangleTool) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R'), OverlayAction::Repaint);

    EXPECT_EQ(c.Tool_size_step(AnnotationToolId::Rectangle),
              StrokeStyle::kDefaultWidthPx);
    EXPECT_EQ(c.Adjust_tool_size(2), std::optional<int32_t>{4});
    EXPECT_EQ(c.Adjust_tool_size(-3), std::optional<int32_t>{1});
}

TEST(overlay_controller, ToolSizeAdjust_AppliesToEllipseTool) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'E'), OverlayAction::Repaint);

    EXPECT_EQ(c.Tool_size_step(AnnotationToolId::Ellipse),
              StrokeStyle::kDefaultWidthPx);
    EXPECT_EQ(c.Adjust_tool_size(2), std::optional<int32_t>{4});
    EXPECT_EQ(c.Adjust_tool_size(-3), std::optional<int32_t>{1});
}

TEST(overlay_controller, ToolSizeAdjust_IgnoresFilledRectangleTool) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R', true), OverlayAction::Repaint);

    EXPECT_EQ(c.Adjust_tool_size(1), std::nullopt);
}

TEST(overlay_controller, ToolSizeAdjust_IgnoresFilledEllipseTool) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'E', true), OverlayAction::Repaint);

    EXPECT_EQ(c.Adjust_tool_size(1), std::nullopt);
}

TEST(overlay_controller, ToolSizeAdjust_ChangesTextSizeWhenTextToolArmed) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'T'), OverlayAction::Repaint);

    // default step 10 = 14 pt; +1 → step 11 = 15 pt
    EXPECT_EQ(c.Adjust_tool_size(1), std::optional<int32_t>{15});
}

TEST(overlay_controller, ToolSizeAdjust_AppliesToBubbleTool) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'N'), OverlayAction::Repaint);

    // default step 10, physical = step + 20 = 30 px
    EXPECT_EQ(c.Tool_physical_size(AnnotationToolId::Bubble), 30);
    EXPECT_EQ(c.Adjust_tool_size(2), std::optional<int32_t>{32});
    EXPECT_EQ(c.Adjust_tool_size(-3), std::optional<int32_t>{29});
}

TEST(overlay_controller, ToolSizeAdjust_AppliesToObfuscateTool) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'O'), OverlayAction::Repaint);

    EXPECT_EQ(c.Tool_physical_size(AnnotationToolId::Obfuscate), 10);
    EXPECT_EQ(c.Adjust_tool_size(2), std::optional<int32_t>{12});
    EXPECT_EQ(c.Adjust_tool_size(-20), std::optional<int32_t>{1});
}

TEST(overlay_controller,
     AnnotationToolbar_FreehandStrokeStaysVisibleButNonInteractive) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);

    EXPECT_TRUE(c.Should_show_annotation_toolbar());
    EXPECT_TRUE(c.Can_interact_with_annotation_toolbar());

    ASSERT_EQ(c.On_primary_press(No_mods(), {120, 120}, {120, 120}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    EXPECT_TRUE(c.Should_show_annotation_toolbar());
    EXPECT_FALSE(c.Can_interact_with_annotation_toolbar());

    EXPECT_EQ(c.On_primary_release(No_mods(), {140, 140}),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_TRUE(c.Should_show_annotation_toolbar());
    EXPECT_TRUE(c.Can_interact_with_annotation_toolbar());
}

TEST(overlay_controller, AnnotationToolbar_MoveAndResizeHideToolbar) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    ASSERT_TRUE(c.Should_show_annotation_toolbar());
    ASSERT_TRUE(c.Can_interact_with_annotation_toolbar());

    ASSERT_EQ(c.On_primary_press(No_mods(), {200, 200}, {200, 200}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    EXPECT_FALSE(c.Should_show_annotation_toolbar());
    EXPECT_FALSE(c.Can_interact_with_annotation_toolbar());
    EXPECT_EQ(c.On_primary_release(No_mods(), {220, 220}), OverlayAction::Repaint);
    EXPECT_TRUE(c.Should_show_annotation_toolbar());

    ASSERT_EQ(c.On_primary_press(No_mods(), {100, 100}, {100, 100}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    EXPECT_FALSE(c.Should_show_annotation_toolbar());
    EXPECT_FALSE(c.Can_interact_with_annotation_toolbar());
    EXPECT_EQ(c.On_primary_release(No_mods(), {90, 90}), OverlayAction::Repaint);
    EXPECT_TRUE(c.Should_show_annotation_toolbar());
    EXPECT_TRUE(c.Can_interact_with_annotation_toolbar());
}

TEST(overlay_controller,
     AnnotationToolbar_AnnotationDragStaysVisibleButNonInteractive) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'L'), OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_press(No_mods(), {140, 140}, {140, 140}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_pointer_move(No_mods(), {220, 180}, {220, 180}, std::nullopt, {},
                                std::nullopt, 0, 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(No_mods(), {220, 180}),
              OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.Annotations().size(), 1u);
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'L'), OverlayAction::Repaint);
    ASSERT_EQ(c.Active_annotation_tool(), std::nullopt);

    ASSERT_TRUE(c.Should_show_annotation_toolbar());
    ASSERT_EQ(c.On_primary_press(No_mods(), {180, 160}, {180, 160}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    EXPECT_TRUE(c.Is_annotation_dragging());
    EXPECT_TRUE(c.Should_show_annotation_toolbar());
    EXPECT_FALSE(c.Can_interact_with_annotation_toolbar());
    EXPECT_EQ(c.On_primary_release(No_mods(), {180, 160}), OverlayAction::None);
    EXPECT_TRUE(c.Should_show_annotation_toolbar());
    EXPECT_TRUE(c.Can_interact_with_annotation_toolbar());
}

TEST(overlay_controller, ActiveAnnotationTool_BorderPressStillStartsResize) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'L'), OverlayAction::Repaint);

    EXPECT_EQ(c.On_primary_press(No_mods(), {100, 100}, {100, 100}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    EXPECT_TRUE(c.State().handle_dragging);
    EXPECT_FALSE(c.Has_active_annotation_gesture());
}

TEST(overlay_controller, SelectedLineHandleDragTakesPriorityOverAnnotationMove) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    ASSERT_EQ(c.On_annotation_tool_hotkey(L'L'), OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_press(No_mods(), {140, 140}, {140, 140}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_pointer_move(No_mods(), {200, 180}, {200, 180}, std::nullopt, {},
                                std::nullopt, 0, 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(No_mods(), {200, 180}),
              OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.Annotations().size(), 1u);
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'L'), OverlayAction::Repaint);
    ASSERT_EQ(c.Active_annotation_tool(), std::nullopt);

    // First click selects the line and starts an ordinary annotation drag. Releasing
    // without movement preserves selection so the endpoint handles become active.
    ASSERT_EQ(c.On_primary_press(No_mods(), {170, 160}, {170, 160}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_TRUE(c.Is_annotation_dragging());
    ASSERT_EQ(c.On_primary_release(No_mods(), {170, 160}), OverlayAction::None);
    ASSERT_FALSE(c.Is_annotation_dragging());

    ASSERT_EQ(c.On_primary_press(No_mods(), {140, 140}, {140, 140}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    EXPECT_TRUE(c.Has_active_annotation_edit());
    EXPECT_EQ(
        c.Active_annotation_edit_handle(),
        std::optional<AnnotationEditHandleKind>{AnnotationEditHandleKind::LineStart});
    EXPECT_FALSE(c.Is_annotation_dragging());
}

TEST(overlay_controller, ActiveAnnotationTool_DiscardsSelectedAnnotation) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    ASSERT_EQ(c.On_annotation_tool_hotkey(L'L'), OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_press(No_mods(), {140, 140}, {140, 140}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_pointer_move(No_mods(), {220, 180}, {220, 180}, std::nullopt, {},
                                std::nullopt, 0, 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(No_mods(), {220, 180}),
              OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'L'), OverlayAction::Repaint);

    ASSERT_EQ(c.On_primary_press(No_mods(), {180, 160}, {180, 160}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(No_mods(), {180, 160}), OverlayAction::None);
    ASSERT_NE(c.Selected_annotation(), nullptr);
    EXPECT_TRUE(c.Should_show_selected_annotation_handles());

    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R'), OverlayAction::Repaint);
    EXPECT_EQ(c.Selected_annotation(), nullptr);
    EXPECT_FALSE(c.Should_show_selected_annotation_handles());
}

TEST(overlay_controller,
     MultiSelection_CtrlClickTogglesMembershipAndSuppressesHandles) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {320, 240});

    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R', true), OverlayAction::Repaint);
    Draw_filled_rectangle(c, {120, 120}, {160, 160});
    Draw_filled_rectangle(c, {200, 120}, {240, 160});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R', true), OverlayAction::Repaint);

    ASSERT_EQ(c.On_primary_press(No_mods(), {130, 130}, {130, 130}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(No_mods(), {130, 130}), OverlayAction::None);
    EXPECT_EQ(c.Selected_annotation_count(), 1u);
    EXPECT_TRUE(c.Should_show_selected_annotation_handles());

    ASSERT_EQ(c.On_primary_press(Ctrl_only(), {210, 130}, {210, 130}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(Ctrl_only(), {210, 130}), OverlayAction::Repaint);
    EXPECT_EQ(c.Selected_annotation_count(), 2u);
    EXPECT_TRUE(c.Has_selected_annotations());
    EXPECT_EQ(c.Selected_annotation(), nullptr);
    EXPECT_FALSE(c.Should_show_selected_annotation_handles());

    ASSERT_EQ(c.On_primary_press(Ctrl_only(), {210, 130}, {210, 130}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(Ctrl_only(), {210, 130}), OverlayAction::Repaint);
    EXPECT_EQ(c.Selected_annotation_count(), 1u);
    EXPECT_TRUE(c.Should_show_selected_annotation_handles());
}

TEST(overlay_controller, MultiSelection_CtrlDragAddsTouchedAnnotationsOnTouch) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {360, 260});

    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R', true), OverlayAction::Repaint);
    Draw_filled_rectangle(c, {120, 120}, {160, 160});
    Draw_filled_rectangle(c, {220, 120}, {260, 160});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R', true), OverlayAction::Repaint);

    ASSERT_EQ(c.On_primary_press(No_mods(), {130, 130}, {130, 130}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(No_mods(), {130, 130}), OverlayAction::None);
    EXPECT_EQ(c.Selected_annotation_count(), 1u);

    ASSERT_EQ(c.On_primary_press(Ctrl_only(), {210, 110}, {210, 110}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_pointer_move(Ctrl_only(), {245, 150}, {245, 150}, std::nullopt, {},
                                std::nullopt, 0, 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(Ctrl_only(), {245, 150}), OverlayAction::Repaint);
    EXPECT_EQ(c.Selected_annotation_count(), 2u);
    EXPECT_FALSE(c.Should_show_selected_annotation_handles());
}

TEST(overlay_controller,
     MultiSelection_CtrlDragLiveRectCanExtendOutsideCaptureSelection) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {360, 260});

    ASSERT_EQ(c.On_primary_press(Ctrl_only(), {330, 220}, {330, 220}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_pointer_move(Ctrl_only(), {420, 320}, {420, 320}, std::nullopt, {},
                                std::nullopt, 0, 0),
              OverlayAction::Repaint);

    EXPECT_TRUE(c.State().annotation_selection_dragging);
    EXPECT_EQ(c.State().annotation_selection_live_rect,
              (RectPx::From_ltrb(330, 220, 420, 320)));
    EXPECT_GT(c.State().annotation_selection_live_rect.right,
              c.State().final_selection.right);
    EXPECT_GT(c.State().annotation_selection_live_rect.bottom,
              c.State().final_selection.bottom);
}

TEST(overlay_controller, MultiSelection_GroupMoveStartsFromEmptyUnionInterior) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {360, 260});

    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R', true), OverlayAction::Repaint);
    Draw_filled_rectangle(c, {120, 120}, {160, 160});
    Draw_filled_rectangle(c, {220, 120}, {260, 160});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R', true), OverlayAction::Repaint);

    ASSERT_EQ(c.On_primary_press(No_mods(), {130, 130}, {130, 130}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(No_mods(), {130, 130}), OverlayAction::None);
    ASSERT_EQ(c.On_primary_press(Ctrl_only(), {230, 130}, {230, 130}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(Ctrl_only(), {230, 130}), OverlayAction::Repaint);
    ASSERT_EQ(c.Selected_annotation_count(), 2u);

    ASSERT_EQ(c.On_primary_press(No_mods(), {190, 130}, {190, 130}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    EXPECT_TRUE(c.Is_annotation_dragging());
    ASSERT_EQ(c.On_pointer_move(No_mods(), {200, 140}, {200, 140}, std::nullopt, {},
                                std::nullopt, 0, 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(No_mods(), {200, 140}),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_FALSE(c.Is_annotation_dragging());
    ASSERT_EQ(c.Annotations().size(), 2u);
    EXPECT_EQ(std::get<RectangleAnnotation>(c.Annotations()[0].data).outer_bounds,
              (RectPx::From_ltrb(130, 130, 171, 171)));
    EXPECT_EQ(std::get<RectangleAnnotation>(c.Annotations()[1].data).outer_bounds,
              (RectPx::From_ltrb(230, 130, 271, 171)));
}

TEST(overlay_controller,
     AnnotationToolbar_LineEndpointDragStaysVisibleButNonInteractive) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'L'), OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_press(No_mods(), {140, 140}, {140, 140}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_pointer_move(No_mods(), {220, 180}, {220, 180}, std::nullopt, {},
                                std::nullopt, 0, 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(No_mods(), {220, 180}),
              OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.Annotations().size(), 1u);
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'L'), OverlayAction::Repaint);

    ASSERT_EQ(c.On_primary_press(No_mods(), {180, 160}, {180, 160}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    ASSERT_EQ(c.On_primary_release(No_mods(), {180, 160}), OverlayAction::None);

    ASSERT_TRUE(c.Should_show_annotation_toolbar());
    ASSERT_EQ(c.On_primary_press(No_mods(), {140, 140}, {140, 140}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    EXPECT_TRUE(c.Has_active_annotation_edit());
    EXPECT_EQ(
        c.Active_annotation_edit_handle(),
        std::optional<AnnotationEditHandleKind>{AnnotationEditHandleKind::LineStart});
    EXPECT_TRUE(c.Should_show_annotation_toolbar());
    EXPECT_FALSE(c.Can_interact_with_annotation_toolbar());
    EXPECT_EQ(c.On_pointer_move(No_mods(), {120, 130}, {120, 130}, std::nullopt, {},
                                std::nullopt, 0, 0),
              OverlayAction::Repaint);
    EXPECT_EQ(c.On_primary_release(No_mods(), {120, 130}),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_TRUE(c.Should_show_annotation_toolbar());
    EXPECT_TRUE(c.Can_interact_with_annotation_toolbar());
}

TEST(overlay_controller, DirectToolSelectionAndToolbarViews_RequireCaptureSelection) {
    auto c = Make_controller();

    EXPECT_TRUE(c.Build_annotation_toolbar_button_views().empty());
    EXPECT_EQ(c.On_select_annotation_tool(AnnotationToolId::Text), OverlayAction::None);

    Press(c, {100, 100});
    Release(c, {300, 300});

    std::vector<AnnotationToolbarButtonView> const inactive_views =
        c.Build_annotation_toolbar_button_views();
    ASSERT_EQ(inactive_views.size(), 10u);
    EXPECT_FALSE(inactive_views.empty());

    // Selecting Line expands the inline group (10 -> 13 buttons).
    EXPECT_EQ(c.On_select_annotation_tool(AnnotationToolId::Line),
              OverlayAction::Repaint);
    EXPECT_EQ(c.Build_annotation_toolbar_button_views().size(), 13u);
    EXPECT_EQ(c.On_select_line_arrow_preset(LineArrowMode::Start),
              OverlayAction::Repaint);
    EXPECT_EQ(c.Line_arrow_mode(), LineArrowMode::Start);
    EXPECT_EQ(c.Build_annotation_toolbar_button_views().size(), 13u);
    EXPECT_EQ(c.On_select_line_arrow_preset(LineArrowMode::Start),
              OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
    EXPECT_EQ(c.Build_annotation_toolbar_button_views().size(), 10u);

    EXPECT_EQ(c.On_select_annotation_tool(AnnotationToolId::Text),
              OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(),
              std::optional<AnnotationToolId>{AnnotationToolId::Text});

    std::vector<AnnotationToolbarButtonView> const active_views =
        c.Build_annotation_toolbar_button_views();
    auto const it = std::find_if(active_views.begin(), active_views.end(),
                                 [](AnnotationToolbarButtonView const &view) {
                                     return view.id == AnnotationToolId::Text;
                                 });
    ASSERT_NE(it, active_views.end());
    EXPECT_TRUE(it->active);

    EXPECT_EQ(c.On_select_annotation_tool(AnnotationToolId::Text),
              OverlayAction::Repaint);
    EXPECT_EQ(c.Active_annotation_tool(), std::nullopt);
}

TEST(overlay_controller, SetterWrappers_UpdateFontsColorsAndHighlighterOpacity) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    EXPECT_TRUE(c.Set_text_current_font(TextFontChoice::Mono));
    EXPECT_TRUE(c.Set_bubble_current_font(TextFontChoice::Art));
    EXPECT_TRUE(c.Set_brush_annotation_color(RGB(0x11, 0x22, 0x33)));

    EXPECT_EQ(c.Text_current_font(), TextFontChoice::Mono);
    EXPECT_EQ(c.Bubble_current_font(), TextFontChoice::Art);
    EXPECT_EQ(c.Brush_annotation_color(), RGB(0x11, 0x22, 0x33));

    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Freehand),
              OverlayAction::Repaint);
    EXPECT_TRUE(c.Set_annotation_color(RGB(0x44, 0x55, 0x66)));
    EXPECT_EQ(c.Annotation_color(), RGB(0x44, 0x55, 0x66));
    EXPECT_EQ(c.Brush_annotation_color(), RGB(0x44, 0x55, 0x66));

    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Highlighter),
              OverlayAction::Repaint);
    EXPECT_TRUE(c.Set_annotation_color(RGB(0x77, 0x88, 0x99)));
    EXPECT_EQ(c.Annotation_color(), RGB(0x77, 0x88, 0x99));
    EXPECT_EQ(c.Highlighter_color(), RGB(0x77, 0x88, 0x99));

    EXPECT_TRUE(c.Set_highlighter_color(RGB(0xAA, 0xBB, 0xCC)));
    EXPECT_EQ(c.Highlighter_color(), RGB(0xAA, 0xBB, 0xCC));

    EXPECT_TRUE(
        c.Set_highlighter_opacity_percent(StrokeStyle::kMaxOpacityPercent + 10));
    EXPECT_EQ(c.Highlighter_opacity_percent(), StrokeStyle::kMaxOpacityPercent);
}

TEST(overlay_controller, SpellCheckService_IsUsedByTextDrafts) {
    auto c = Make_controller();
    FakeTextLayoutEngine engine;
    FakeSpellCheckService spell_service;
    spell_service.errors_to_return = {SpellError{0, 4}};
    c.Set_text_layout_engine(&engine);
    c.Set_spell_check_service(&spell_service);

    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Text),
              OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {140, 140}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_text_edit());

    c.Active_text_edit()->On_text_input(L"helo");
    TextDraftView const view = c.Active_text_edit()->Build_view();
    ASSERT_EQ(view.spell_errors.size(), 1u);
    EXPECT_EQ(view.spell_errors[0].start_utf16, 0);
    EXPECT_EQ(view.spell_errors[0].length_utf16, 4);
}

TEST(overlay_controller,
     DeleteSelectedAnnotation_WrapperInvalidatesFrozenCacheAndUndoRedoWorks) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::FilledRectangle),
              OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {120, 120}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {170, 170}), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, {170, 170}), OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.Annotations().size(), 1u);

    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::FilledRectangle),
              OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {140, 140}), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, {140, 140}), OverlayAction::None);
    EXPECT_EQ(c.Selected_annotation_count(), 1u);

    EXPECT_EQ(c.On_delete_selected_annotation(), OverlayAction::InvalidateFrozenCache);
    EXPECT_TRUE(c.Annotations().empty());

    c.Undo();
    ASSERT_EQ(c.Annotations().size(), 1u);
    EXPECT_EQ(c.Selected_annotation_count(), 1u);

    c.Redo();
    EXPECT_TRUE(c.Annotations().empty());
}

TEST(overlay_controller, PrimaryDoublePress_BeginsTextEditForSelectedTextAnnotation) {
    auto c = Make_controller();
    OpaqueTextLayoutEngine engine;
    c.Set_text_layout_engine(&engine);

    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Text),
              OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {140, 140}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_text_edit());
    c.Active_text_edit()->On_text_input(L"abc");
    ASSERT_TRUE(c.Commit_active_text_edit());
    ASSERT_EQ(c.Annotations().size(), 1u);
    TextAnnotation const &annotation =
        std::get<TextAnnotation>(c.Annotations()[0].data);
    PointPx const click_point{annotation.visual_bounds.left + 1,
                              annotation.visual_bounds.top + 1};

    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Text),
              OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_annotation_at(click_point));
    ASSERT_EQ(Press(c, click_point), OverlayAction::Repaint);
    std::ignore = Release(c, click_point);
    ASSERT_EQ(c.Selected_annotation_count(), 1u);

    EXPECT_EQ(c.On_primary_double_press(click_point),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_TRUE(c.Has_active_text_edit());
    EXPECT_TRUE(c.Editing_annotation_id().has_value());
}

TEST(overlay_controller, HighlighterDraftWrappers_ExposeSmoothingStyleAndStraighten) {
    auto c = Make_controller();
    Press(c, {100, 100});
    Release(c, {300, 300});

    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Highlighter),
              OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {120, 120}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {140, 130}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {160, 150}), OverlayAction::Repaint);

    std::optional<StrokeStyle> const style = c.Draft_freehand_style();
    ASSERT_TRUE(style.has_value());
    if (!style.has_value()) {
        return;
    }
    StrokeStyle const &style_value = style.value();
    EXPECT_EQ(style_value.opacity_percent, c.Highlighter_opacity_percent());
    EXPECT_EQ(c.Draft_freehand_smoothing_mode(), FreehandSmoothingMode::Smooth);
    ASSERT_GT(c.Draft_freehand_points().size(), 2u);

    EXPECT_TRUE(c.Straighten_highlighter_stroke());
    ASSERT_EQ(c.Draft_freehand_points().size(), 2u);
    EXPECT_EQ(c.Draft_freehand_points().front(), (PointPx{120, 120}));
    EXPECT_EQ(c.Draft_freehand_points().back(), (PointPx{160, 150}));
}

TEST(overlay_controller,
     HitTargetBoundsAndObfuscatePreviewWrappersReflectSelectionState) {
    auto c = Make_controller();
    FakeObfuscateSourceProvider source_provider;
    c.Set_obfuscate_source_provider(&source_provider);

    Press(c, {100, 100});
    Release(c, {300, 300});

    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Line),
              OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {140, 140}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {220, 180}), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, {220, 180}), OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Line),
              OverlayAction::Repaint);

    ASSERT_EQ(Press(c, {180, 160}), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, {180, 160}), OverlayAction::None);
    EXPECT_TRUE(c.Has_annotation_at({180, 160}));
    EXPECT_TRUE(c.Selected_annotation_bounds().has_value());
    EXPECT_EQ(c.Annotation_edit_target_at({140, 140}),
              (std::optional<AnnotationEditTarget>{
                  AnnotationEditTarget{1, AnnotationEditTargetKind::LineStartHandle}}));

    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Obfuscate),
              OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {210, 210}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {250, 250}), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, {250, 250}), OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Obfuscate),
              OverlayAction::Repaint);

    ASSERT_EQ(Press(c, {220, 220}), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, {220, 220}), OverlayAction::None);
    EXPECT_TRUE(c.Active_obfuscate_preview_indices().empty());

    ASSERT_EQ(Press(c, {220, 220}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {240, 240}), OverlayAction::Repaint);
    EXPECT_EQ(c.Active_obfuscate_preview_indices(), (std::vector<size_t>{1}));
    EXPECT_EQ(Release(c, {240, 240}), OverlayAction::InvalidateFrozenCache);
}

TEST(overlay_controller, FailedObfuscateRebuildClosesTheOverlay) {
    auto c = Make_controller();
    FakeObfuscateSourceProvider source_provider;
    c.Set_obfuscate_source_provider(&source_provider);
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Obfuscate),
              OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {210, 210}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {250, 250}), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, {250, 250}), OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Obfuscate),
              OverlayAction::Repaint);
    std::vector<Annotation> const before(c.Annotations().begin(),
                                         c.Annotations().end());

    // Moving the obfuscate, then its rebuild fails at the release.
    ASSERT_EQ(Press(c, {220, 220}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {240, 240}), OverlayAction::Repaint);
    source_provider.fail = true;
    EXPECT_EQ(Release(c, {240, 240}), OverlayAction::FailClose);
    EXPECT_TRUE(std::ranges::equal(c.Annotations(), before));

    // A capture rebuild (Ctrl+K) that cannot rebuild the obfuscates reports it, so
    // the window closes the overlay.
    EXPECT_FALSE(c.Recompute_obfuscates());
    source_provider.fail = false;
    EXPECT_TRUE(c.Recompute_obfuscates());
}

TEST(overlay_controller, UndoAndRedoRebuildObfuscatesFromTheCurrentSource) {
    auto c = Make_controller();
    FakeObfuscateSourceProvider source_provider;
    c.Set_obfuscate_source_provider(&source_provider);
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Obfuscate),
              OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {210, 210}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {250, 250}), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, {250, 250}), OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Obfuscate),
              OverlayAction::Repaint);
    // Move it once: the move command holds the raster built from the first source.
    ASSERT_EQ(Press(c, {220, 220}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {240, 240}), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, {240, 240}), OverlayAction::InvalidateFrozenCache);

    auto const first_pixel = [&c] {
        return std::get<ObfuscateAnnotation>(c.Annotations()[0].data)
            .premultiplied_bgra.Front();
    };
    ASSERT_EQ(first_pixel(), 0xCC);

    // The source changes (Ctrl+K): the rebuild bypasses the undo stack.
    source_provider.fill = 0x33;
    ASSERT_TRUE(c.Recompute_obfuscates());
    ASSERT_EQ(first_pixel(), 0x33);

    ASSERT_TRUE(c.Undo());
    EXPECT_EQ(first_pixel(), 0x33);
    ASSERT_TRUE(c.Redo());
    EXPECT_EQ(first_pixel(), 0x33);

    // A failed rebuild after a step reports it, so the window closes the overlay.
    source_provider.fail = true;
    ASSERT_TRUE(c.Undo());
    EXPECT_TRUE(c.Obfuscate_rebuild_failed());
}

TEST(overlay_controller, UndoRebuildsOnlyTheObfuscatesItsStepCanChange) {
    auto c = Make_controller();
    FakeObfuscateSourceProvider source_provider;
    c.Set_obfuscate_source_provider(&source_provider);
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Obfuscate),
              OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {210, 210}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {230, 230}), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, {230, 230}), OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(Press(c, {260, 260}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {290, 290}), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, {290, 290}), OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Obfuscate),
              OverlayAction::Repaint);
    // Move the first one a little: the second one is far from it.
    ASSERT_EQ(Press(c, {220, 220}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {222, 222}), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, {222, 222}), OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.Annotations().size(), 2u);

    // The source changes (Ctrl+K), then the move is undone: only the moved
    // obfuscate came back with a recorded raster.
    source_provider.fill = 0x33;
    ASSERT_TRUE(c.Recompute_obfuscates());
    source_provider.requests = 0;
    ASSERT_TRUE(c.Undo());
    EXPECT_FALSE(c.Obfuscate_rebuild_failed());
    EXPECT_EQ(source_provider.requests, 1u);
    for (Annotation const &annotation : c.Annotations()) {
        EXPECT_EQ(
            std::get<ObfuscateAnnotation>(annotation.data).premultiplied_bgra.Front(),
            0x33);
    }
}

TEST(overlay_controller, SelectionStepThatRebuildsEveryObfuscateRebuildsThemOnce) {
    auto c = Make_controller();
    FakeObfuscateSourceProvider source_provider;
    c.Set_obfuscate_source_provider(&source_provider);
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Obfuscate),
              OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {210, 210}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {250, 250}), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, {250, 250}), OverlayAction::InvalidateFrozenCache);

    // As a selection undo that switches the source: the window's restore rebuilds
    // every obfuscate from inside the step. Pushing it applies the later state (the
    // source as it is); undoing it switches to other pixels.
    c.Push_command(std::make_unique<ModificationCommand<int>>(
        "Switch source",
        [&c, &source_provider](int const &state) {
            source_provider.fill = state == 0 ? 0x33 : 0xCC;
            (void)c.Recompute_obfuscates();
        },
        0, 1));
    ASSERT_EQ(std::get<ObfuscateAnnotation>(c.Annotations()[0].data)
                  .premultiplied_bgra.Front(),
              0xCC);
    source_provider.requests = 0;
    ASSERT_TRUE(c.Undo());
    EXPECT_FALSE(c.Obfuscate_rebuild_failed());
    EXPECT_EQ(source_provider.requests, 1u);
    EXPECT_EQ(std::get<ObfuscateAnnotation>(c.Annotations()[0].data)
                  .premultiplied_bgra.Front(),
              0x33);
}

TEST(overlay_controller, NewObfuscateWhoseRasterCannotBeBuiltClosesTheOverlay) {
    auto c = Make_controller();
    FakeObfuscateSourceProvider source_provider;
    c.Set_obfuscate_source_provider(&source_provider);
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Obfuscate),
              OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {210, 210}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {250, 250}), OverlayAction::Repaint);
    source_provider.fail = true;
    EXPECT_EQ(Release(c, {250, 250}), OverlayAction::FailClose);
    EXPECT_TRUE(c.Annotations().empty());
}

TEST(overlay_controller, DeleteWhoseObfuscateRebuildFailsClosesTheOverlay) {
    auto c = Make_controller();
    FakeObfuscateSourceProvider source_provider;
    c.Set_obfuscate_source_provider(&source_provider);
    Press(c, {100, 100});
    Release(c, {300, 300});
    // A line under an obfuscate: deleting the line rebuilds the obfuscate.
    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Line),
              OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {140, 140}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {220, 180}), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, {220, 180}), OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Obfuscate),
              OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {130, 130}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {180, 160}), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, {180, 160}), OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Obfuscate),
              OverlayAction::Repaint);
    ASSERT_EQ(c.Annotations().size(), 2u);
    std::vector<Annotation> const before(c.Annotations().begin(),
                                         c.Annotations().end());

    // Select the line alone (outside the obfuscate's bounds), then delete it.
    ASSERT_EQ(Press(c, {210, 175}), OverlayAction::Repaint);
    (void)Release(c, {210, 175});
    ASSERT_EQ(c.Selected_annotation_count(), 1u);
    source_provider.fail = true;
    EXPECT_EQ(c.On_delete_selected_annotation(), OverlayAction::FailClose);
    EXPECT_TRUE(std::ranges::equal(c.Annotations(), before));
}

// A failure ends a capture; it must not close the next one. The flag the window reads
// after a text commit starts clear in every session and at every text commit.
TEST(overlay_controller, ObfuscateFailureFlagDoesNotOutliveItsCapture) {
    auto c = Make_controller();
    FakeObfuscateSourceProvider source_provider;
    c.Set_obfuscate_source_provider(&source_provider);
    Press(c, {100, 100});
    Release(c, {300, 300});
    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Obfuscate),
              OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {210, 210}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {250, 250}), OverlayAction::Repaint);
    source_provider.fail = true;
    ASSERT_EQ(Release(c, {250, 250}), OverlayAction::FailClose);
    ASSERT_TRUE(c.Obfuscate_rebuild_failed());

    c.Reset_for_session(Single_monitor());
    EXPECT_FALSE(c.Obfuscate_rebuild_failed());
}

// ===========================================================================
// Pointer moves repaint only when something drawn changed (gf-491)
// ===========================================================================

namespace {

void Select_default_region(OverlayController &c) {
    Press(c, {100, 100});
    Release(c, {500, 400});
}

void Add_two_filled_rectangles(OverlayController &c) {
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R', true), OverlayAction::Repaint);
    Draw_filled_rectangle(c, {120, 120}, {160, 160});
    Draw_filled_rectangle(c, {220, 120}, {260, 160});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R', true), OverlayAction::Repaint);
}

void Select_annotation_at(OverlayController &c, PointPx pt) {
    ASSERT_EQ(Press(c, pt), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, pt), OverlayAction::None);
    ASSERT_EQ(c.Selected_annotation_count(), 1u);
}

} // namespace

TEST(overlay_controller, PointerMove_IdleHoverOverSelectionReturnsNone) {
    auto c = Make_controller();
    Select_default_region(c);
    EXPECT_EQ(Move(c, {200, 200}), OverlayAction::None);
    EXPECT_EQ(Move(c, {201, 203}), OverlayAction::None);
    EXPECT_EQ(Move(c, {201, 203}), OverlayAction::None);
}

TEST(overlay_controller, PointerMove_IdleHoverWithSelectedAnnotationReturnsNone) {
    auto c = Make_controller();
    Select_default_region(c);
    Add_two_filled_rectangles(c);
    Select_annotation_at(c, {130, 130});

    EXPECT_EQ(Move(c, {300, 300}), OverlayAction::None);
    EXPECT_EQ(Move(c, {140, 140}), OverlayAction::None); // over the annotation
}

TEST(overlay_controller, PointerMove_BeforeSelectionLeavesCursorGuidesToWindow) {
    auto c = Make_controller();
    EXPECT_TRUE(c.Cursor_guides_visible());
    // The crosshair follows the cursor: the window repaints for it, not the
    // controller.
    EXPECT_EQ(Move(c, {10, 10}), OverlayAction::None);
    EXPECT_EQ(Move(c, {20, 30}), OverlayAction::None);
}

TEST(overlay_controller, CursorGuidesVisible_MatchesPaintRule) {
    auto c = Make_controller();
    EXPECT_TRUE(c.Cursor_guides_visible());
    Press(c, {100, 100});
    EXPECT_TRUE(c.Cursor_guides_visible()); // magnifier at the dragged corner
    Release(c, {300, 300});
    EXPECT_FALSE(c.Cursor_guides_visible());

    auto preview = Make_controller();
    std::ignore = preview.On_modifier_changed(Shift_only(), {500, 300}, {}, {},
                                              std::optional<size_t>{0u}, 0, 0);
    ASSERT_TRUE(preview.State().modifier_preview);
    EXPECT_FALSE(preview.Cursor_guides_visible());
}

TEST(overlay_controller, PointerMove_SelectionDragRepaintsOnlyWhenRectChanges) {
    auto c = Make_controller();
    Press(c, {100, 100});
    EXPECT_EQ(Move(c, {300, 300}), OverlayAction::Repaint);
    EXPECT_EQ(Move(c, {300, 300}), OverlayAction::None);
    EXPECT_EQ(Move(c, {310, 300}), OverlayAction::Repaint);
}

TEST(overlay_controller, PointerMove_MoveDragRepaintsOnlyWhenRectChanges) {
    auto c = Make_controller();
    Select_default_region(c);
    ASSERT_EQ(Press(c, {300, 250}), OverlayAction::Repaint);
    ASSERT_TRUE(c.State().move_dragging);
    EXPECT_EQ(Move(c, {320, 260}), OverlayAction::Repaint);
    EXPECT_EQ(Move(c, {320, 260}), OverlayAction::None);
}

TEST(overlay_controller, PointerMove_HandleDragRepaintsOnlyWhenRectChanges) {
    auto c = Make_controller();
    Select_default_region(c);
    ASSERT_EQ(Press(c, {100, 100}), OverlayAction::Repaint);
    ASSERT_TRUE(c.State().handle_dragging);
    EXPECT_EQ(Move(c, {50, 50}), OverlayAction::Repaint);
    EXPECT_EQ(Move(c, {50, 50}), OverlayAction::None);
}

TEST(overlay_controller,
     PointerMove_AnnotationMarqueeRepaintsPastThresholdAndOnGrowth) {
    auto c = Make_controller();
    Select_default_region(c);
    ASSERT_EQ(c.On_primary_press(Ctrl_only(), {200, 200}, {200, 200}, std::nullopt,
                                 std::nullopt, std::nullopt, {}, Make_snap_edges(c), 0,
                                 0),
              OverlayAction::Repaint);
    // The first move with Ctrl held repaints for the modifier change alone.
    EXPECT_EQ(Move(c, {200, 200}, Ctrl_only()), OverlayAction::Repaint);
    EXPECT_EQ(Move(c, {201, 200}, Ctrl_only()), OverlayAction::None); // below threshold
    EXPECT_EQ(Move(c, {260, 260}, Ctrl_only()), OverlayAction::Repaint);
    EXPECT_TRUE(c.State().annotation_selection_dragging);
    EXPECT_EQ(Move(c, {260, 260}, Ctrl_only()), OverlayAction::None);
    EXPECT_EQ(Move(c, {280, 260}, Ctrl_only()), OverlayAction::Repaint);
}

TEST(overlay_controller, PointerMove_ShiftPreviewRepaintsWhenMonitorChanges) {
    auto c = Make_controller(Dual_same_dpi());
    auto shift_move = [&c](PointPx pt, size_t monitor) {
        return c.On_pointer_move(Shift_only(), pt, pt, std::nullopt, {},
                                 std::optional<size_t>{monitor}, 0, 0);
    };
    EXPECT_EQ(shift_move({500, 300}, 0), OverlayAction::Repaint); // Shift pressed
    EXPECT_TRUE(c.State().modifier_preview);
    EXPECT_EQ(shift_move({600, 300}, 0), OverlayAction::None);
    EXPECT_EQ(shift_move({2500, 300}, 1), OverlayAction::Repaint);
}

TEST(overlay_controller, PointerMove_CtrlPreviewRepaintsWhenWindowRectChanges) {
    auto c = Make_controller();
    auto ctrl_move = [&c](PointPx pt, RectPx window) {
        return c.On_pointer_move(Ctrl_only(), pt, pt, std::optional<RectPx>{window}, {},
                                 std::nullopt, 0, 0);
    };
    RectPx const first = RectPx::From_ltrb(0, 50, 400, 300);
    RectPx const second = RectPx::From_ltrb(500, 50, 900, 300);
    EXPECT_EQ(ctrl_move({100, 100}, first), OverlayAction::Repaint);
    EXPECT_EQ(ctrl_move({120, 110}, first), OverlayAction::None);
    EXPECT_EQ(ctrl_move({600, 110}, second), OverlayAction::Repaint);
}

TEST(overlay_controller, PointerMove_ModifierChangeAloneRepaints) {
    auto c = Make_controller();
    EXPECT_EQ(Move(c, {300, 300}), OverlayAction::None);
    // Alt down: paint stops snapping the crosshair, with no state change here.
    EXPECT_EQ(Move(c, {300, 300}, Alt_only()), OverlayAction::Repaint);
    EXPECT_EQ(Move(c, {300, 300}, Alt_only()), OverlayAction::None); // key repeat
    EXPECT_EQ(Move(c, {300, 300}), OverlayAction::Repaint);          // Alt up

    std::ignore = Move(c, {300, 300}, Alt_only());
    c.Reset_for_session(Single_monitor());
    EXPECT_EQ(Move(c, {300, 300}), OverlayAction::None); // stored mods reset
}

TEST(overlay_controller, PointerMove_RectangleDraftRepaintsOnlyWhenItChanges) {
    auto c = Make_controller();
    Select_default_region(c);
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R'), OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {150, 150}), OverlayAction::Repaint);
    EXPECT_EQ(Move(c, {200, 200}), OverlayAction::Repaint);
    EXPECT_EQ(Move(c, {200, 200}), OverlayAction::None);
    EXPECT_EQ(Move(c, {210, 200}), OverlayAction::Repaint);
}

TEST(overlay_controller, PointerMove_FreehandRepaintsOnlyForNewPoints) {
    auto c = Make_controller();
    Select_default_region(c);
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'B'), OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {150, 150}), OverlayAction::Repaint);
    EXPECT_EQ(Move(c, {160, 155}), OverlayAction::Repaint);
    EXPECT_EQ(Move(c, {160, 155}), OverlayAction::None); // duplicate point
    EXPECT_EQ(Move(c, {170, 158}), OverlayAction::Repaint);
}

TEST(overlay_controller, PointerMove_AnnotationMoveEditRepaintsOnlyWhenItMoves) {
    auto c = Make_controller();
    Select_default_region(c);
    Add_two_filled_rectangles(c);
    Select_annotation_at(c, {130, 130});

    ASSERT_EQ(Press(c, {130, 130}), OverlayAction::Repaint);
    EXPECT_EQ(Move(c, {140, 135}), OverlayAction::Repaint);
    EXPECT_EQ(Move(c, {140, 135}), OverlayAction::None);
}

TEST(overlay_controller, SelectedAnnotationEditTarget_IgnoresUnselectedAnnotations) {
    auto c = Make_controller();
    Select_default_region(c);
    Add_two_filled_rectangles(c);

    // Nothing selected: the full lookup finds the annotation; the cursor-shape
    // lookup does not scan the document for it.
    EXPECT_TRUE(c.Annotation_edit_target_at({240, 140}).has_value());
    EXPECT_FALSE(c.Selected_annotation_edit_target_at({240, 140}).has_value());

    Select_annotation_at(c, {130, 130});
    uint64_t const selected_id = c.Selected_annotation()->id;

    EXPECT_EQ(c.Selected_annotation_edit_target_at({140, 140}),
              (std::optional<AnnotationEditTarget>{
                  AnnotationEditTarget{selected_id, AnnotationEditTargetKind::Body}}));
    // Over the other, unselected annotation: no target from the selection lookup.
    EXPECT_FALSE(c.Selected_annotation_edit_target_at({240, 140}).has_value());
    EXPECT_TRUE(c.Annotation_edit_target_at({240, 140}).has_value());
}

TEST(overlay_controller, UndoStack_CapsHistoryAtDefaultLimitAndHandlesEmptySteps) {
    auto c = Make_controller();
    EXPECT_FALSE(c.Can_undo());
    EXPECT_FALSE(c.Can_redo());
    EXPECT_TRUE(c.Undo());
    EXPECT_TRUE(c.Redo());
    EXPECT_FALSE(c.Last_history_step_changed_annotations());

    int value = 0;
    constexpr int push_count = 128;
    for (int i = 0; i < push_count; ++i) {
        int const before = i;
        int const after = i + 1;
        c.Push_command(std::make_unique<ModificationCommand<int>>(
            "Step", [&value](int next) { value = next; }, before, after));
    }
    value = push_count;

    size_t undo_steps = 0;
    while (c.Can_undo()) {
        ASSERT_TRUE(c.Undo());
        EXPECT_FALSE(c.Last_history_step_changed_annotations());
        ++undo_steps;
    }
    EXPECT_EQ(undo_steps, 100u);
    EXPECT_EQ(value, push_count - 100);
    EXPECT_FALSE(c.Can_undo());
    EXPECT_TRUE(c.Can_redo());
}

// ===========================================================================
// Issue #46 — Overlay state integrity regressions
// ===========================================================================

TEST(overlay_controller, G_Cancel_AnnotationMoveEdit_RevertsWithoutDeselecting) {
    auto c = Make_controller();
    Select_default_region(c);

    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R', true), OverlayAction::Repaint);
    Draw_filled_rectangle(c, {120, 120}, {160, 160});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R', true), OverlayAction::Repaint);
    ASSERT_EQ(c.Active_annotation_tool(), std::nullopt);
    ASSERT_EQ(c.Annotations().size(), 1u);
    RectPx const original_bounds =
        std::get<RectangleAnnotation>(c.Annotations()[0].data).outer_bounds;

    ASSERT_EQ(Press(c, {130, 130}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_annotation_edit());
    ASSERT_TRUE(c.Is_annotation_dragging());
    ASSERT_EQ(Move(c, {180, 190}), OverlayAction::Repaint);
    EXPECT_NE(std::get<RectangleAnnotation>(c.Annotations()[0].data).outer_bounds,
              original_bounds);

    // First Esc cancels the active move and reverts geometry without deselecting.
    EXPECT_EQ(c.On_cancel(), OverlayAction::Repaint);
    EXPECT_FALSE(c.Has_active_annotation_edit());
    EXPECT_FALSE(c.Is_annotation_dragging());
    EXPECT_FALSE(c.Is_manipulating());
    EXPECT_EQ(c.Selected_annotation_count(), 1u);
    EXPECT_FALSE(c.State().final_selection.Is_empty());
    EXPECT_EQ(std::get<RectangleAnnotation>(c.Annotations()[0].data).outer_bounds,
              original_bounds);

    // Subsequent move/release while mouse is still held down are no-ops.
    EXPECT_EQ(Move(c, {220, 220}), OverlayAction::None);
    EXPECT_EQ(Release(c, {220, 220}), OverlayAction::None);
    EXPECT_EQ(std::get<RectangleAnnotation>(c.Annotations()[0].data).outer_bounds,
              original_bounds);

    // Second Esc deselects the annotation while keeping the selection.
    EXPECT_EQ(c.On_cancel(), OverlayAction::Repaint);
    EXPECT_EQ(c.Selected_annotation_count(), 0u);
    EXPECT_FALSE(c.State().final_selection.Is_empty());

    // Third Esc clears the selection and annotations.
    EXPECT_EQ(c.On_cancel(), OverlayAction::InvalidateFrozenCache);
    EXPECT_TRUE(c.State().final_selection.Is_empty());
    EXPECT_TRUE(c.Annotations().empty());
}

TEST(overlay_controller,
     G_Cancel_AnnotationResizeHandleEdit_RevertsBoundsAndPreservesSelection) {
    auto c = Make_controller();
    Select_default_region(c);

    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R', true), OverlayAction::Repaint);
    Draw_filled_rectangle(c, {120, 120}, {180, 180});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R', true), OverlayAction::Repaint);
    ASSERT_EQ(c.Annotations().size(), 1u);
    RectPx const original_bounds =
        std::get<RectangleAnnotation>(c.Annotations()[0].data).outer_bounds;

    Select_annotation_at(c, {150, 150});
    ASSERT_EQ(Press(c, {180, 150}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_annotation_edit());
    EXPECT_EQ(c.Active_annotation_edit_handle(),
              std::optional<AnnotationEditHandleKind>{
                  AnnotationEditHandleKind::RectangleRight});
    ASSERT_EQ(Move(c, {240, 150}), OverlayAction::Repaint);
    EXPECT_NE(std::get<RectangleAnnotation>(c.Annotations()[0].data).outer_bounds,
              original_bounds);

    EXPECT_EQ(c.On_cancel(), OverlayAction::Repaint);
    EXPECT_FALSE(c.Has_active_annotation_edit());
    EXPECT_EQ(c.Active_annotation_edit_handle(), std::nullopt);
    EXPECT_EQ(c.Selected_annotation_count(), 1u);
    EXPECT_EQ(std::get<RectangleAnnotation>(c.Annotations()[0].data).outer_bounds,
              original_bounds);

    EXPECT_EQ(Move(c, {260, 150}), OverlayAction::None);
    EXPECT_EQ(Release(c, {260, 150}), OverlayAction::None);
    EXPECT_EQ(std::get<RectangleAnnotation>(c.Annotations()[0].data).outer_bounds,
              original_bounds);
}

TEST(overlay_controller,
     G_Cancel_LineEndpointHandleEdit_RevertsEndpointAndPreservesSelection) {
    auto c = Make_controller();
    Select_default_region(c);

    ASSERT_EQ(c.On_annotation_tool_hotkey(L'L'), OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {140, 140}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {220, 180}), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, {220, 180}), OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'L'), OverlayAction::Repaint);
    ASSERT_EQ(c.Annotations().size(), 1u);

    Select_annotation_at(c, {180, 160});
    ASSERT_EQ(Press(c, {220, 180}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_annotation_edit());
    EXPECT_EQ(
        c.Active_annotation_edit_handle(),
        std::optional<AnnotationEditHandleKind>{AnnotationEditHandleKind::LineEnd});
    ASSERT_EQ(Move(c, {280, 210}), OverlayAction::Repaint);
    EXPECT_EQ(std::get<LineAnnotation>(c.Annotations()[0].data).end,
              (PointPx{280, 210}));

    EXPECT_EQ(c.On_cancel(), OverlayAction::Repaint);
    EXPECT_FALSE(c.Has_active_annotation_edit());
    EXPECT_EQ(c.Selected_annotation_count(), 1u);
    LineAnnotation const &line = std::get<LineAnnotation>(c.Annotations()[0].data);
    EXPECT_EQ(line.start, (PointPx{140, 140}));
    EXPECT_EQ(line.end, (PointPx{220, 180}));

    EXPECT_EQ(Move(c, {300, 220}), OverlayAction::None);
    EXPECT_EQ(Release(c, {300, 220}), OverlayAction::None);
    EXPECT_EQ(std::get<LineAnnotation>(c.Annotations()[0].data).end,
              (PointPx{220, 180}));
}

TEST(overlay_controller,
     G_Cancel_MultiSelectionMoveEdit_RevertsBothWithAndWithoutMovement) {
    auto c = Make_controller();
    Select_default_region(c);
    Add_two_filled_rectangles(c);
    ASSERT_EQ(c.Annotations().size(), 2u);
    RectPx const first_original =
        std::get<RectangleAnnotation>(c.Annotations()[0].data).outer_bounds;
    RectPx const second_original =
        std::get<RectangleAnnotation>(c.Annotations()[1].data).outer_bounds;

    Select_annotation_at(c, {130, 130});
    ASSERT_EQ(Press(c, {230, 130}, Ctrl_only()), OverlayAction::Repaint);
    ASSERT_EQ(Release(c, {230, 130}, Ctrl_only()), OverlayAction::Repaint);
    ASSERT_EQ(c.Selected_annotation_count(), 2u);

    // Cancel before any pointer movement: ends drag without dropping selection.
    ASSERT_EQ(Press(c, {190, 130}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_annotation_edit());
    EXPECT_EQ(c.On_cancel(), OverlayAction::Repaint);
    EXPECT_FALSE(c.Has_active_annotation_edit());
    EXPECT_EQ(c.Selected_annotation_count(), 2u);
    EXPECT_EQ(Release(c, {190, 130}), OverlayAction::None);

    // Cancel after dragging: reverts both annotations and preserves selection.
    ASSERT_EQ(Press(c, {190, 130}), OverlayAction::Repaint);
    ASSERT_EQ(Move(c, {230, 170}), OverlayAction::Repaint);
    EXPECT_NE(std::get<RectangleAnnotation>(c.Annotations()[0].data).outer_bounds,
              first_original);
    EXPECT_NE(std::get<RectangleAnnotation>(c.Annotations()[1].data).outer_bounds,
              second_original);

    EXPECT_EQ(c.On_cancel(), OverlayAction::Repaint);
    EXPECT_FALSE(c.Has_active_annotation_edit());
    EXPECT_EQ(c.Selected_annotation_count(), 2u);
    EXPECT_EQ(std::get<RectangleAnnotation>(c.Annotations()[0].data).outer_bounds,
              first_original);
    EXPECT_EQ(std::get<RectangleAnnotation>(c.Annotations()[1].data).outer_bounds,
              second_original);
    EXPECT_EQ(Release(c, {230, 170}), OverlayAction::None);
}

TEST(overlay_controller,
     G_Cancel_FinalSelection_ClearsUndoStackSoUndoDoesNotResurrectAnnotations) {
    auto c = Make_controller();
    OverlaySelectionState const empty_state = c.Selection_state();
    Select_default_region(c);
    OverlaySelectionState const first_selection = c.Selection_state();
    c.Push_command(std::make_unique<ModificationCommand<OverlaySelectionState>>(
        "Draw selection",
        [&c](OverlaySelectionState const &state) { c.Restore_selection_state(state); },
        empty_state, first_selection));

    Add_two_filled_rectangles(c);
    Select_annotation_at(c, {230, 130});
    ASSERT_EQ(c.On_delete_selected_annotation(), OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.Annotations().size(), 1u);
    ASSERT_TRUE(c.Can_undo());

    // Clearing selection with Escape clears annotations and resets undo/redo history.
    EXPECT_EQ(c.On_cancel(), OverlayAction::InvalidateFrozenCache);
    EXPECT_TRUE(c.State().final_selection.Is_empty());
    EXPECT_TRUE(c.Annotations().empty());
    EXPECT_FALSE(c.Can_undo());
    EXPECT_FALSE(c.Can_redo());

    EXPECT_TRUE(c.Undo());
    EXPECT_TRUE(c.State().final_selection.Is_empty());
    EXPECT_TRUE(c.Annotations().empty());

    EXPECT_TRUE(c.Redo());
    EXPECT_TRUE(c.State().final_selection.Is_empty());
    EXPECT_TRUE(c.Annotations().empty());

    // Also verify pending redo commands are discarded when Escape clears selection.
    Select_default_region(c);
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R', true), OverlayAction::Repaint);
    Draw_filled_rectangle(c, {120, 120}, {160, 160});
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'R', true), OverlayAction::Repaint);
    ASSERT_TRUE(c.Undo());
    ASSERT_TRUE(c.Can_redo());

    EXPECT_EQ(c.On_cancel(), OverlayAction::InvalidateFrozenCache);
    EXPECT_FALSE(c.Can_undo());
    EXPECT_FALSE(c.Can_redo());
    EXPECT_TRUE(c.Redo());
    EXPECT_TRUE(c.State().final_selection.Is_empty());
    EXPECT_TRUE(c.Annotations().empty());
}

TEST(overlay_controller,
     G_Cancel_TextReedit_ReturnsInvalidateFrozenCacheAndPreservesOriginal) {
    auto c = Make_controller();
    OpaqueTextLayoutEngine engine;
    c.Set_text_layout_engine(&engine);

    Select_default_region(c);
    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Text),
              OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {140, 140}), OverlayAction::Repaint);
    ASSERT_TRUE(c.Has_active_text_edit());
    c.Active_text_edit()->On_text_input(L"hello");
    ASSERT_TRUE(c.Commit_active_text_edit());
    ASSERT_EQ(c.Annotations().size(), 1u);

    TextAnnotation const &committed = std::get<TextAnnotation>(c.Annotations()[0].data);
    PointPx const hit_point{committed.visual_bounds.left + 1,
                            committed.visual_bounds.top + 1};

    ASSERT_EQ(c.On_select_annotation_tool(AnnotationToolId::Text),
              OverlayAction::Repaint);
    Select_annotation_at(c, hit_point);
    ASSERT_EQ(c.On_primary_double_press(hit_point),
              OverlayAction::InvalidateFrozenCache);
    ASSERT_TRUE(c.Has_active_text_edit());
    ASSERT_TRUE(c.Editing_annotation_id().has_value());

    c.Active_text_edit()->On_text_input(L" world");
    EXPECT_EQ(c.On_cancel(), OverlayAction::InvalidateFrozenCache);
    EXPECT_FALSE(c.Has_active_text_edit());
    EXPECT_FALSE(c.Editing_annotation_id().has_value());
    EXPECT_EQ(c.Selected_annotation_count(), 1u);
    ASSERT_EQ(c.Annotations().size(), 1u);
    EXPECT_EQ(Flatten_text(std::get<TextAnnotation>(c.Annotations()[0].data).runs),
              L"hello");

    // Emptying text during re-edit and clicking outside also restores the hidden
    // original text, so frozen cache must be invalidated.
    ASSERT_EQ(c.On_primary_double_press(hit_point),
              OverlayAction::InvalidateFrozenCache);
    ASSERT_TRUE(c.Has_active_text_edit());
    c.Active_text_edit()->On_select_all();
    c.Active_text_edit()->On_delete(false);
    EXPECT_EQ(Press(c, {450, 350}), OverlayAction::InvalidateFrozenCache);
    EXPECT_FALSE(c.Has_active_text_edit());
    EXPECT_FALSE(c.Editing_annotation_id().has_value());
    ASSERT_EQ(c.Annotations().size(), 1u);
    EXPECT_EQ(Flatten_text(std::get<TextAnnotation>(c.Annotations()[0].data).runs),
              L"hello");
}

TEST(overlay_controller, LineSplineMagneticRail_AltHoverAltDragCancelRemoveAndUndo) {
    constexpr int32_t line_start_x = 140;
    constexpr int32_t line_end_x = 460;
    constexpr int32_t line_y = 260;
    constexpr int32_t mid_x = 300;
    constexpr int32_t bent_y = 180;
    constexpr int32_t second_x = 380;
    constexpr int32_t second_y = 210;

    auto c = Make_controller();
    Select_default_region(c);

    // Draw a straight arrow (A) and disarm back to default select mode.
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'A'), OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {line_start_x, line_y}), OverlayAction::Repaint);
    (void)Move(c, {line_end_x, line_y});
    ASSERT_EQ(Release(c, {line_end_x, line_y}), OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'A'), OverlayAction::Repaint);
    ASSERT_EQ(c.Annotations().size(), 1u);

    // Select the arrow.
    Select_annotation_at(c, {mid_x, line_y});
    ASSERT_EQ(c.Selected_annotation_count(), 1u);

    // Hovering without Alt shows no rail preview.
    (void)Move(c, {mid_x, line_y});
    EXPECT_EQ(c.Line_rail_preview_point(), std::nullopt);

    // Holding pure Alt over the line shows the Magnetic Rail '+' preview snapped on it.
    OverlayModifierState alt_mods{};
    alt_mods.alt = true;
    EXPECT_EQ(Move(c, {mid_x, line_y + 3}, alt_mods), OverlayAction::Repaint);
    EXPECT_EQ(c.Line_rail_preview_point(), (std::optional<PointPx>{{mid_x, line_y}}));

    // Ctrl+Alt does not trigger the rail preview.
    OverlayModifierState ctrl_alt_mods{};
    ctrl_alt_mods.ctrl = true;
    ctrl_alt_mods.alt = true;
    EXPECT_EQ(Move(c, {mid_x, line_y}, ctrl_alt_mods), OverlayAction::Repaint);
    EXPECT_EQ(c.Line_rail_preview_point(), std::nullopt);

    // Alt+drag inserts and bends a control point in one atomic undo step.
    ASSERT_EQ(Press(c, {mid_x, line_y + 2}, alt_mods), OverlayAction::Repaint);
    EXPECT_TRUE(c.Has_active_annotation_edit());
    EXPECT_EQ(c.Highlighted_line_control_point_index(), std::optional<size_t>{0u});
    (void)Move(c, {mid_x, bent_y}, alt_mods);
    ASSERT_EQ(Release(c, {mid_x, bent_y}, alt_mods),
              OverlayAction::InvalidateFrozenCache);
    {
        auto const &line = std::get<LineAnnotation>(c.Annotations()[0].data);
        EXPECT_TRUE(line.Is_spline());
        ASSERT_EQ(line.control_points.size(), 1u);
        EXPECT_EQ(line.control_points[0], (PointPx{mid_x, bent_y}));
    }

    // Starting an Alt+drag insert and pressing Esc cancels cleanly without leaving a
    // stray control point.
    ASSERT_EQ(Press(c, {second_x, second_y}, alt_mods), OverlayAction::Repaint);
    (void)Move(c, {second_x, second_y - 40}, alt_mods);
    EXPECT_EQ(std::get<LineAnnotation>(c.Annotations()[0].data).control_points.size(),
              2u);
    EXPECT_EQ(c.On_cancel(), OverlayAction::Repaint);
    EXPECT_EQ(std::get<LineAnnotation>(c.Annotations()[0].data).control_points.size(),
              1u);

    // Double-click along the curve inserts a second control point without Alt.
    EXPECT_EQ(c.On_primary_double_press({second_x, second_y}),
              OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(std::get<LineAnnotation>(c.Annotations()[0].data).control_points.size(),
              2u);
    PointPx const second_pt =
        std::get<LineAnnotation>(c.Annotations()[0].data).control_points[1];

    // Right-click on the second interior control point removes it.
    EXPECT_EQ(c.On_secondary_press(second_pt), OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(std::get<LineAnnotation>(c.Annotations()[0].data).control_points.size(),
              1u);

    // Hovering the remaining control point highlights it; Alt+click removes it,
    // reverting back to a straight line.
    EXPECT_EQ(Move(c, {mid_x, bent_y}), OverlayAction::Repaint);
    EXPECT_EQ(c.Highlighted_line_control_point_index(), std::optional<size_t>{0u});
    EXPECT_EQ(Press(c, {mid_x, bent_y}, alt_mods),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_FALSE(std::get<LineAnnotation>(c.Annotations()[0].data).Is_spline());

    // Undo restores the removed point; Delete still deletes the whole annotation.
    ASSERT_TRUE(c.Undo());
    EXPECT_TRUE(std::get<LineAnnotation>(c.Annotations()[0].data).Is_spline());
    EXPECT_EQ(c.On_delete_selected_annotation(), OverlayAction::InvalidateFrozenCache);
    EXPECT_TRUE(c.Annotations().empty());
}

TEST(overlay_controller,
     LineSplineMagneticRail_CtrlClickStillTogglesSelectionAndNeverAddsPoint) {
    constexpr int32_t start_x = 150;
    constexpr int32_t end_x = 450;
    constexpr int32_t line_y = 240;
    constexpr int32_t mid_x = 300;

    auto c = Make_controller();
    Select_default_region(c);

    ASSERT_EQ(c.On_annotation_tool_hotkey(L'L'), OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {start_x, line_y}), OverlayAction::Repaint);
    (void)Move(c, {end_x, line_y});
    ASSERT_EQ(Release(c, {end_x, line_y}), OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'L'), OverlayAction::Repaint);

    Select_annotation_at(c, {mid_x, line_y});
    ASSERT_EQ(c.Selected_annotation_count(), 1u);

    OverlayModifierState ctrl_mods{};
    ctrl_mods.ctrl = true;
    ASSERT_EQ(Press(c, {mid_x, line_y}, ctrl_mods), OverlayAction::Repaint);
    EXPECT_EQ(Release(c, {mid_x, line_y}, ctrl_mods), OverlayAction::Repaint);
    EXPECT_EQ(c.Selected_annotation_count(), 0u);
    EXPECT_FALSE(std::get<LineAnnotation>(c.Annotations()[0].data).Is_spline());
}

TEST(overlay_controller, LineSplineMagneticRail_DoubleClickOnControlPointRemovesIt) {
    constexpr int32_t start_x = 140;
    constexpr int32_t end_x = 460;
    constexpr int32_t line_y = 260;
    constexpr int32_t mid_x = 300;

    auto c = Make_controller();
    Select_default_region(c);

    ASSERT_EQ(c.On_annotation_tool_hotkey(L'A'), OverlayAction::Repaint);
    ASSERT_EQ(Press(c, {start_x, line_y}), OverlayAction::Repaint);
    (void)Move(c, {end_x, line_y});
    ASSERT_EQ(Release(c, {end_x, line_y}), OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(c.On_annotation_tool_hotkey(L'A'), OverlayAction::Repaint);

    Select_annotation_at(c, {mid_x, line_y});
    ASSERT_EQ(c.On_primary_double_press({mid_x, line_y}),
              OverlayAction::InvalidateFrozenCache);
    ASSERT_EQ(std::get<LineAnnotation>(c.Annotations()[0].data).control_points.size(),
              1u);

    // Double-clicking an endpoint does not insert a duplicate point.
    EXPECT_EQ(c.On_primary_double_press({start_x, line_y}), OverlayAction::None);
    EXPECT_EQ(std::get<LineAnnotation>(c.Annotations()[0].data).control_points.size(),
              1u);

    // Double-clicking the interior bend point removes it.
    EXPECT_EQ(c.On_primary_double_press({mid_x, line_y}),
              OverlayAction::InvalidateFrozenCache);
    EXPECT_FALSE(std::get<LineAnnotation>(c.Annotations()[0].data).Is_spline());
}
