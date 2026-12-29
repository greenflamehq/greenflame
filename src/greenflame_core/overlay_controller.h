#pragma once

#include "greenflame_core/annotation_controller.h"
#include "greenflame_core/command.h"
#include "greenflame_core/monitor_rules.h"
#include "greenflame_core/rect_px.h"
#include "greenflame_core/save_image_policy.h"
#include "greenflame_core/selection_handles.h"
#include "greenflame_core/snap_edge_builder.h"
#include "greenflame_core/undo_stack.h"

namespace greenflame::core {

class IObfuscateSourceProvider;

struct OverlayModifierState {
    bool shift = false;
    bool ctrl = false;
    bool alt = false;
    bool primary_down = false;

    constexpr bool operator==(OverlayModifierState const &) const noexcept = default;
};

enum class OverlayAction : uint8_t {
    None,
    Repaint,
    InvalidateFrozenCache,
    Close,
    SaveDirect,            // Ctrl+S
    SaveDirectAndCopyFile, // Ctrl+Alt+S
    SaveAs,                // Ctrl+Shift+S
    SaveAsAndCopyFile,     // Ctrl+Shift+Alt+S
    CopyToClipboard,       // Ctrl+C
    PinToDesktop,          // Ctrl+P
    // An obfuscate the change touches could not be rebuilt; the document is as it
    // was. Close the overlay and cancel the capture (fail closed).
    FailClose,
};

struct OverlaySelectionState final {
    RectPx final_selection = {};
    SaveSelectionSource selection_source = SaveSelectionSource::Region;
    std::optional<HWND> selection_window = std::nullopt;
    std::optional<size_t> selection_monitor_index = std::nullopt;
    RectPx selection_capture_rect_screen = {};
    PointPx selection_capture_offset_px =
        {}; // only meaningful when selection_uses_full_window_capture
    bool selection_uses_full_window_capture = false;
    bool selection_has_offscreen_capture = false;

    constexpr bool operator==(OverlaySelectionState const &) const noexcept = default;
};

struct OverlaySessionData {
    RectPx resize_anchor_rect = {};
    PointPx move_grab_offset = {};
    RectPx move_anchor_rect = {};
    PointPx start_px = {};
    RectPx virtual_desktop_client_bounds = {};
    RectPx live_rect = {};
    RectPx annotation_selection_live_rect = {};
    RectPx final_selection = {};
    std::vector<SnapEdgeSegmentPx> vertical_edges = {};
    std::vector<SnapEdgeSegmentPx> horizontal_edges = {};
    std::vector<MonitorWithBounds> cached_monitors = {};
    RectPx selection_capture_rect_screen = {};
    PointPx selection_capture_offset_px = {};
    std::optional<HWND> selection_window = std::nullopt;
    std::optional<size_t> selection_monitor_index = std::nullopt;
    std::optional<SelectionHandle> resize_handle = std::nullopt;
    std::optional<uint64_t> annotation_selection_toggle_candidate_id = std::nullopt;
    bool dragging = false;
    bool annotation_selection_pending = false;
    bool annotation_selection_dragging = false;
    bool handle_dragging = false;
    bool move_dragging = false;
    bool modifier_preview = false;
    bool selection_uses_full_window_capture = false;
    bool selection_has_offscreen_capture = false;
    PointPx annotation_selection_start_px = {};
    SaveSelectionSource selection_source = SaveSelectionSource::Region;

    void Reset_for_session();
};

class OverlayController final {
  public:
    OverlayController();
    explicit OverlayController(std::vector<MonitorWithBounds> monitors);
    OverlayController(OverlayController const &) = delete;
    OverlayController &operator=(OverlayController const &) = delete;
    OverlayController(OverlayController &&) = delete;
    OverlayController &operator=(OverlayController &&) = delete;

    void Reset_for_session(std::vector<MonitorWithBounds> monitors);
    void Refresh_snap_edges(SnapEdges const &visible_snap_edges, int32_t origin_x,
                            int32_t origin_y);

