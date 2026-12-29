#include "greenflame_core/overlay_controller.h"

#include "greenflame_core/line_spline.h"
#include "greenflame_core/profiling.h"
#include "greenflame_core/snap_edge_builder.h"
#include "greenflame_core/snap_to_edges.h"

namespace greenflame::core {

namespace {
constexpr int32_t kSnapThresholdPx = 10;
constexpr int32_t kAnnotationSelectionDragThresholdPx = 4;
constexpr int kDefaultOverlayUndoLimit = 100;

[[nodiscard]] RectPx Virtual_desktop_bounds_from_monitors(
    std::span<const MonitorWithBounds> monitors) noexcept {
    RectPx bounds = {};
    bool have_bounds = false;
    for (MonitorWithBounds const &monitor : monitors) {
        RectPx const normalized = monitor.bounds.Normalized();
        if (normalized.Is_empty()) {
            continue;
        }
        bounds = have_bounds ? RectPx::Union(bounds, normalized) : normalized;
        have_bounds = true;
    }
    return bounds;
}

[[nodiscard]] RectPx
Resolve_virtual_desktop_client_bounds(RectPx virtual_desktop_bounds,
                                      std::span<const MonitorWithBounds> monitors,
                                      int32_t origin_x, int32_t origin_y) noexcept {
    RectPx const screen_bounds = virtual_desktop_bounds.Is_empty()
                                     ? Virtual_desktop_bounds_from_monitors(monitors)
                                     : virtual_desktop_bounds.Normalized();
    if (screen_bounds.Is_empty()) {
        return {};
    }
    return Screen_rect_to_client_rect(screen_bounds, origin_x, origin_y);
}

[[nodiscard]] RectPx Clip_selection_rect_to_bounds(RectPx rect,
                                                   RectPx bounds) noexcept {
    if (rect.Is_empty() || bounds.Is_empty()) {
        return rect;
    }

    std::optional<RectPx> const clipped = RectPx::Clip(rect.Normalized(), bounds);
    return clipped.value_or(RectPx::From_ltrb(0, 0, 0, 0));
}

[[nodiscard]] RectPx Clamp_moved_selection_to_bounds(RectPx rect,
                                                     RectPx bounds) noexcept {
    if (rect.Is_empty() || bounds.Is_empty()) {
        return rect;
    }

    int32_t const width = rect.Width();
    int32_t const height = rect.Height();
    if (width <= 0 || height <= 0) {
        return rect;
    }

    int32_t const max_left =
        width >= bounds.Width() ? bounds.left : bounds.right - width;
    int32_t const max_top =
        height >= bounds.Height() ? bounds.top : bounds.bottom - height;
    int32_t const left = std::clamp(rect.left, bounds.left, max_left);
    int32_t const top = std::clamp(rect.top, bounds.top, max_top);
    return RectPx::From_ltrb(left, top, left + width, top + height);
}

} // namespace

// ---------------------------------------------------------------------------
// OverlaySessionData
// ---------------------------------------------------------------------------

void OverlaySessionData::Reset_for_session() {
    dragging = false;
    annotation_selection_pending = false;
    annotation_selection_dragging = false;
    handle_dragging = false;
    move_dragging = false;
    modifier_preview = false;
    resize_handle = std::nullopt;
    annotation_selection_toggle_candidate_id = std::nullopt;
    resize_anchor_rect = {};
    move_grab_offset = {};
    move_anchor_rect = {};
    start_px = {};
    annotation_selection_start_px = {};
    virtual_desktop_client_bounds = {};
    live_rect = {};
    annotation_selection_live_rect = {};
    final_selection = {};
    selection_capture_rect_screen = {};
    selection_capture_offset_px = {};
    selection_source = SaveSelectionSource::Region;
    selection_window = std::nullopt;
    selection_monitor_index = std::nullopt;
    selection_uses_full_window_capture = false;
    selection_has_offscreen_capture = false;
    vertical_edges.clear();
    horizontal_edges.clear();
    cached_monitors.clear();
}

// ---------------------------------------------------------------------------
// OverlayController — private helpers
// ---------------------------------------------------------------------------

void OverlayController::Reset_for_session(std::vector<MonitorWithBounds> monitors) {
    state_.Reset_for_session();
    last_pointer_mods_ = {};
    Clear_line_hover_state();
    last_history_step_changed_annotations_ = false;
    undo_stack_.Clear();
    undo_stack_.Set_undo_limit(kDefaultOverlayUndoLimit);
    annotation_controller_.Reset_for_session();
    state_.cached_monitors = std::move(monitors);
    state_.vertical_edges.reserve(128);
    state_.horizontal_edges.reserve(128);
}

void OverlayController::Refresh_snap_edges(SnapEdges const &visible_snap_edges,
                                           int32_t origin_x, int32_t origin_y) {
    Rebuild_snap_edges(visible_snap_edges, origin_x, origin_y);
}

void OverlayController::Update_virtual_desktop_client_bounds(
    RectPx virtual_desktop_bounds, int32_t origin_x, int32_t origin_y) {
    bool const has_explicit_bounds = !virtual_desktop_bounds.Is_empty();
    bool const has_explicit_origin = origin_x != 0 || origin_y != 0;
    if (!has_explicit_bounds && !has_explicit_origin &&
        !state_.virtual_desktop_client_bounds.Is_empty()) {
        return;
    }

    state_.virtual_desktop_client_bounds = Resolve_virtual_desktop_client_bounds(
        virtual_desktop_bounds, state_.cached_monitors, origin_x, origin_y);
}

void OverlayController::Reset_window_selection_metadata(bool reset_source) noexcept {
    state_.selection_capture_rect_screen = {};
    state_.selection_capture_offset_px = {};
    state_.selection_window = std::nullopt;
    state_.selection_monitor_index = std::nullopt;
    state_.selection_uses_full_window_capture = false;
    state_.selection_has_offscreen_capture = false;
    if (reset_source) {
        state_.selection_source = SaveSelectionSource::Region;
    }
}

bool OverlayController::Restricts_annotation_edits_to_visible_selection()
    const noexcept {
    return state_.selection_uses_full_window_capture &&
           !state_.final_selection.Is_empty();
}

PointPx OverlayController::Clamp_annotation_cursor_to_visible_selection(
    PointPx cursor) const noexcept {
    if (!Restricts_annotation_edits_to_visible_selection()) {
        return cursor;
    }

    RectPx const selection = state_.final_selection.Normalized();
    PointPx clamped = cursor;
    clamped.x = std::clamp(clamped.x, selection.left, selection.right - 1);
    clamped.y = std::clamp(clamped.y, selection.top, selection.bottom - 1);
    return clamped;
}

OverlayController::OverlayController() {
    undo_stack_.Set_undo_limit(kDefaultOverlayUndoLimit);
}

OverlayController::OverlayController(std::vector<MonitorWithBounds> monitors) {
    Reset_for_session(std::move(monitors));
}

OverlaySelectionState OverlayController::Selection_state() const noexcept {
    return OverlaySelectionState{
        .final_selection = state_.final_selection,
        .selection_source = state_.selection_source,
        .selection_window = state_.selection_window,
        .selection_monitor_index = state_.selection_monitor_index,
        .selection_capture_rect_screen = state_.selection_capture_rect_screen,
        .selection_capture_offset_px = state_.selection_capture_offset_px,
        .selection_uses_full_window_capture = state_.selection_uses_full_window_capture,
        .selection_has_offscreen_capture = state_.selection_has_offscreen_capture,
    };
}

void OverlayController::Set_final_selection(RectPx r) {
    state_.final_selection = r;
    if (r.Is_empty()) {
        Reset_window_selection_metadata(true);
        annotation_controller_.Reset_for_selection_mode();
        undo_stack_.Clear();
        last_history_step_changed_annotations_ = false;
    }
}

void OverlayController::Restore_selection_state(OverlaySelectionState const &state) {
    state_.final_selection = state.final_selection;
    state_.selection_source = state.selection_source;
    state_.selection_window = state.selection_window;
    state_.selection_monitor_index = state.selection_monitor_index;
    state_.selection_capture_rect_screen = state.selection_capture_rect_screen;
    state_.selection_capture_offset_px = state.selection_capture_offset_px;
    state_.selection_uses_full_window_capture =
        state.selection_uses_full_window_capture;
    state_.selection_has_offscreen_capture = state.selection_has_offscreen_capture;
    if (state.final_selection.Is_empty()) {
        annotation_controller_.Reset_for_selection_mode();
    }
}

void OverlayController::Push_command(std::unique_ptr<ICommand> cmd) {
    undo_stack_.Push(std::move(cmd));
}

bool OverlayController::Undo() { return Step_history(false); }

bool OverlayController::Redo() { return Step_history(true); }

// A source change (Ctrl+K, window to region) rebuilds the obfuscates outside the undo
// stack, so a command restores the rasters it captured from the earlier source. After
// a step that changed the annotations, rebuild the obfuscates it restored and those a
// change below them reaches (Obfuscates_to_rebuild). A selection step that switched
// the source has already rebuilt them all from inside the step (the window's restore
// syncs them); selection commands are never compounded with annotation commands, so
// that rebuild saw the step's final annotations and no second pass is needed.
// A failure sets Obfuscate_rebuild_failed(); the window then closes the overlay.
bool OverlayController::Step_history(bool redo) {
    last_history_step_changed_annotations_ = false;
    if (Is_manipulating()) {
        return false;
    }
    if (redo ? !undo_stack_.Can_redo() : !undo_stack_.Can_undo()) {
        return true;
    }
    annotation_controller_.Break_style_edit_coalescing();
    std::vector<Annotation> const before(annotation_controller_.Annotations().begin(),
                                         annotation_controller_.Annotations().end());
    uint64_t const full_recomputes =
        annotation_controller_.Full_obfuscate_recompute_count();
    redo ? undo_stack_.Redo() : undo_stack_.Undo();
    bool const annotations_changed =
        !std::ranges::equal(before, annotation_controller_.Annotations());
    last_history_step_changed_annotations_ = annotations_changed;
    if (annotation_controller_.Full_obfuscate_recompute_count() == full_recomputes &&
        annotations_changed) {
        (void)annotation_controller_.Recompute_obfuscates_changed_since(before);
    }
    Clear_line_hover_state();
    return true;
}

OverlayAction OverlayController::On_annotation_tool_hotkey(wchar_t hotkey, bool shift) {
    if (state_.final_selection.Is_empty() || Is_manipulating()) {
        return OverlayAction::None;
    }
    if (annotation_controller_.Toggle_tool_by_hotkey(hotkey, shift)) {
        Clear_line_hover_state();
        return OverlayAction::Repaint;
    }
    return OverlayAction::None;
}

OverlayAction OverlayController::On_select_annotation_tool(AnnotationToolId id) {
    if (state_.final_selection.Is_empty() || Is_manipulating()) {
        return OverlayAction::None;
    }
    if (annotation_controller_.Toggle_tool(id)) {
        Clear_line_hover_state();
        return OverlayAction::Repaint;
    }
    return OverlayAction::None;
}

OverlayAction OverlayController::On_select_line_arrow_preset(LineArrowMode mode) {
    if (state_.final_selection.Is_empty() || Is_manipulating()) {
        return OverlayAction::None;
    }
    if (annotation_controller_.Select_line_arrow_preset(mode)) {
        Clear_line_hover_state();
        return OverlayAction::Repaint;
    }
    return OverlayAction::None;
}

LineArrowMode OverlayController::Line_arrow_mode() const noexcept {
    return annotation_controller_.Line_arrow_mode();
}

bool OverlayController::Set_line_arrow_mode(LineArrowMode mode) noexcept {
    if (Is_manipulating() || Has_active_text_edit()) {
        return false;
    }
    return annotation_controller_.Set_line_arrow_mode(mode);
}

bool OverlayController::Rect_filled() const noexcept {
    return annotation_controller_.Rect_filled();
}

bool OverlayController::Set_rect_filled(bool filled) noexcept {
    if (Is_manipulating() || Has_active_text_edit()) {
        return false;
    }
    return annotation_controller_.Set_rect_filled(filled);
}

bool OverlayController::Ellipse_filled() const noexcept {
    return annotation_controller_.Ellipse_filled();
}

bool OverlayController::Set_ellipse_filled(bool filled) noexcept {
    if (Is_manipulating() || Has_active_text_edit()) {
        return false;
    }
    return annotation_controller_.Set_ellipse_filled(filled);
}

OverlayAction OverlayController::On_delete_selected_annotation() {
    if (Is_manipulating()) {
        return OverlayAction::None;
    }
    Clear_line_hover_state();
    if (annotation_controller_.Delete_selected_annotation(undo_stack_)) {
        return OverlayAction::InvalidateFrozenCache;
    }
    return annotation_controller_.Obfuscate_rebuild_failed() ? OverlayAction::FailClose
                                                             : OverlayAction::None;
}

std::vector<AnnotationToolbarButtonView>
OverlayController::Build_annotation_toolbar_button_views() const {
    if (state_.final_selection.Is_empty()) {
        return {};
    }
    return annotation_controller_.Build_toolbar_button_views();
}

std::span<const Annotation> OverlayController::Annotations() const noexcept {
    return annotation_controller_.Annotations();
}

Annotation const *OverlayController::Draft_annotation() const noexcept {
    return annotation_controller_.Draft_annotation();
}

std::span<const PointPx> OverlayController::Draft_freehand_points() const noexcept {
    return annotation_controller_.Draft_freehand_points();
}

std::optional<StrokeStyle> OverlayController::Draft_freehand_style() const noexcept {
    return annotation_controller_.Draft_freehand_style();
}

FreehandSmoothingMode
OverlayController::Draft_freehand_smoothing_mode() const noexcept {
    return annotation_controller_.Draft_freehand_smoothing_mode();
}

Annotation const *OverlayController::Selected_annotation() const noexcept {
    return annotation_controller_.Selected_annotation();
}

std::optional<RectPx> OverlayController::Selected_annotation_bounds() const noexcept {
    return annotation_controller_.Selected_annotation_bounds();
}

bool OverlayController::Has_selected_annotations() const noexcept {
    return annotation_controller_.Has_selected_annotations();
}

size_t OverlayController::Selected_annotation_count() const noexcept {
    return annotation_controller_.Selected_annotation_count();
}

std::optional<AnnotationEditTarget>
OverlayController::Annotation_edit_target_at(PointPx cursor) const noexcept {
    return annotation_controller_.Annotation_edit_target_at(cursor);
}

std::optional<AnnotationEditTarget>
OverlayController::Selected_annotation_edit_target_at(PointPx cursor) const noexcept {
    return annotation_controller_.Selected_annotation_edit_target_at(cursor);
}

std::optional<AnnotationToolId>
OverlayController::Active_annotation_tool() const noexcept {
    return annotation_controller_.Active_tool();
}

void OverlayController::Set_text_layout_engine(ITextLayoutEngine *engine) noexcept {
    annotation_controller_.Set_text_layout_engine(engine);
}

void OverlayController::Set_spell_check_service(ISpellCheckService *service) noexcept {
    annotation_controller_.Set_spell_check_service(service);
}

void OverlayController::Set_obfuscate_source_provider(
    IObfuscateSourceProvider *provider) noexcept {
    annotation_controller_.Set_obfuscate_source_provider(provider);
}

bool OverlayController::Obfuscate_rebuild_failed() const noexcept {
    return annotation_controller_.Obfuscate_rebuild_failed();
}

bool OverlayController::Recompute_obfuscates() {
    return annotation_controller_.Recompute_obfuscates();
}

bool OverlayController::Has_active_text_edit() const noexcept {
    return annotation_controller_.Has_active_text_edit();
}

TextEditController *OverlayController::Active_text_edit() noexcept {
    return annotation_controller_.Active_text_edit();
}

TextEditController const *OverlayController::Active_text_edit() const noexcept {
    return annotation_controller_.Active_text_edit();
}

int32_t OverlayController::Text_point_size() const noexcept {
    return annotation_controller_.Text_point_size();
}

TextFontChoice OverlayController::Text_current_font() const noexcept {
    return annotation_controller_.Text_current_font();
}

bool OverlayController::Set_text_current_font(TextFontChoice choice) noexcept {
    if (Blocks_style_change()) {
        return false;
    }
    annotation_controller_.Set_text_current_font(choice);
    return true;
}

std::wstring_view OverlayController::Text_current_font_family() const noexcept {
    return annotation_controller_.Text_current_font_family();
}

bool OverlayController::Set_text_current_font_family(std::wstring_view font_family) {
    if (Blocks_style_change()) {
        return false;
    }
    annotation_controller_.Set_text_current_font_family(font_family);
    return true;
}

TextFontChoice OverlayController::Bubble_current_font() const noexcept {
    return annotation_controller_.Bubble_current_font();
}

bool OverlayController::Set_bubble_current_font(TextFontChoice choice) noexcept {
    if (Blocks_style_change()) {
        return false;
    }
    annotation_controller_.Set_bubble_current_font(choice);
    return true;
}

std::wstring_view OverlayController::Bubble_current_font_family() const noexcept {
    return annotation_controller_.Bubble_current_font_family();
}

bool OverlayController::Set_bubble_current_font_family(std::wstring_view font_family) {
    if (Blocks_style_change()) {
        return false;
    }
    annotation_controller_.Set_bubble_current_font_family(font_family);
    return true;
}

bool OverlayController::Set_active_text_draft_color(COLORREF color) {
    if (Is_manipulating() || !Has_active_text_edit()) {
        return false;
    }
    return annotation_controller_.Set_active_text_draft_color(color);
}

bool OverlayController::Set_active_text_draft_font(TextFontChoice choice) {
    if (Is_manipulating() || !Has_active_text_edit()) {
        return false;
    }
    return annotation_controller_.Set_active_text_draft_font(choice);
}

bool OverlayController::Set_active_text_draft_font_family(
    std::wstring_view font_family) {
    if (Is_manipulating() || !Has_active_text_edit()) {
        return false;
    }
    return annotation_controller_.Set_active_text_draft_font_family(font_family);
}

std::optional<int32_t>
OverlayController::Adjust_active_text_draft_size(int32_t delta_steps) {
    if (Is_manipulating() || !Has_active_text_edit()) {
        return std::nullopt;
    }
    return annotation_controller_.Adjust_active_text_draft_size(delta_steps);
}

bool OverlayController::Toggle_active_text_draft_style(TextStyleToggle which) {
    if (Is_manipulating() || !Has_active_text_edit()) {
        return false;
    }
    return annotation_controller_.Toggle_active_text_draft_style(which);
}

bool OverlayController::Commit_active_text_edit() {
    TextEditController *const edit = annotation_controller_.Active_text_edit();
    if (edit == nullptr) {
        return false;
    }

    TextAnnotation committed = edit->Commit();
    if (annotation_controller_.Editing_annotation_id().has_value()) {
        annotation_controller_.Commit_text_edit_annotation(undo_stack_,
                                                           std::move(committed));
    } else {
        annotation_controller_.Commit_text_annotation(undo_stack_,
                                                      std::move(committed));
    }
    return true;
}

bool OverlayController::Double_press_is_press() const noexcept {
    return !state_.final_selection.Is_empty() &&
           annotation_controller_.Active_tool().has_value() &&
           !annotation_controller_.Has_active_text_edit();
}

OverlayAction OverlayController::On_primary_double_press(PointPx cursor_client) {
    if (state_.final_selection.Is_empty() ||
        annotation_controller_.Has_active_text_edit() ||
        annotation_controller_.Active_tool().has_value()) {
        return OverlayAction::None;
    }
    if (annotation_controller_.Selected_annotation_count() != 1) {
        return OverlayAction::None;
    }
    Annotation const *const ann = annotation_controller_.Selected_annotation();
    if (ann == nullptr) {
        return OverlayAction::None;
    }
    if (std::holds_alternative<TextAnnotation>(ann->data)) {
        return annotation_controller_.Begin_text_edit_on_annotation(ann->id,
                                                                    cursor_client)
                   ? OverlayAction::InvalidateFrozenCache
                   : OverlayAction::None;
    }
    if (LineAnnotation const *const line = std::get_if<LineAnnotation>(&ann->data);
        line != nullptr) {
        if (Restricts_annotation_edits_to_visible_selection() &&
            !state_.final_selection.Contains(cursor_client)) {
            return OverlayAction::None;
        }
        std::optional<AnnotationEditTarget> const handle_target =
            annotation_controller_.Selected_annotation_edit_target_at(cursor_client);
        if (handle_target.has_value()) {
            if (handle_target->kind ==
                AnnotationEditTargetKind::LineControlPointHandle) {
                Clear_line_hover_state();
                if (annotation_controller_.Remove_line_control_point(
                        undo_stack_, ann->id, handle_target->control_point_index)) {
                    return OverlayAction::InvalidateFrozenCache;
                }
                return annotation_controller_.Obfuscate_rebuild_failed()
                           ? OverlayAction::FailClose
                           : OverlayAction::None;
            }
            if (handle_target->kind == AnnotationEditTargetKind::LineStartHandle ||
                handle_target->kind == AnnotationEditTargetKind::LineEndHandle) {
                return OverlayAction::None;
            }
        }
        if (std::optional<LineSplineProjection> const proj =
                Hit_test_line_spline_rail(*line, cursor_client);
            proj.has_value()) {
            Clear_line_hover_state();
            PointPx const point =
                Clamp_annotation_cursor_to_visible_selection(proj->projected_point);
            if (annotation_controller_.Insert_line_control_point(
                    undo_stack_, ann->id, proj->segment_index, point)) {
                return OverlayAction::InvalidateFrozenCache;
            }
            return annotation_controller_.Obfuscate_rebuild_failed()
                       ? OverlayAction::FailClose
                       : OverlayAction::None;
        }
    }
    return OverlayAction::None;
}

OverlayAction OverlayController::On_secondary_press(PointPx cursor_client) {
    if (state_.final_selection.Is_empty() || Is_manipulating() ||
        annotation_controller_.Has_active_text_edit() ||
        annotation_controller_.Active_tool().has_value()) {
        return OverlayAction::None;
    }
    if (annotation_controller_.Selected_annotation_count() != 1) {
        return OverlayAction::None;
    }
    Annotation const *const ann = annotation_controller_.Selected_annotation();
    if (ann == nullptr || !std::holds_alternative<LineAnnotation>(ann->data)) {
        return OverlayAction::None;
    }
    std::optional<AnnotationEditTarget> const handle_target =
        annotation_controller_.Selected_annotation_edit_target_at(cursor_client);
    if (!handle_target.has_value() ||
        handle_target->kind != AnnotationEditTargetKind::LineControlPointHandle) {
        return OverlayAction::None;
    }
    Clear_line_hover_state();
    if (annotation_controller_.Remove_line_control_point(
            undo_stack_, ann->id, handle_target->control_point_index)) {
        return OverlayAction::InvalidateFrozenCache;
    }
    return annotation_controller_.Obfuscate_rebuild_failed() ? OverlayAction::FailClose
                                                             : OverlayAction::None;
}

std::optional<uint64_t> OverlayController::Editing_annotation_id() const noexcept {
    return annotation_controller_.Editing_annotation_id();
}

void OverlayController::Cancel_text_draft() {
    annotation_controller_.Cancel_text_draft();
}

std::span<const AnnotationEditPreview>
OverlayController::Active_annotation_edit_previews() const noexcept {
    return annotation_controller_.Active_annotation_edit_previews();
}

bool OverlayController::Has_active_annotation_edit() const noexcept {
    return annotation_controller_.Has_active_edit_interaction();
}

std::optional<AnnotationEditHandleKind>
OverlayController::Active_annotation_edit_handle() const noexcept {
    return annotation_controller_.Active_annotation_edit_handle();
}

std::optional<size_t>
OverlayController::Highlighted_line_control_point_index() const noexcept {
    if (std::optional<size_t> const active =
            annotation_controller_.Active_line_control_point_index();
        active.has_value()) {
        return active;
    }
    return hovered_line_control_point_index_;
}

void OverlayController::Clear_line_hover_state() noexcept {
    line_rail_preview_px_ = std::nullopt;
    hovered_line_control_point_index_ = std::nullopt;
}

void OverlayController::Update_line_hover_state(OverlayModifierState mods,
                                                PointPx cursor_client) noexcept {
    line_rail_preview_px_ = std::nullopt;
    hovered_line_control_point_index_ = std::nullopt;

    if (state_.final_selection.Is_empty() || Is_manipulating() ||
        annotation_controller_.Has_active_text_edit() ||
        annotation_controller_.Active_tool().has_value()) {
        return;
    }
    if (Restricts_annotation_edits_to_visible_selection() &&
        !state_.final_selection.Contains(cursor_client)) {
        return;
    }
    if (annotation_controller_.Selected_annotation_count() != 1) {
        return;
    }
    Annotation const *const ann = annotation_controller_.Selected_annotation();
    LineAnnotation const *const line =
        ann != nullptr ? std::get_if<LineAnnotation>(&ann->data) : nullptr;
    if (line == nullptr) {
        return;
    }

    std::optional<AnnotationEditTarget> const handle_target =
        annotation_controller_.Selected_annotation_edit_target_at(cursor_client);
    if (handle_target.has_value()) {
        if (handle_target->kind == AnnotationEditTargetKind::LineControlPointHandle) {
            hovered_line_control_point_index_ = handle_target->control_point_index;
            return;
        }
        if (handle_target->kind == AnnotationEditTargetKind::LineStartHandle ||
            handle_target->kind == AnnotationEditTargetKind::LineEndHandle) {
            return;
        }
    }

    // Option B (Magnetic Rail): show '+' preview dot along the selected curve while
    // pure Alt is held.
    if (mods.alt && !mods.ctrl && !mods.shift) {
        if (std::optional<LineSplineProjection> const proj =
                Hit_test_line_spline_rail(*line, cursor_client);
            proj.has_value()) {
            line_rail_preview_px_ =
                Clamp_annotation_cursor_to_visible_selection(proj->projected_point);
        }
    }
}

std::vector<size_t> OverlayController::Active_obfuscate_preview_indices() const {
    return annotation_controller_.Active_obfuscate_preview_indices();
}

COLORREF OverlayController::Annotation_color() const noexcept {
    return annotation_controller_.Annotation_color();
}

COLORREF OverlayController::Brush_annotation_color() const noexcept {
    return annotation_controller_.Brush_annotation_color();
}

COLORREF OverlayController::Highlighter_color() const noexcept {
    return annotation_controller_.Highlighter_color();
}

int32_t OverlayController::Highlighter_opacity_percent() const noexcept {
    return annotation_controller_.Highlighter_opacity_percent();
}

void OverlayController::Set_tool_size_step(AnnotationToolId tool,
                                           int32_t step) noexcept {
    (void)annotation_controller_.Set_tool_size_step(tool, step);
}

int32_t OverlayController::Tool_size_step(AnnotationToolId tool) const noexcept {
    return annotation_controller_.Tool_size_step(tool);
}

int32_t OverlayController::Tool_physical_size(AnnotationToolId tool) const noexcept {
    return annotation_controller_.Tool_physical_size(tool);
}

bool OverlayController::Set_annotation_color(COLORREF color) noexcept {
    if (Blocks_style_change()) {
        return false;
    }
    (void)annotation_controller_.Set_annotation_color(color);
    return true;
}

bool OverlayController::Set_brush_annotation_color(COLORREF color) noexcept {
    if (Blocks_style_change()) {
        return false;
    }
    (void)annotation_controller_.Set_brush_annotation_color(color);
    return true;
}

bool OverlayController::Set_brush_smoothing_mode(FreehandSmoothingMode mode) noexcept {
    if (Blocks_style_change()) {
        return false;
    }
    (void)annotation_controller_.Set_brush_smoothing_mode(mode);
    return true;
}

bool OverlayController::Set_highlighter_color(COLORREF color) noexcept {
    if (Blocks_style_change()) {
        return false;
    }
    (void)annotation_controller_.Set_highlighter_color(color);
    return true;
}

bool OverlayController::Set_highlighter_smoothing_mode(
    FreehandSmoothingMode mode) noexcept {
    if (Blocks_style_change()) {
        return false;
    }
    (void)annotation_controller_.Set_highlighter_smoothing_mode(mode);
    return true;
}

bool OverlayController::Set_highlighter_opacity_percent(
    int32_t opacity_percent) noexcept {
    if (Blocks_style_change()) {
        return false;
    }
    (void)annotation_controller_.Set_highlighter_opacity_percent(opacity_percent);
    return true;
}

std::optional<int32_t> OverlayController::Adjust_tool_size(int32_t delta_steps) {
    std::optional<AnnotationToolId> const active_tool =
        annotation_controller_.Active_tool();
    // Every size-change input (wheel, Ctrl+/-) routes through here. No size change
    // during a manipulation or while typing.
    if (delta_steps == 0 || state_.final_selection.Is_empty() ||
        !active_tool.has_value() || Blocks_style_change()) {
        return std::nullopt;
    }
    switch (*active_tool) {
    case AnnotationToolId::Freehand:
    case AnnotationToolId::Highlighter:
    case AnnotationToolId::Line:
    case AnnotationToolId::Rectangle:
    case AnnotationToolId::Ellipse:
    case AnnotationToolId::Bubble:
    case AnnotationToolId::Obfuscate:
    case AnnotationToolId::Text:
        break;
    case AnnotationToolId::FilledRectangle:
    case AnnotationToolId::FilledEllipse:
        return std::nullopt;
    }
    int32_t const current_step = annotation_controller_.Tool_size_step(*active_tool);
    if (!annotation_controller_.Set_tool_size_step(*active_tool,
                                                   current_step + delta_steps)) {
        return std::nullopt;
    }
    return annotation_controller_.Tool_physical_size(*active_tool);
}

bool OverlayController::Can_edit_selected_annotation() const noexcept {
    return !state_.final_selection.Is_empty() && !Blocks_style_change() &&
           annotation_controller_.Can_edit_selected_annotation();
}

std::optional<int32_t>
OverlayController::Selected_annotation_size_step() const noexcept {
    if (!Can_edit_selected_annotation()) {
        return std::nullopt;
    }
    return annotation_controller_.Selected_annotation_size_step();
}

void OverlayController::Break_selected_annotation_style_coalescing() noexcept {
    annotation_controller_.Break_style_edit_coalescing();
}

OverlayAction OverlayController::Edit_selected_annotation_style(
    SelectedAnnotationStyleMutation const &mutation) {
    if (!Can_edit_selected_annotation()) {
        return OverlayAction::None;
    }
    if (annotation_controller_.Apply_style_mutation_to_annotations(
            undo_stack_, annotation_controller_.Selected_annotation_ids(), mutation)) {
        return OverlayAction::InvalidateFrozenCache;
    }
    return annotation_controller_.Obfuscate_rebuild_failed() ? OverlayAction::FailClose
                                                             : OverlayAction::None;
}

OverlayAction OverlayController::Set_selected_annotation_color(COLORREF color) {
    SelectedAnnotationStyleMutation mutation{};
    mutation.color = color;
    mutation.description = "Change annotation color";
    return Edit_selected_annotation_style(mutation);
}

OverlayAction OverlayController::Set_selected_line_arrow_mode(LineArrowMode mode) {
    SelectedAnnotationStyleMutation mutation{};
    mutation.line_arrow_mode = mode;
    mutation.description = "Change line arrowheads";
    return Edit_selected_annotation_style(mutation);
}

OverlayAction OverlayController::Toggle_selected_line_endpoint_arrow(
    AnnotationLineEndpoint endpoint) {
    if (!Can_edit_selected_annotation()) {
        return OverlayAction::None;
    }
    Annotation const *const selected = annotation_controller_.Selected_annotation();
    if (selected == nullptr) {
        return OverlayAction::None;
    }
    LineAnnotation const *const line = std::get_if<LineAnnotation>(&selected->data);
    if (line == nullptr) {
        return OverlayAction::None;
    }
    bool const next_start = endpoint == AnnotationLineEndpoint::Start
                                ? !line->arrow_start
                                : line->arrow_start;
    bool const next_end =
        endpoint == AnnotationLineEndpoint::End ? !line->arrow_end : line->arrow_end;
    return Set_selected_line_arrow_mode(
        Line_arrow_mode_from_ends(next_start, next_end));
}

OverlayAction OverlayController::Set_selected_shape_filled(bool filled) {
    SelectedAnnotationStyleMutation mutation{};
    mutation.shape_filled = filled;
    mutation.description =
        filled ? "Fill shape annotation" : "Outline shape annotation";
    return Edit_selected_annotation_style(mutation);
}

OverlayAction
OverlayController::Set_selected_highlighter_opacity_percent(int32_t opacity_percent) {
    SelectedAnnotationStyleMutation mutation{};
    mutation.highlighter_opacity_percent = opacity_percent;
    mutation.description = "Change highlighter opacity";
    return Edit_selected_annotation_style(mutation);
}

OverlayAction OverlayController::Set_selected_obfuscate_blur_mode(bool blur) {
    SelectedAnnotationStyleMutation mutation{};
    mutation.obfuscate_blur_mode = blur;
    mutation.description =
        blur ? "Switch obfuscate to blur" : "Switch obfuscate to pixelate";
    return Edit_selected_annotation_style(mutation);
}

OverlayAction OverlayController::Set_selected_text_font(TextFontChoice choice) {
    SelectedAnnotationStyleMutation mutation{};
    mutation.text_font_choice = choice;
    mutation.description = "Change text font";
    return Edit_selected_annotation_style(mutation);
}

OverlayAction
OverlayController::Set_selected_text_font_family(std::wstring_view font_family) {
    if (font_family.empty()) {
        return OverlayAction::None;
    }
    SelectedAnnotationStyleMutation mutation{};
    mutation.text_font_family = std::wstring(font_family);
    mutation.description = "Change text font";
    return Edit_selected_annotation_style(mutation);
}

OverlayAction OverlayController::Adjust_selected_annotation_size(int32_t delta_steps) {
    if (delta_steps == 0 || !Can_edit_selected_annotation()) {
        return OverlayAction::None;
    }
    SelectedAnnotationStyleMutation mutation{};
    mutation.size_delta_steps = delta_steps;
    mutation.coalesce_undo = true;
    mutation.description = "Resize annotation style";
    return Edit_selected_annotation_style(mutation);
}

bool OverlayController::Should_show_annotation_toolbar() const noexcept {
    return !state_.final_selection.Is_empty() && !state_.dragging &&
           !state_.annotation_selection_pending &&
           !state_.annotation_selection_dragging && !state_.handle_dragging &&
           !state_.move_dragging;
}

bool OverlayController::Cursor_guides_visible() const noexcept {
    return state_.final_selection.Is_empty() && !state_.handle_dragging &&
           !state_.move_dragging && !state_.modifier_preview;
}

bool OverlayController::Can_interact_with_annotation_toolbar() const noexcept {
    return Should_show_annotation_toolbar() &&
           !annotation_controller_.Has_active_text_edit() &&
           !annotation_controller_.Has_active_gesture();
}

bool OverlayController::Should_show_selected_annotation_handles() const noexcept {
    return annotation_controller_.Selected_annotation_count() == 1;
}

bool OverlayController::Blocks_style_change() const noexcept {
    return Is_manipulating() || annotation_controller_.Has_active_text_edit();
}

bool OverlayController::Is_manipulating() const noexcept {
    return annotation_controller_.Has_active_tool_gesture() ||
           annotation_controller_.Has_active_edit_interaction() || state_.dragging ||
           state_.handle_dragging || state_.move_dragging ||
           state_.annotation_selection_pending;
}

bool OverlayController::Has_active_annotation_gesture() const noexcept {
    return annotation_controller_.Has_active_gesture();
}

bool OverlayController::Straighten_highlighter_stroke() noexcept {
    return annotation_controller_.Straighten_highlighter_stroke();
}

bool OverlayController::Is_annotation_dragging() const noexcept {
    return annotation_controller_.Is_annotation_dragging();
}

bool OverlayController::Has_annotation_at(PointPx cursor) const noexcept {
    return annotation_controller_.Annotation_id_at(cursor).has_value();
}

void OverlayController::Rebuild_snap_edges(SnapEdges const &screen_edges,
                                           int32_t origin_x, int32_t origin_y) {
    SnapEdges const edges =
        Screen_snap_edges_to_client_snap_edges(screen_edges, origin_x, origin_y);
    state_.vertical_edges = edges.vertical;
    state_.horizontal_edges = edges.horizontal;
}

void OverlayController::Apply_modifier_preview(OverlayModifierState mods,
                                               PointPx /*cursor_screen*/,
                                               std::optional<RectPx> window_rect_screen,
                                               RectPx /*virtual_desktop_bounds*/,
                                               std::optional<size_t> monitor_index,
                                               int32_t origin_x, int32_t origin_y) {
    if (state_.dragging || state_.handle_dragging) {
        return;
    }
    if (!state_.final_selection.Is_empty()) {
        return;
    }

    if (mods.shift && mods.ctrl) {
        state_.live_rect = state_.virtual_desktop_client_bounds;
        state_.modifier_preview = true;
    } else if (mods.shift) {
        if (monitor_index.has_value() &&
            *monitor_index < state_.cached_monitors.size()) {
            state_.live_rect = Screen_rect_to_client_rect(
                state_.cached_monitors[*monitor_index].bounds, origin_x, origin_y);
        } else {
            state_.live_rect = {};
        }
        state_.modifier_preview = true;
    } else if (mods.ctrl) {
        if (window_rect_screen.has_value()) {
            RectPx const window_client_rect = Screen_rect_to_client_rect(
                window_rect_screen->Normalized(), origin_x, origin_y);
            state_.live_rect = Clip_selection_rect_to_bounds(
                window_client_rect, state_.virtual_desktop_client_bounds);
        } else {
            state_.live_rect = {};
        }
        state_.modifier_preview = true;
    } else {
        if (state_.modifier_preview) {
            state_.modifier_preview = false;
            state_.live_rect = {};
        }
    }
}

// ---------------------------------------------------------------------------
// OverlayController — public API
// ---------------------------------------------------------------------------

OverlayAction OverlayController::On_modifier_changed(
    OverlayModifierState new_mods, PointPx cursor_screen,
    std::optional<RectPx> window_rect_screen, RectPx virtual_desktop_bounds,
    std::optional<size_t> monitor_index_under_cursor, int32_t origin_x,
    int32_t origin_y) {
    Update_virtual_desktop_client_bounds(virtual_desktop_bounds, origin_x, origin_y);
    Apply_modifier_preview(new_mods, cursor_screen, window_rect_screen,
                           virtual_desktop_bounds, monitor_index_under_cursor, origin_x,
                           origin_y);
    return OverlayAction::Repaint;
}

OverlayAction OverlayController::On_cancel() {
    Clear_line_hover_state();
    if (state_.annotation_selection_pending) {
        state_.annotation_selection_pending = false;
        state_.annotation_selection_dragging = false;
        state_.annotation_selection_toggle_candidate_id = std::nullopt;
        state_.annotation_selection_live_rect = {};
        return OverlayAction::Repaint;
    }
    if (state_.move_dragging) {
        state_.final_selection = state_.move_anchor_rect;
        state_.move_dragging = false;
        state_.live_rect = {};
        return OverlayAction::Repaint;
    }
    if (state_.handle_dragging) {
        state_.handle_dragging = false;
        state_.resize_handle = std::nullopt;
        state_.live_rect = {};
        return OverlayAction::Repaint;
    }
    if (state_.dragging) {
        state_.dragging = false;
        state_.live_rect = {};
        return OverlayAction::Repaint;
    }
    if (annotation_controller_.Has_active_text_edit()) {
        bool const was_re_edit =
            annotation_controller_.Editing_annotation_id().has_value();
        annotation_controller_.Cancel_text_draft();
        return was_re_edit ? OverlayAction::InvalidateFrozenCache
                           : OverlayAction::Repaint;
    }
    if (annotation_controller_.Has_active_edit_interaction()) {
        (void)annotation_controller_.On_cancel();
        return OverlayAction::Repaint;
    }
    if (std::optional<AnnotationToolId> const active_tool =
            annotation_controller_.Active_tool();
        active_tool.has_value()) {
        if (annotation_controller_.Has_active_tool_gesture()) {
            if (annotation_controller_.On_cancel()) {
                return OverlayAction::Repaint;
            }
        } else if (annotation_controller_.Toggle_tool(*active_tool)) {
            return OverlayAction::Repaint;
        }
    }
    if (annotation_controller_.Set_selected_annotation(std::nullopt)) {
        return OverlayAction::Repaint;
    }
    if (!state_.final_selection.Is_empty()) {
        Set_final_selection({});
        state_.live_rect = {};
        return OverlayAction::InvalidateFrozenCache;
    }
    return OverlayAction::Close;
}

OverlayAction OverlayController::On_save_requested(bool save_as, bool copy_file_also) {
    if (state_.final_selection.Is_empty() || Is_manipulating()) {
        return OverlayAction::None;
    }
    if (save_as) {
        return copy_file_also ? OverlayAction::SaveAsAndCopyFile
                              : OverlayAction::SaveAs;
    }
    return copy_file_also ? OverlayAction::SaveDirectAndCopyFile
                          : OverlayAction::SaveDirect;
}

OverlayAction OverlayController::On_copy_to_clipboard_requested() {
    if (state_.final_selection.Is_empty() || Is_manipulating()) {
        return OverlayAction::None;
    }
    return OverlayAction::CopyToClipboard;
}

OverlayAction OverlayController::On_pin_requested() {
    if (state_.final_selection.Is_empty() || Is_manipulating()) {
        return OverlayAction::None;
    }
    return OverlayAction::PinToDesktop;
}

OverlayAction OverlayController::On_primary_press(
    OverlayModifierState mods, PointPx cursor_client, PointPx /*cursor_screen*/,
    std::optional<HWND> window_under_cursor,
    std::optional<size_t> monitor_index_under_cursor,
    std::optional<RectPx> window_rect_screen, RectPx virtual_desktop_bounds,
    SnapEdges const &visible_snap_edges, int32_t origin_x, int32_t origin_y,
    bool window_full_capture_available) {
    Update_virtual_desktop_client_bounds(virtual_desktop_bounds, origin_x, origin_y);

    // ---- Modifier-preview commit path ----
    if ((mods.shift || mods.ctrl) && state_.modifier_preview) {
        state_.final_selection = state_.live_rect;
        Reset_window_selection_metadata(false);
        if (mods.shift && mods.ctrl) {
            state_.selection_source = SaveSelectionSource::Desktop;
        } else if (mods.shift) {
            state_.selection_source = SaveSelectionSource::Monitor;
            if (monitor_index_under_cursor.has_value()) {
                state_.selection_monitor_index = *monitor_index_under_cursor;
            }
        } else { // ctrl only
            state_.selection_source = SaveSelectionSource::Window;
            if (window_under_cursor.has_value()) {
                state_.selection_window = *window_under_cursor;
            }
            if (!state_.final_selection.Is_empty() && window_full_capture_available &&
                window_rect_screen.has_value()) {
                RectPx const capture_rect_screen = window_rect_screen->Normalized();
                RectPx const capture_rect_client =
                    Screen_rect_to_client_rect(capture_rect_screen, origin_x, origin_y);
                state_.selection_capture_rect_screen = capture_rect_screen;
                state_.selection_capture_offset_px = {
                    state_.final_selection.left - capture_rect_client.left,
                    state_.final_selection.top - capture_rect_client.top};
                state_.selection_uses_full_window_capture = true;
                state_.selection_has_offscreen_capture =
                    capture_rect_client != state_.final_selection;
            }
        }
        state_.modifier_preview = false;
        state_.live_rect = {};
        return OverlayAction::InvalidateFrozenCache;
    }

    // ---- When a committed selection exists, resolve resize / tool / move ----
    if (!state_.final_selection.Is_empty() && !state_.dragging &&
        !state_.handle_dragging && !state_.move_dragging) {
        bool const restrict_annotation_edits =
            Restricts_annotation_edits_to_visible_selection();
        std::optional<AnnotationToolId> const active_tool =
            annotation_controller_.Active_tool();
        // Re-edit mode: text edit is active but no Text tool is selected.
        // Handle click-outside (commit) and click-inside (cursor reposition).
        if (annotation_controller_.Has_active_text_edit() &&
            (!active_tool.has_value() || *active_tool != AnnotationToolId::Text)) {
            TextEditController *const edit = annotation_controller_.Active_text_edit();
            TextDraftView const view = edit->Build_view();
            if (!view.Hit_bounds().Contains(cursor_client)) {
                bool const was_re_edit =
                    annotation_controller_.Editing_annotation_id().has_value();
                bool const has_text = view.annotation != nullptr &&
                                      Text_annotation_has_text(*view.annotation);
                Commit_active_text_edit();
                if (annotation_controller_.Obfuscate_rebuild_failed()) {
                    return OverlayAction::FailClose;
                }
                return (has_text || was_re_edit) ? OverlayAction::InvalidateFrozenCache
                                                 : OverlayAction::Repaint;
            }
            edit->On_pointer_press(cursor_client);
            return OverlayAction::Repaint;
        }
        if (active_tool.has_value() && *active_tool == AnnotationToolId::Text) {
            if (TextEditController *const edit =
                    annotation_controller_.Active_text_edit();
                edit != nullptr) {
                TextDraftView const view = edit->Build_view();
                if (!view.Hit_bounds().Contains(cursor_client)) {
                    bool const has_text = view.annotation != nullptr &&
                                          Text_annotation_has_text(*view.annotation);
                    if (has_text) {
                        annotation_controller_.Commit_text_annotation(undo_stack_,
                                                                      edit->Commit());
                    } else {
                        annotation_controller_.Cancel_text_draft();
                    }
                    if (!restrict_annotation_edits ||
                        state_.final_selection.Contains(cursor_client)) {
                        annotation_controller_.Begin_text_draft(cursor_client);
                    }
                    return has_text ? OverlayAction::InvalidateFrozenCache
                                    : OverlayAction::Repaint;
                }
            }
        }

        std::optional<SelectionHandle> const hit =
            Hit_test_border_zone(state_.final_selection, cursor_client);
        if (hit.has_value()) {
            state_.handle_dragging = true;
            state_.resize_handle = hit;
            state_.resize_anchor_rect = state_.final_selection;
            state_.live_rect = state_.final_selection;
            Rebuild_snap_edges(visible_snap_edges, origin_x, origin_y);
            return OverlayAction::Repaint;
        }

        if (active_tool.has_value()) {
            if (restrict_annotation_edits &&
                !state_.final_selection.Contains(cursor_client)) {
                return OverlayAction::None;
            }
            if (*active_tool == AnnotationToolId::Text &&
                annotation_controller_.Active_text_edit() == nullptr) {
                annotation_controller_.Begin_text_draft(cursor_client);
                return OverlayAction::Repaint;
            }
            return annotation_controller_.On_primary_press(cursor_client)
                       ? OverlayAction::Repaint
                       : OverlayAction::None;
        }

        if (mods.ctrl) {
            Clear_line_hover_state();
            state_.annotation_selection_pending = true;
            state_.annotation_selection_dragging = false;
            state_.annotation_selection_start_px = cursor_client;
            state_.annotation_selection_live_rect =
                RectPx::From_points(cursor_client, cursor_client);
            state_.annotation_selection_toggle_candidate_id =
                annotation_controller_.Annotation_id_at(cursor_client);
            return OverlayAction::Repaint;
        }

        // Option B (Magnetic Rail): with pure Alt held on a single selected line/arrow,
        // Alt+click an interior bend point to remove it, or Alt+drag anywhere along the
        // curve to insert and immediately drag a new control point in one gesture.
        if (mods.alt && !mods.shift &&
            annotation_controller_.Selected_annotation_count() == 1) {
            Annotation const *const sel_ann =
                annotation_controller_.Selected_annotation();
            if (LineAnnotation const *const sel_line =
                    sel_ann != nullptr ? std::get_if<LineAnnotation>(&sel_ann->data)
                                       : nullptr;
                sel_line != nullptr &&
                (!restrict_annotation_edits ||
                 state_.final_selection.Contains(cursor_client))) {
                std::optional<AnnotationEditTarget> const handle_target =
                    annotation_controller_.Selected_annotation_edit_target_at(
                        cursor_client);
                if (handle_target.has_value() &&
                    handle_target->kind ==
                        AnnotationEditTargetKind::LineControlPointHandle) {
                    Clear_line_hover_state();
                    if (annotation_controller_.Remove_line_control_point(
                            undo_stack_, sel_ann->id,
                            handle_target->control_point_index)) {
                        return OverlayAction::InvalidateFrozenCache;
                    }
                    return annotation_controller_.Obfuscate_rebuild_failed()
                               ? OverlayAction::FailClose
                               : OverlayAction::None;
                }
                bool const hit_endpoint =
                    handle_target.has_value() &&
                    (handle_target->kind == AnnotationEditTargetKind::LineStartHandle ||
                     handle_target->kind == AnnotationEditTargetKind::LineEndHandle);
                if (!hit_endpoint) {
                    if (std::optional<LineSplineProjection> const proj =
                            Hit_test_line_spline_rail(*sel_line, cursor_client);
                        proj.has_value()) {
                        Clear_line_hover_state();
                        PointPx const initial_point =
                            Clamp_annotation_cursor_to_visible_selection(
                                proj->projected_point);
                        PointPx const clamped_press =
                            Clamp_annotation_cursor_to_visible_selection(cursor_client);
                        return annotation_controller_.Begin_line_control_point_insert(
                                   sel_ann->id, proj->segment_index, initial_point,
                                   clamped_press)
                                   ? OverlayAction::Repaint
                                   : OverlayAction::None;
                    }
                }
            }
        }

        Clear_line_hover_state();
        if (std::optional<AnnotationEditTarget> const target =
                annotation_controller_.Annotation_edit_target_at(cursor_client);
            target.has_value()) {
            return annotation_controller_.Begin_annotation_edit(*target, cursor_client)
                       ? OverlayAction::Repaint
                       : OverlayAction::None;
        }

        bool const selection_changed =
            annotation_controller_.Set_selected_annotation(std::nullopt);
        if (state_.final_selection.Contains(cursor_client)) {
            state_.move_dragging = true;
            state_.move_grab_offset = {cursor_client.x - state_.final_selection.left,
                                       cursor_client.y - state_.final_selection.top};
            state_.move_anchor_rect = state_.final_selection;
            state_.live_rect = state_.final_selection;
            Rebuild_snap_edges(visible_snap_edges, origin_x, origin_y);
            return OverlayAction::Repaint;
        }

        return selection_changed ? OverlayAction::Repaint : OverlayAction::None;
    }

    // ---- Fresh drag ----
    Rebuild_snap_edges(visible_snap_edges, origin_x, origin_y);
    bool const snap_enabled = !mods.alt;
    PointPx snapped_start = cursor_client;
    if (snap_enabled) {
        snapped_start = Snap_point_to_fullscreen_crosshair_edges(
            cursor_client, state_.vertical_edges, state_.horizontal_edges,
            kSnapThresholdPx);
    }
    state_.start_px = snapped_start;
    state_.dragging = true;
    state_.final_selection = {};
    Reset_window_selection_metadata(true);
    state_.live_rect = RectPx::From_points(state_.start_px, state_.start_px);
    return OverlayAction::Repaint;
}

OverlayAction OverlayController::On_pointer_move(
    OverlayModifierState mods, PointPx cursor_client, PointPx cursor_screen,
    std::optional<RectPx> window_rect_screen, RectPx virtual_desktop_bounds,
    std::optional<size_t> monitor_index_under_cursor, int32_t origin_x,
    int32_t origin_y) {
    GREENFLAME_PROFILE_FUNCTION();

    Update_virtual_desktop_client_bounds(virtual_desktop_bounds, origin_x, origin_y);

    // Every field below that paint reads and this function (or
    // Apply_modifier_preview) writes. Keep in step with the branches.
    auto const drawn_state = [this] {
        return std::tuple(Selection_state(), state_.live_rect,
                          state_.annotation_selection_live_rect,
                          state_.annotation_selection_dragging, state_.modifier_preview,
                          line_rail_preview_px_, hovered_line_control_point_index_);
    };
    auto const drawn_before = drawn_state();
    bool const mods_changed = mods != last_pointer_mods_;
    last_pointer_mods_ = mods;
    bool annotation_changed = false;

    bool const snap_enabled = !mods.alt;
    PointPx const clamped_cursor =
        Clamp_annotation_cursor_to_visible_selection(cursor_client);

    if (state_.annotation_selection_pending) {
        int32_t const dx =
            std::abs(cursor_client.x - state_.annotation_selection_start_px.x);
        int32_t const dy =
            std::abs(cursor_client.y - state_.annotation_selection_start_px.y);
        if (!state_.annotation_selection_dragging &&
            (dx >= kAnnotationSelectionDragThresholdPx ||
             dy >= kAnnotationSelectionDragThresholdPx)) {
            state_.annotation_selection_dragging = true;
        }

        if (state_.annotation_selection_dragging) {
            state_.annotation_selection_live_rect = Clip_selection_rect_to_bounds(
                RectPx::From_points(state_.annotation_selection_start_px, cursor_client)
                    .Normalized(),
                state_.virtual_desktop_client_bounds);
        }
    } else if (state_.move_dragging) {
        int32_t const new_left = cursor_client.x - state_.move_grab_offset.x;
        int32_t const new_top = cursor_client.y - state_.move_grab_offset.y;
        RectPx candidate = RectPx::From_ltrb(
            new_left, new_top, new_left + state_.move_anchor_rect.Width(),
            new_top + state_.move_anchor_rect.Height());
        if (snap_enabled) {
            candidate =
                Snap_moved_rect_to_edges(candidate, state_.vertical_edges,
                                         state_.horizontal_edges, kSnapThresholdPx);
        }
        candidate = Clamp_moved_selection_to_bounds(
            candidate, state_.virtual_desktop_client_bounds);
        if (state_.selection_uses_full_window_capture &&
            candidate != state_.move_anchor_rect) {
            Reset_window_selection_metadata(true);
        }
        state_.live_rect = candidate;
    } else if (state_.handle_dragging && state_.resize_handle.has_value()) {
        RectPx candidate = Resize_rect_from_handle(
            state_.resize_anchor_rect, *state_.resize_handle, cursor_client);
        if (snap_enabled) {
            candidate = Snap_rect_to_edges(candidate, state_.vertical_edges,
                                           state_.horizontal_edges, kSnapThresholdPx);
        }
        PointPx const anchor = Anchor_point_for_resize_policy(state_.resize_anchor_rect,
                                                              *state_.resize_handle);
        candidate = Clip_selection_rect_to_bounds(candidate,
                                                  state_.virtual_desktop_client_bounds);
        state_.live_rect =
            Allowed_selection_rect(candidate, anchor, state_.cached_monitors);
        if (state_.selection_uses_full_window_capture &&
            state_.live_rect != state_.resize_anchor_rect) {
            Reset_window_selection_metadata(true);
        }
    } else if (state_.dragging) {
        RectPx candidate =
            RectPx::From_points(state_.start_px, cursor_client).Normalized();
        if (snap_enabled) {
            candidate = Snap_rect_to_edges(candidate, state_.vertical_edges,
                                           state_.horizontal_edges, kSnapThresholdPx);
        }
        candidate = Clip_selection_rect_to_bounds(candidate,
                                                  state_.virtual_desktop_client_bounds);
        state_.live_rect = candidate;
    } else if (annotation_controller_.Has_active_text_edit()) {
        if (TextEditController *const text_edit =
                annotation_controller_.Active_text_edit();
            text_edit != nullptr) {
            annotation_changed =
                text_edit->On_pointer_move(clamped_cursor, mods.primary_down);
        }
    } else if (annotation_controller_.Has_active_gesture()) {
        // Annotation gestures update their own draft or edit; true when it changed.
        annotation_changed =
            annotation_controller_.On_pointer_move(clamped_cursor, mods.primary_down);
    } else {
        Apply_modifier_preview(mods, cursor_screen, window_rect_screen,
                               virtual_desktop_bounds, monitor_index_under_cursor,
                               origin_x, origin_y);
        Update_line_hover_state(mods, cursor_client);
    }

    return (annotation_changed || mods_changed || drawn_state() != drawn_before)
               ? OverlayAction::Repaint
               : OverlayAction::None;
}

OverlayAction OverlayController::On_primary_release(OverlayModifierState mods,
                                                    PointPx cursor_client) {
    GREENFLAME_PROFILE_FUNCTION();

    bool const snap_enabled = !mods.alt;
    PointPx const clamped_cursor =
        Clamp_annotation_cursor_to_visible_selection(cursor_client);

    if (state_.annotation_selection_pending) {
        bool const had_drag_rect = state_.annotation_selection_dragging;
        bool selection_changed = false;
        if (state_.annotation_selection_dragging) {
            AnnotationSelection const touched_ids =
                annotation_controller_.Annotation_ids_intersecting_selection_rect(
                    state_.annotation_selection_live_rect);
            selection_changed =
                annotation_controller_.Add_selected_annotations(touched_ids);
        } else if (state_.annotation_selection_toggle_candidate_id.has_value()) {
            selection_changed = annotation_controller_.Toggle_selected_annotation(
                *state_.annotation_selection_toggle_candidate_id);
        }

        state_.annotation_selection_pending = false;
        state_.annotation_selection_dragging = false;
        state_.annotation_selection_toggle_candidate_id = std::nullopt;
        state_.annotation_selection_live_rect = {};
        return (selection_changed || had_drag_rect) ? OverlayAction::Repaint
                                                    : OverlayAction::None;
    }

    if (state_.move_dragging) {
        RectPx const selection_before_move = state_.move_anchor_rect;
        RectPx to_commit = Clamp_moved_selection_to_bounds(
            state_.live_rect, state_.virtual_desktop_client_bounds);
        if (snap_enabled) {
            to_commit =
                Snap_moved_rect_to_edges(to_commit, state_.vertical_edges,
                                         state_.horizontal_edges, kSnapThresholdPx);
        }
        to_commit = Clamp_moved_selection_to_bounds(
            to_commit, state_.virtual_desktop_client_bounds);
        PointPx const center = {to_commit.left + to_commit.Width() / 2,
                                to_commit.top + to_commit.Height() / 2};
        state_.final_selection =
            Allowed_selection_rect(to_commit, center, state_.cached_monitors);
        if (state_.selection_uses_full_window_capture &&
            state_.final_selection != selection_before_move) {
            Reset_window_selection_metadata(true);
        }
        state_.move_dragging = false;
        state_.live_rect = {};
        // Only the selection changed: the frozen frame is keyed by it and rebuilds.
        return OverlayAction::Repaint;
    }

    if (state_.handle_dragging && state_.resize_handle.has_value()) {
        RectPx const selection_before_resize = state_.resize_anchor_rect;
        RectPx to_commit = Clip_selection_rect_to_bounds(
            state_.live_rect, state_.virtual_desktop_client_bounds);
        if (snap_enabled) {
            to_commit = Snap_rect_to_edges(to_commit, state_.vertical_edges,
                                           state_.horizontal_edges, kSnapThresholdPx);
        }
        to_commit = Clip_selection_rect_to_bounds(to_commit,
                                                  state_.virtual_desktop_client_bounds);
        PointPx const anchor = Anchor_point_for_resize_policy(state_.resize_anchor_rect,
                                                              *state_.resize_handle);
        state_.final_selection =
            Allowed_selection_rect(to_commit, anchor, state_.cached_monitors);
        if (state_.selection_uses_full_window_capture &&
            state_.final_selection != selection_before_resize) {
            Reset_window_selection_metadata(true);
        }
        state_.handle_dragging = false;
        state_.resize_handle = std::nullopt;
        state_.live_rect = {};
        // Only the selection changed: the frozen frame is keyed by it and rebuilds.
        return OverlayAction::Repaint;
    }

    if (state_.dragging) {
        RectPx raw = RectPx::From_points(state_.start_px, cursor_client).Normalized();
        if (snap_enabled) {
            raw = Snap_rect_to_edges(raw, state_.vertical_edges,
                                     state_.horizontal_edges, kSnapThresholdPx);
        }
        raw = Clip_selection_rect_to_bounds(raw, state_.virtual_desktop_client_bounds);
        state_.final_selection =
            Allowed_selection_rect(raw, state_.start_px, state_.cached_monitors);
        Reset_window_selection_metadata(true);
        state_.dragging = false;
        // Only the selection changed: the frozen frame is keyed by it and rebuilds.
        return OverlayAction::Repaint;
    }

    if (annotation_controller_.Has_active_text_edit()) {
        if (TextEditController *const text_edit =
                annotation_controller_.Active_text_edit();
            text_edit != nullptr) {
            text_edit->On_pointer_release(clamped_cursor);
            return OverlayAction::Repaint;
        }
    }

    if (annotation_controller_.Has_active_gesture()) {
        (void)annotation_controller_.On_pointer_move(clamped_cursor, mods.primary_down);
        if (annotation_controller_.On_primary_release(undo_stack_)) {
            return OverlayAction::InvalidateFrozenCache;
        }
        return annotation_controller_.Obfuscate_rebuild_failed()
                   ? OverlayAction::FailClose
                   : OverlayAction::None;
    }

    return OverlayAction::None;
}

} // namespace greenflame::core