    // WM_LBUTTONDBLCLK
    [[nodiscard]] OverlayAction On_primary_double_press(PointPx cursor_client);
    // WM_RBUTTONDOWN when no tool wheel is shown (removes hovered spline control point)
    [[nodiscard]] OverlayAction On_secondary_press(PointPx cursor_client);
    // True when a double-click must act as a plain press: an annotation tool is armed
    // (and no text is being typed), so a fast second click starts a new stroke or
    // shape. Otherwise the double-click goes to On_primary_double_press.
    [[nodiscard]] bool Double_press_is_press() const noexcept;

    // WM_LBUTTONDOWN: all Win32 queries are pre-resolved by caller.
    [[nodiscard]] OverlayAction
    On_primary_press(OverlayModifierState mods, PointPx cursor_client,
                     PointPx cursor_screen, std::optional<HWND> window_under_cursor,
                     std::optional<size_t> monitor_index_under_cursor,
                     std::optional<RectPx> window_rect_screen,
                     RectPx virtual_desktop_bounds, SnapEdges const &visible_snap_edges,
                     int32_t origin_x, int32_t origin_y,
                     bool window_full_capture_available = false);

    // WM_MOUSEMOVE, and modifier keys (Refresh_pointer_for_modifier_keys).
    // Repaint only when something this call changed is drawn: the selection and
    // preview state it writes, an annotation draft or edit, a text selection, or the
    // modifier keys (paint snaps the crosshair unless Alt is down). The cursor itself
    // is the window's business (Cursor_guides_visible).
    [[nodiscard]] OverlayAction
    On_pointer_move(OverlayModifierState mods, PointPx cursor_client,
                    PointPx cursor_screen, std::optional<RectPx> window_rect_screen,
                    RectPx virtual_desktop_bounds,
                    std::optional<size_t> monitor_index_under_cursor, int32_t origin_x,
                    int32_t origin_y);

    // WM_LBUTTONUP
    [[nodiscard]] OverlayAction On_primary_release(OverlayModifierState mods,
                                                   PointPx cursor_client);

    // Escape key
    [[nodiscard]] OverlayAction On_cancel();

    // Ctrl+S variants; returns None if selection is empty.
    [[nodiscard]] OverlayAction On_save_requested(bool save_as, bool copy_file_also);

    // Ctrl+C; returns None if selection is empty.
    [[nodiscard]] OverlayAction On_copy_to_clipboard_requested();

    // Ctrl+P; returns None if selection is empty.
    [[nodiscard]] OverlayAction On_pin_requested();

    // Shift/Ctrl/Alt key-down or key-up.
    // new_mods = full resolved modifier state after the event.
    // Hints are empty on key-up (preview is cleared, not updated).
    [[nodiscard]] OverlayAction
    On_modifier_changed(OverlayModifierState new_mods, PointPx cursor_screen,
                        std::optional<RectPx> window_rect_screen,
                        RectPx virtual_desktop_bounds,
                        std::optional<size_t> monitor_index_under_cursor,
                        int32_t origin_x, int32_t origin_y);

    [[nodiscard]] OverlaySessionData const &State() const noexcept { return state_; }
    [[nodiscard]] OverlaySelectionState Selection_state() const noexcept;

    void Set_final_selection(RectPx r);
    void Restore_selection_state(OverlaySelectionState const &state);

    void Push_command(std::unique_ptr<ICommand> cmd);
    // Undo and redo do nothing (return false) while a manipulation is in progress
    // or when the stack has nothing to undo/redo.
    // They rebuild obfuscate rasters when the step changed the annotations; on a
    // failed rebuild Obfuscate_rebuild_failed() turns true: close the overlay.
    [[nodiscard]] bool Can_undo() const noexcept { return undo_stack_.Can_undo(); }
    [[nodiscard]] bool Can_redo() const noexcept { return undo_stack_.Can_redo(); }
    [[nodiscard]] bool Last_history_step_changed_annotations() const noexcept {
        return last_history_step_changed_annotations_;
    }
    bool Undo();
    bool Redo();

    [[nodiscard]] OverlayAction On_annotation_tool_hotkey(wchar_t hotkey,
                                                          bool shift = false);
    [[nodiscard]] OverlayAction On_select_annotation_tool(AnnotationToolId id);
    [[nodiscard]] OverlayAction On_select_line_arrow_preset(LineArrowMode mode);
    [[nodiscard]] LineArrowMode Line_arrow_mode() const noexcept;
    [[nodiscard]] bool Set_line_arrow_mode(LineArrowMode mode) noexcept;
    [[nodiscard]] bool Rect_filled() const noexcept;
    [[nodiscard]] bool Set_rect_filled(bool filled) noexcept;
    [[nodiscard]] bool Ellipse_filled() const noexcept;
    [[nodiscard]] bool Set_ellipse_filled(bool filled) noexcept;
    [[nodiscard]] OverlayAction On_delete_selected_annotation();
    [[nodiscard]] std::vector<AnnotationToolbarButtonView>
    Build_annotation_toolbar_button_views() const;
    [[nodiscard]] std::span<const Annotation> Annotations() const noexcept;
    [[nodiscard]] Annotation const *Draft_annotation() const noexcept;
    [[nodiscard]] std::span<const PointPx> Draft_freehand_points() const noexcept;
    [[nodiscard]] std::optional<StrokeStyle> Draft_freehand_style() const noexcept;
    [[nodiscard]] FreehandSmoothingMode Draft_freehand_smoothing_mode() const noexcept;
    [[nodiscard]] Annotation const *Selected_annotation() const noexcept;
    [[nodiscard]] std::optional<RectPx> Selected_annotation_bounds() const noexcept;
    [[nodiscard]] bool Has_selected_annotations() const noexcept;
    [[nodiscard]] size_t Selected_annotation_count() const noexcept;
    [[nodiscard]] std::optional<AnnotationEditTarget>
    Annotation_edit_target_at(PointPx cursor) const noexcept;
    // For the cursor shape on every move: the selection only, no document scan.
    [[nodiscard]] std::optional<AnnotationEditTarget>
    Selected_annotation_edit_target_at(PointPx cursor) const noexcept;
    [[nodiscard]] std::optional<AnnotationToolId>
    Active_annotation_tool() const noexcept;
    void Set_text_layout_engine(ITextLayoutEngine *engine) noexcept;
    void Set_spell_check_service(ISpellCheckService *service) noexcept;
    [[nodiscard]] bool Has_active_text_edit() const noexcept;
    [[nodiscard]] TextEditController *Active_text_edit() noexcept;
    [[nodiscard]] TextEditController const *Active_text_edit() const noexcept;
    [[nodiscard]] int32_t Text_point_size() const noexcept;
    [[nodiscard]] TextFontChoice Text_current_font() const noexcept;
    // No style changes during a manipulation (see Is_manipulating) or while typing
    // in a text edit session: style setters and Adjust_tool_size refuse, change
    // nothing and return false (nullopt). Tool changes refuse only during a
    // manipulation.
    [[nodiscard]] bool Set_text_current_font(TextFontChoice choice) noexcept;
    [[nodiscard]] std::wstring_view Text_current_font_family() const noexcept;
    [[nodiscard]] bool Set_text_current_font_family(std::wstring_view font_family);
    [[nodiscard]] TextFontChoice Bubble_current_font() const noexcept;
    [[nodiscard]] bool Set_bubble_current_font(TextFontChoice choice) noexcept;
    [[nodiscard]] std::wstring_view Bubble_current_font_family() const noexcept;
    [[nodiscard]] bool Set_bubble_current_font_family(std::wstring_view font_family);
    [[nodiscard]] bool Set_active_text_draft_color(COLORREF color);
    [[nodiscard]] bool Set_active_text_draft_font(TextFontChoice choice);
    [[nodiscard]] bool Set_active_text_draft_font_family(std::wstring_view font_family);
    [[nodiscard]] std::optional<int32_t>
    Adjust_active_text_draft_size(int32_t delta_steps);
    [[nodiscard]] bool Toggle_active_text_draft_style(TextStyleToggle which);
    // Commits the text being typed or re-edited. After it, Obfuscate_rebuild_failed()
    // says whether an obfuscate above a re-edited text could not be rebuilt.
    bool Commit_active_text_edit();
    // True when a change (edit release, new obfuscate, delete, text re-edit), undo,
    // redo or Recompute_obfuscates could not build an obfuscate: the overlay must close
    // (OverlayAction::FailClose). Undo/redo and Recompute_obfuscates do not clear it.
    [[nodiscard]] bool Obfuscate_rebuild_failed() const noexcept;
    void Cancel_text_draft();
    [[nodiscard]] std::optional<uint64_t> Editing_annotation_id() const noexcept;
    [[nodiscard]] bool Has_active_annotation_edit() const noexcept;
    [[nodiscard]] std::optional<AnnotationEditHandleKind>
    Active_annotation_edit_handle() const noexcept;
    [[nodiscard]] std::optional<PointPx> Line_rail_preview_point() const noexcept {
        return line_rail_preview_px_;
    }
    [[nodiscard]] std::optional<size_t>
    Highlighted_line_control_point_index() const noexcept;
    [[nodiscard]] std::vector<size_t> Active_obfuscate_preview_indices() const;
    // The annotations the active edit changes, with their state at the edit's start.
    [[nodiscard]] std::span<const AnnotationEditPreview>
    Active_annotation_edit_previews() const noexcept;
    [[nodiscard]] COLORREF Annotation_color() const noexcept;
    [[nodiscard]] COLORREF Brush_annotation_color() const noexcept;
    [[nodiscard]] COLORREF Highlighter_color() const noexcept;
    [[nodiscard]] int32_t Highlighter_opacity_percent() const noexcept;
    void Set_tool_size_step(AnnotationToolId tool, int32_t step) noexcept;
    [[nodiscard]] int32_t Tool_size_step(AnnotationToolId tool) const noexcept;
    [[nodiscard]] int32_t Tool_physical_size(AnnotationToolId tool) const noexcept;
    [[nodiscard]] bool Set_annotation_color(COLORREF color) noexcept;
    [[nodiscard]] bool Set_brush_annotation_color(COLORREF color) noexcept;
    [[nodiscard]] bool Set_brush_smoothing_mode(FreehandSmoothingMode mode) noexcept;
    [[nodiscard]] bool Set_highlighter_color(COLORREF color) noexcept;
    [[nodiscard]] bool
    Set_highlighter_smoothing_mode(FreehandSmoothingMode mode) noexcept;
    [[nodiscard]] bool
    Set_highlighter_opacity_percent(int32_t opacity_percent) noexcept;
    [[nodiscard]] std::optional<int32_t> Adjust_tool_size(int32_t delta_steps);
    [[nodiscard]] bool Can_edit_selected_annotation() const noexcept;
    [[nodiscard]] std::optional<int32_t> Selected_annotation_size_step() const noexcept;
    void Break_selected_annotation_style_coalescing() noexcept;
    [[nodiscard]] OverlayAction
    Edit_selected_annotation_style(SelectedAnnotationStyleMutation const &mutation);
    [[nodiscard]] OverlayAction Set_selected_annotation_color(COLORREF color);
    [[nodiscard]] OverlayAction Set_selected_line_arrow_mode(LineArrowMode mode);
    [[nodiscard]] OverlayAction
    Toggle_selected_line_endpoint_arrow(AnnotationLineEndpoint endpoint);
    [[nodiscard]] OverlayAction Set_selected_shape_filled(bool filled);
    [[nodiscard]] OverlayAction
    Set_selected_highlighter_opacity_percent(int32_t opacity_percent);
    [[nodiscard]] OverlayAction Set_selected_obfuscate_blur_mode(bool blur);
    [[nodiscard]] OverlayAction Set_selected_text_font(TextFontChoice choice);
    [[nodiscard]] OverlayAction
    Set_selected_text_font_family(std::wstring_view font_family);
    [[nodiscard]] OverlayAction Adjust_selected_annotation_size(int32_t delta_steps);
    [[nodiscard]] bool Should_show_annotation_toolbar() const noexcept;
    // Crosshair, coordinate tooltip and magnifier follow the cursor. Same rule as
    // show_cursor_guides in Draw_live_layer (d2d_paint.cpp): keep them in step.
    [[nodiscard]] bool Cursor_guides_visible() const noexcept;
    [[nodiscard]] bool Can_interact_with_annotation_toolbar() const noexcept;
    [[nodiscard]] bool Should_show_selected_annotation_handles() const noexcept;
    [[nodiscard]] bool Has_active_annotation_gesture() const noexcept;
    [[nodiscard]] bool Straighten_highlighter_stroke() noexcept;
    [[nodiscard]] bool Is_annotation_dragging() const noexcept;
    [[nodiscard]] bool Has_annotation_at(PointPx cursor) const noexcept;
    void Set_obfuscate_source_provider(IObfuscateSourceProvider *provider) noexcept;
    // Rebuilds every obfuscate's raster from the current source (after Ctrl+K rebuilt
    // the capture, or a window selection became a region; Undo and Redo rebuild only
    // the obfuscates their step can change). False, with Obfuscate_rebuild_failed()
    // set, when one cannot be rebuilt: close the overlay.
    [[nodiscard]] bool Recompute_obfuscates();

    // True while the pointer is down on a drawing, an annotation edit, a selection
    // drag or a marquee. Style, tool and document commands (undo, redo, save, copy,
    // pin, delete) wait until it ends. Gesture modifiers (Shift, Ctrl, Alt) and
    // Escape still act. A text edit session is not a manipulation: its own keys
    // (text undo, Delete, Tab) keep working.
    [[nodiscard]] bool Is_manipulating() const noexcept;

  private:
    [[nodiscard]] bool Step_history(bool redo);
    [[nodiscard]] bool Blocks_style_change() const noexcept;
    void Reset_window_selection_metadata(bool reset_source) noexcept;
    [[nodiscard]] bool Restricts_annotation_edits_to_visible_selection() const noexcept;
    [[nodiscard]] PointPx
    Clamp_annotation_cursor_to_visible_selection(PointPx cursor) const noexcept;
    void Rebuild_snap_edges(SnapEdges const &screen_edges, int32_t origin_x,
                            int32_t origin_y);
    void Update_virtual_desktop_client_bounds(RectPx virtual_desktop_bounds,
                                              int32_t origin_x, int32_t origin_y);
    void Apply_modifier_preview(OverlayModifierState mods, PointPx cursor_screen,
                                std::optional<RectPx> window_rect_screen,
                                RectPx virtual_desktop_bounds,
                                std::optional<size_t> monitor_index, int32_t origin_x,
                                int32_t origin_y);
    void Clear_line_hover_state() noexcept;
    void Update_line_hover_state(OverlayModifierState mods,
                                 PointPx cursor_client) noexcept;

    OverlaySessionData state_;
    UndoStack undo_stack_;
    AnnotationController annotation_controller_;
    OverlayModifierState last_pointer_mods_ = {};
    std::optional<PointPx> line_rail_preview_px_ = std::nullopt;
    std::optional<size_t> hovered_line_control_point_index_ = std::nullopt;
    bool last_history_step_changed_annotations_ = false;
};

} // namespace greenflame::core
