#pragma once

#include "greenflame_core/annotation_palette.h"
#include "greenflame_core/mouse_move_history.h"
#include "greenflame_core/obfuscate_patch_cache.h"
#include "greenflame_core/overlay_animation.h"
#include "greenflame_core/overlay_controller.h"
#include "greenflame_core/overlay_help_content.h"
#include "greenflame_core/overlay_property_ui.h"
#include "greenflame_core/overlay_surface_layout.h"
#include "greenflame_core/rect_px.h"
#include "greenflame_core/selection_wheel.h"
#include "win/d2d_text_layout_engine.h"
#include "win/overlay_button.h"
#include "win/overlay_color_picker_dialog.h"
#include "win/overlay_help_overlay.h"
#include "win/overlay_warning_dialog.h"
#include "win/win32_services.h"

namespace greenflame {

namespace core {
struct AppConfig;
}
class IWindowQuery;
struct GdiCaptureResult;
struct D2DOverlayResources;

class IOverlayEvents {
  public:
    virtual ~IOverlayEvents() = default;
    virtual void On_overlay_closed() = 0;
    virtual void On_selection_copied_to_clipboard(core::RectPx screen_rect,
                                                  std::optional<HWND> window) = 0;
    virtual bool On_selection_pinned_to_desktop(core::RectPx screen_rect,
                                                GdiCaptureResult &capture) = 0;
    virtual void On_selection_saved_to_file(core::RectPx screen_rect,
                                            std::optional<HWND> window,
                                            HBITMAP thumbnail,
                                            std::wstring_view saved_path,
                                            bool file_copied_to_clipboard,
                                            bool file_copy_failed) = 0;
    // Called when one or more language tags in spell_check_languages are not
    // supported by the Windows spell checking API on this machine.
    virtual void On_spell_check_languages_unsupported(std::wstring_view warning) = 0;
    // The overlay could not open, or closed itself and cancelled the capture because
    // something went wrong (display change, lost device, lost mouse capture). reason
    // is one short sentence for the user.
    virtual void On_overlay_failed(std::wstring_view reason) = 0;
};

class OverlayWindow final {
  public:
    OverlayWindow(IOverlayEvents *events, core::AppConfig *config,
                  IWindowQuery *window_query);
    ~OverlayWindow();

    OverlayWindow(OverlayWindow const &) = delete;
    OverlayWindow &operator=(OverlayWindow const &) = delete;

    [[nodiscard]] static bool Register_window_class(HINSTANCE hinstance);
    [[nodiscard]] bool Create_and_show(HINSTANCE hinstance);
    void Destroy();
    void Set_hotkey_help_content(core::OverlayHelpContent const *content) noexcept;
    void Set_testing_toolbar(bool enable) noexcept;

    [[nodiscard]] bool Is_open() const;

    // Call after the app config has been reloaded from disk. When spell_check_changed
    // is true, rebuilds the spell check service (immediately if open, or lazily on next
    // Open()) and fires On_spell_check_languages_unsupported if any requested language
    // is unavailable on this machine.
    void On_config_updated(bool spell_check_changed = true);

  private:
    void Rebuild_spell_check_service();
    void Ensure_spell_check_service();
    enum class ToolbarButtonAction : uint8_t {
        SelectAnnotationTool,
        ToggleCapturedCursor,
        PinToDesktop,
        ShowHelp,
    };

    enum class ToolbarLayoutItemKind : uint8_t {
        Button,
        Spacer,
    };

    struct OverlayResources;
    struct ObfuscateSourceProvider;
    struct AsyncWgcPreviewWorker;
    class ModalScope;

    struct ToolbarButtonModel final {
        ToolbarButtonAction action = ToolbarButtonAction::SelectAnnotationTool;
        std::optional<core::AnnotationToolId> tool_id = std::nullopt;
        std::optional<core::LineArrowMode> line_arrow_mode = std::nullopt;
        OverlayToolbarGlyphId glyph = OverlayToolbarGlyphId::None;
        std::wstring tooltip = {};
        std::wstring label = {};
        uint8_t inline_group_id = core::kNoInlineToolbarGroup;
        bool active = false;
    };

    struct ToolbarLayoutItem final {
        ToolbarLayoutItemKind kind = ToolbarLayoutItemKind::Spacer;
        std::optional<ToolbarButtonModel> button = std::nullopt;
    };

    static LRESULT CALLBACK Static_wnd_proc(HWND hwnd, UINT msg, WPARAM wparam,
                                            LPARAM lparam);
    // hwnd is the window the message is for.
    LRESULT Wnd_proc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam);
    // rebuild_toolbar=false for pointer moves: they never change what the toolbar
    // reads (see Update_pointer_state_from_current_input).
    void Apply_action(core::OverlayAction action, bool rebuild_toolbar = true);
    LRESULT On_key_down(HWND hwnd, WPARAM wparam, LPARAM lparam);
    LRESULT On_key_up(HWND hwnd, WPARAM wparam, LPARAM lparam);
    LRESULT On_char(WPARAM wparam);
    LRESULT On_l_button_down();
    LRESULT On_l_button_dbl_clk();
    LRESULT On_mouse_move();
    LRESULT On_mouse_wheel(WPARAM wparam);
    LRESULT On_l_button_up();
    LRESULT On_r_button_down();
    LRESULT On_timer(HWND hwnd, WPARAM wparam);

    // The overlay's coordinates are virtual-desktop pixels: client pixel (0, 0) is the
    // virtual desktop's top-left, wherever the overlay windows sit.
    [[nodiscard]] core::PointPx Desktop_origin_px() const noexcept;
    // The virtual desktop in screen pixels, as captured at open.
    [[nodiscard]] core::RectPx Desktop_rect_screen() const noexcept;
    [[nodiscard]] core::PointPx Cursor_client_px() const;
    // Asks for a repaint of the overlay; Repaint_now paints before returning.
    void Request_repaint() const;
    void Repaint_now() const;

    void Build_default_save_name(std::wstring_view save_dir_for_num_scan,
                                 std::span<wchar_t> out) const;
    [[nodiscard]] std::wstring Resolve_default_save_directory() const;
    [[nodiscard]] core::RectPx Selection_screen_rect() const;
    [[nodiscard]] core::RectPx Selection_visible_screen_rect() const;
    void Save_directly_and_close(bool copy_saved_file_to_clipboard);
    void Save_as_and_close(bool copy_saved_file_to_clipboard);
    // A modal warning box over the overlay. The caller decides whether the overlay
    // closes afterwards.
    void Show_warning_box(wchar_t const *message);
    void Copy_to_clipboard_and_close();
    void Pin_to_desktop_and_close();
    [[nodiscard]] bool Build_selection_capture(GdiCaptureResult &out) const;
    [[nodiscard]] bool Build_rendered_selection_capture(GdiCaptureResult &out) const;
    void Notify_save_and_close(GdiCaptureResult &cropped, std::wstring_view saved_path,
                               bool file_copied_to_clipboard, bool file_copy_failed);

    LRESULT On_paint(HWND hwnd);
    LRESULT On_destroy();
    LRESULT On_close();

    // One overlay window. Each draws its part of the overlay into its own target of
    // a D2DOverlayResources (one device, so resources_index is 0 for now).
    struct OverlaySurface final {
        HWND hwnd = nullptr;
        core::RectPx rect_screen = {};
        core::RectPx rect_client = {};
        size_t resources_index = 0;
        size_t target_index = 0;
    };
    // Creates the windows and render targets for layout. On failure, everything it
    // made is gone again and failure says why.
    [[nodiscard]] bool Create_surfaces(core::OverlayLayout const &layout,
                                       std::wstring &failure);
    // Undoes a failed Create_surfaces without any session teardown.
    void Destroy_surfaces_quietly();
    [[nodiscard]] bool Is_surface(HWND hwnd) const noexcept;
    void Reassert_topmost() const;
    // Closes the overlay and cancels the capture, with a balloon saying reason. Runs
    // from a posted message, never inside painting or a capture change.
    void Post_fail_close(std::wstring_view reason);
    void On_fail_close_message();
    // Cancels the Save As dialog or message box that is up, so its caller returns.
    void End_modal_dialog() const;
    // True once a close is waiting: the overlay must not save or show anything more.
    [[nodiscard]] bool Close_requested() const noexcept;
    // While the session is locked or the display is off, DWM takes no frames: paints
    // are skipped instead of timing out, and one repaint follows the return.
    [[nodiscard]] bool Presentation_paused() const noexcept;
    void Set_presentation_paused(bool session_locked, bool display_off);
    // Closes the overlay when the monitors (if recheck_monitors) or a window moved away
    // from the layout.
    void Check_layout_still_matches(bool recheck_monitors);
    void Take_mouse_capture(HWND hwnd);
    void Release_mouse_capture();
    void On_capture_changed(HWND new_owner);
    LRESULT On_mouse_activate(HWND hwnd, WPARAM wparam, LPARAM lparam);
    void Log_gesture_frames();
    void Start_gesture_frames();
    void Note_gesture_input();
    LRESULT On_set_cursor(HWND hwnd, WPARAM wparam, LPARAM lparam);
    void Refresh_cursor();
    bool Refresh_hover_handle();
    [[nodiscard]] bool Handle_tool_size_delta(int32_t delta_steps);
    // True when the brush or the highlighter is the armed tool.
    [[nodiscard]] bool Is_freehand_tool_armed() const;
    // A press here goes to overlay UI (warning dialog, selection wheel, help, a toolbar
    // button), not to the selection or the annotations.
    [[nodiscard]] bool Press_lands_on_overlay_ui(core::PointPx cursor) const;
    // Brush and highlighter strokes take every mouse position Windows recorded, not one
    // per handled WM_MOUSEMOVE (GetMouseMovePointsEx). True while one is drawing.
    [[nodiscard]] bool Is_freehand_stroke_active() const;
    // Pointer refresh for a Shift, Ctrl or Alt change. During a freehand stroke it adds
    // no stroke point. Returns the cursor in client pixels.
    core::PointPx Refresh_pointer_for_modifier_keys(core::OverlayModifierState mods);
    // Feeds the positions recorded since the last one consumed, up to the current
    // message's, to the controller. Returns the newest point in client pixels.
    core::PointPx Feed_stroke_history(core::OverlayModifierState mods);
    void Log_stroke_input() const;
    void Schedule_style_coalesce_break() noexcept;
    void Cancel_style_coalesce_break() noexcept;
    [[nodiscard]] bool Read_clipboard_text(std::wstring &out) const;
    void Write_clipboard_text(std::wstring_view text) const;
    // Writes CF_UNICODETEXT, CF_RTF, and "HTML Format" in a single clipboard session.
    void Write_clipboard_rich_text(std::wstring_view plain_text, std::string_view rtf,
                                   std::string_view html) const;
    [[nodiscard]] bool Read_clipboard_rtf(std::string &out) const;
    [[nodiscard]] bool Read_clipboard_html(std::string &out) const;
    // Core reader: opens clipboard, copies format data to out, closes clipboard.
    [[nodiscard]] bool Read_clipboard_bytes(UINT fmt, std::string &out) const;
    void Reset_caret_blink();
    void Stop_caret_blink() noexcept;
    void Update_caret_blink_timer() noexcept;
    void Update_selected_annotation_marquee_timer() noexcept;
    void Schedule_tool_size_config_save() noexcept;
    void Flush_pending_tool_size_config_save();
    void Save_config_now();
    void Sync_line_arrow_config_from_controller();
    void Sync_shape_filled_config_from_controller();
    void Advance_selected_annotation_marquee_phase() noexcept;
    // Steps the animations whose WM_TIMER is starved by back-to-back paints.
    void Catch_up_timed_visuals() noexcept;
    void Cancel_highlighter_straighten_pending() noexcept;
    enum class ColorEditTarget : uint8_t {
        ToolDefault,
        SelectedAnnotation,
        LiveTextNewDraft,
        LiveTextReEdit,
    };
    enum class EyedropperOrigin : uint8_t {
        None,
        FromWheel,
        FromSwatchStrip,
        FromPanel
    };
    [[nodiscard]] std::wstring
    Resolve_effective_font_family(core::TextFontChoice choice,
                                  std::wstring_view explicit_family) const;
    [[nodiscard]] std::optional<core::RectPx> Toolbar_union_bounds() const noexcept;
    [[nodiscard]] core::RectPx Desktop_client_bounds() const noexcept;
    [[nodiscard]] std::optional<core::AnnotationLineEndpoint>
    Hit_test_selected_line_arrow_cap(core::PointPx cursor) const;
    void Refresh_property_pill_layout();
    void Dismiss_property_popups(bool revert_preview, bool repaint);
    void Clear_style_preview_patch(bool invalidate_cache);
    void Apply_live_color_preview(COLORREF color, ColorEditTarget target);
    void Apply_live_font_preview(std::wstring_view font_family, ColorEditTarget target);
    void Revert_live_style_preview();
    [[nodiscard]] bool Can_open_color_ui(ColorEditTarget &target_out,
                                         bool &is_highlighter_out) const noexcept;
    [[nodiscard]] COLORREF
    Resolve_target_committed_color(ColorEditTarget target,
                                   bool is_highlighter) const noexcept;
    [[nodiscard]] std::span<const COLORREF>
    Selection_wheel_palette(core::AnnotationWheelColorPalette &scratch) const noexcept;
    [[nodiscard]] std::optional<size_t>
    Selection_wheel_selected_segment() const noexcept;
    [[nodiscard]] std::optional<size_t> Explicit_selection_wheel_hover() const noexcept;
    [[nodiscard]] std::optional<size_t>
    Effective_selection_wheel_hover() const noexcept;
    void Open_selection_wheel_at_cursor(core::PointPx cursor);
    void Dismiss_selection_wheel(bool revert_preview, bool repaint);
    [[nodiscard]] bool Update_selection_wheel_hover(core::PointPx cursor);
    void Navigate_selection_wheel_by(int steps);
    void Select_selection_wheel_segment(size_t index);
    void Toggle_swatch_strip_from_pill();
    void Dismiss_swatch_strip(bool revert_preview, bool repaint);
    void Refresh_swatch_strip_layout();
    [[nodiscard]] std::optional<size_t> Effective_swatch_strip_hover() const noexcept;
    [[nodiscard]] bool Update_swatch_strip_hover(core::PointPx cursor);
    void Navigate_swatch_strip_by(int steps);
    void Activate_swatch_strip_item(size_t index);
    void Commit_color_for_target(COLORREF color, ColorEditTarget target,
                                 bool is_highlighter,
                                 std::optional<size_t> preset_index,
                                 bool is_custom_slot);
    void Toggle_font_dropdown_from_pill();
    void Dismiss_font_dropdown(bool revert_preview, bool repaint);
    void Refresh_font_dropdown_layout();
    [[nodiscard]] bool Update_font_dropdown_hover(core::PointPx cursor);
    void Commit_font_dropdown_entry(core::FontDropdownEntry chosen);
    [[nodiscard]] bool Update_property_pill_hover(core::PointPx cursor);
    [[nodiscard]] bool Activate_property_pill_item(size_t index);
    [[nodiscard]] bool Clear_toolbar_hover_states();
    [[nodiscard]] bool Update_toolbar_hover_states(core::PointPx cursor);
    [[nodiscard]] bool Should_show_brush_cursor_preview() const;
    [[nodiscard]] bool Should_show_square_cursor_preview() const;
    [[nodiscard]] bool Should_show_text_cursor_preview() const;
    [[nodiscard]] bool Should_force_obfuscate_repaint() const;
    [[nodiscard]] bool Is_selection_stable_for_help() const;
    void Show_help_overlay_at_cursor();
    void Hide_help_overlay(bool suppress_next_lbutton_up);
    void Show_obfuscate_warning_at_cursor();
    void Hide_obfuscate_warning();
    void Accept_obfuscate_warning();
    void Reject_obfuscate_warning();
    void Show_color_picker_at_cursor(ColorEditTarget target, COLORREF initial_color);
    void Hide_color_picker(bool suppress_next_lbutton_up);
    void Apply_custom_color(COLORREF color, ColorEditTarget target);
    [[nodiscard]] bool Is_eyedropper_active() const noexcept {
        return eyedropper_origin_ != EyedropperOrigin::None;
    }
    void Start_eyedropper(EyedropperOrigin origin, ColorEditTarget target);
    void Cancel_eyedropper(bool suppress_next_lbutton_up);
    void Commit_eyedropper_at(core::PointPx cursor_client);
    [[nodiscard]] COLORREF
    Sample_composited_pixel_color(core::PointPx cursor_client) const;
    void Toggle_captured_cursor_visibility();
    // Rebuilds every committed obfuscate through the commit path when the pixels
    // obfuscates are cut from changed (Ctrl+K, a window selection becoming a region
    // or back). False, after posting the fail-close, when one cannot be rebuilt.
    [[nodiscard]] bool Sync_obfuscates_to_source();
    [[nodiscard]] bool Is_captured_cursor_visible() const noexcept;
    [[nodiscard]] bool Current_capture_has_captured_cursor() const noexcept;
    [[nodiscard]] std::wstring Build_captured_cursor_tooltip() const;
    [[nodiscard]] std::wstring Build_pin_tooltip() const;
    [[nodiscard]] bool Rebuild_display_capture();
    [[nodiscard]] core::RectPx
    Visible_window_rect_screen(core::RectPx window_rect_screen) const noexcept;
    [[nodiscard]] std::optional<HWND>
    Resolve_ctrl_preview_window(core::PointPx cursor_screen,
                                std::optional<core::RectPx> &window_rect_screen) const;
    [[nodiscard]] bool Adopt_ctrl_window_capture(HWND window,
                                                 core::RectPx capture_rect_screen,
                                                 GdiCaptureResult &captured_base);
    void Request_ctrl_window_preview_async(HWND window,
                                           core::RectPx capture_rect_screen);
    void Clear_ctrl_window_preview_if_uncommitted();
    void On_wgc_preview_ready_message(uint64_t seq);
    [[nodiscard]] bool Update_ctrl_window_preview(HWND window,
                                                  core::RectPx capture_rect_screen);
    [[nodiscard]] bool
    Ensure_ctrl_window_preview_ready(HWND window, core::RectPx capture_rect_screen);
    void Shutdown_wgc_preview_worker() noexcept;
    [[nodiscard]] core::PointPx
    Update_pointer_state_from_current_input(core::OverlayModifierState mods);
    void Refresh_pointer_visual_overlays(core::PointPx cursor_client);
    void Restore_selection_state(core::OverlaySelectionState const &state);
    [[nodiscard]] bool Maybe_show_obfuscate_warning();
    [[nodiscard]] IOverlayTopLayer *Active_top_layer() noexcept;
    [[nodiscard]] std::wstring_view Hovered_toolbar_tooltip_text() const noexcept;
    [[nodiscard]] std::optional<core::RectPx> Hovered_toolbar_button_bounds() const;
    [[nodiscard]] OverlayButtonGlyph const *
    Resolve_toolbar_button_glyph(OverlayToolbarGlyphId glyph) const noexcept;
    [[nodiscard]] core::SnapEdges Collect_visible_snap_edges() const;

    void Rebuild_toolbar_buttons();
    [[nodiscard]] std::vector<core::PointPx>
    Compute_toolbar_positions(int button_count) const;

    struct ToolbarButtonEntry final {
        ToolbarButtonAction action = ToolbarButtonAction::SelectAnnotationTool;
        std::optional<core::AnnotationToolId> tool_id = std::nullopt;
        std::optional<core::LineArrowMode> line_arrow_mode = std::nullopt;
        OverlayToolbarGlyphId glyph = OverlayToolbarGlyphId::None;
        std::wstring tooltip = {};
        std::unique_ptr<IOverlayButton> button = {};
        uint8_t inline_group_id = core::kNoInlineToolbarGroup;

        ToolbarButtonEntry() = default;
        ToolbarButtonEntry(ToolbarButtonEntry const &) = delete;
        ToolbarButtonEntry &operator=(ToolbarButtonEntry const &) = delete;
        ToolbarButtonEntry(ToolbarButtonEntry &&) noexcept = default;
        ToolbarButtonEntry &operator=(ToolbarButtonEntry &&) noexcept = default;
    };

    struct PropertyPillAnchorState final {
        std::optional<uint64_t> annotation_id = std::nullopt;
        uint64_t geometry_signature = 0;
        std::optional<core::RectPx> toolbar_bounds = std::nullopt;
        core::RectPx selection = {};
        core::PillAnchor anchor = {};
        core::PointPx live_text_origin = {};
        core::PropertyPillSubjectKind subject = core::PropertyPillSubjectKind::None;
    };

    struct SelectionWheelState final {
        std::optional<size_t> mouse_hovered_segment = std::nullopt;
        std::optional<size_t> nav_hovered_segment = std::nullopt;
        core::PointPx center = {};
        int scroll_delta_remainder = 0;
        ColorEditTarget target = ColorEditTarget::ToolDefault;
        std::optional<core::CustomWheelActionTab> hovered_custom_tab = std::nullopt;
        bool visible = false;
        bool is_highlighter = false;
    };

    struct SwatchStripState final {
        core::SwatchStripLayout layout = {};
        std::optional<size_t> mouse_hovered_item = std::nullopt;
        std::optional<size_t> nav_hovered_item = std::nullopt;
        core::PointPx anchor_cursor = {};
        int scroll_delta_remainder = 0;
        ColorEditTarget target = ColorEditTarget::ToolDefault;
        bool visible = false;
        bool anchored_to_pill = false;
        bool is_highlighter = false;
    };

    struct FontDropdownState final {
        core::FontComboModel model = {};
        core::FontDropdownLayout layout = {};
        std::optional<core::TextAnnotationBaseStyle> live_text_before_preview =
            std::nullopt;
        int scroll_delta_remainder = 0;
        ColorEditTarget target = ColorEditTarget::ToolDefault;
        bool is_bubble_creation = false;
    };

    struct StrokeInput final {
        core::MouseMoveSample last_consumed = {};
        size_t history_points = 0; // points taken from the mouse history
        size_t gaps = 0;           // history overflowed: movement was lost
        size_t fallbacks = 0;      // history unavailable: message point only
    };
    // Member order keeps clang-analyzer-optin.performance.Padding quiet: 8-byte-aligned
    // members first, then 4-byte-aligned, then 1-byte-aligned. The unique_ptr owners
    // keep their relative order (it is their destruction order). The GREENFLAME_LOG
    // block stays last.
    IOverlayEvents *events_ = nullptr;
    core::AppConfig *config_ = nullptr;
    IWindowQuery *window_query_ = nullptr;
    // The window on the cursor's monitor when the overlay opened: it has keyboard
    // focus, owns the other windows, the timers, the clipboard and the dialogs.
    HWND primary_hwnd_ = nullptr;
    HPOWERNOTIFY display_state_notify_ = nullptr;
    HINSTANCE hinstance_ = nullptr;
    std::unique_ptr<OverlayResources> resources_;
    std::unique_ptr<ObfuscateSourceProvider> obfuscate_source_provider_;
    // The obfuscate preview patches of the active edit, kept while their source holds.
    // Emptied whenever no edit previews obfuscates.
    core::ObfuscatePatchCache obfuscate_patch_cache_ = {};
    // The provider's Source_generation() the committed obfuscates were built from.
    uint64_t obfuscate_source_generation_ = 0;
    uint64_t pending_wgc_preview_seq_ = 0;
    // Timed visuals, in QPC ticks: their WM_TIMER starves while paints keep coming.
    core::AnimationStepClock selected_annotation_marquee_clock_ = {};
    core::AnimationStepClock caret_blink_clock_ = {};
    int64_t caret_blink_step_qpc_ = 0; // 0: the caret is not blinking
    std::unique_ptr<D2DOverlayResources> d2d_resources_;
    std::unique_ptr<D2DTextLayoutEngine> text_layout_engine_;
    std::unique_ptr<Win32SpellCheckService> spell_check_service_;
    std::unique_ptr<AsyncWgcPreviewWorker> wgc_preview_worker_;
    std::vector<OverlaySurface> surfaces_ = {};
    std::vector<ToolbarButtonEntry> toolbar_buttons_;
    StrokeInput stroke_input_ = {};
    std::wstring fail_close_reason_ = {};
    core::OverlayLayout layout_ = {};
    std::vector<std::wstring> system_font_families_ = {};
    core::PillLayout property_pill_layout_ = {};
    std::optional<PropertyPillAnchorState> property_pill_anchor_ = std::nullopt;
    std::optional<size_t> property_pill_hovered_item_ = std::nullopt;
    SelectionWheelState selection_wheel_ = {};
    SwatchStripState swatch_strip_ = {};
    FontDropdownState font_dropdown_ = {};
    std::optional<core::AnnotationPreviewPatch> style_preview_patch_ = std::nullopt;
    std::optional<core::TextAnnotationBaseStyle> color_ui_live_text_before_preview_ =
        std::nullopt;
    OverlayHelpOverlay hotkey_help_overlay_ = {};
    OverlayWarningDialog obfuscate_warning_dialog_ = {};
    OverlayColorPickerDialog color_picker_dialog_ = {};
    core::OverlayController controller_;
    int modal_depth_ = 0; // a Save As dialog or message box is up
    int wait_timeout_streak_ = 0;
#if defined(DEBUG) || defined(GREENFLAME_LOG)
    // Debug hooks (Ctrl+Shift+Alt+F10 / F11 / F12): the next obfuscate preview build
    // fails, or the next paints report a lost device or frame-wait timeouts, to
    // exercise the close paths.
    int debug_force_wait_timeouts_ = 0;
#endif
    int mouse_wheel_delta_remainder_ = 0;
    int32_t selected_annotation_marquee_phase_px_ = 0;
    COLORREF eyedropper_sampled_color_ = core::kDefaultCustomAnnotationColor;
    core::PointPx highlighter_straighten_ref_pos_ = {};
    wchar_t pending_high_surrogate_ = L'\0';
    EyedropperOrigin eyedropper_origin_ = EyedropperOrigin::None;
    ColorEditTarget color_picker_target_ = ColorEditTarget::ToolDefault;
    ColorEditTarget eyedropper_target_ = ColorEditTarget::ToolDefault;
    bool highlighter_straighten_pending_ = false;
    bool creating_ = false;     // Create_surfaces is running
    bool closing_ = false;      // Destroy is running
    bool capture_held_ = false; // SetCapture since the last press
    bool releasing_capture_ = false;
    bool fail_close_posted_ = false;
    bool fail_close_pending_ = false; // waits for the modal dialog to end
    bool close_after_modal_ = false;  // Destroy asked for during a modal dialog
    bool close_after_modal_posted_ = false;
    bool session_locked_ = false;
    bool display_off_ = false;
#if defined(DEBUG) || defined(GREENFLAME_LOG)
    bool debug_force_device_lost_ = false;
    bool debug_force_patch_failure_ = false;
#endif
    bool testing_toolbar_ = false;
    bool spell_check_ready_ = false;
    bool caret_blink_visible_ = true;
    bool caret_blink_timer_running_ = false;
    bool selected_annotation_marquee_timer_running_ = false;
    bool tool_size_config_dirty_ = false;
    bool suppress_next_lbutton_up_ = false;
    // The last WM_LBUTTONDOWN went to overlay UI.
    bool last_press_on_overlay_ui_ = false;
    std::optional<core::SelectionHandle> last_hover_handle_;
    std::optional<core::AnnotationLineEndpoint> hovered_line_arrow_cap_;
    // The raw cursor (client px, before snapping) the last paint drew; nullopt before
    // the first paint of a session.
    std::optional<core::PointPx> last_painted_cursor_px_;
#if defined(GREENFLAME_LOG)
    // Frames of the current press-to-release gesture, for the debug log. QPC ticks.
    struct GestureFrame final {
        int64_t end_qpc = 0;         // the frame's paint ended
        int64_t input_qpc = 0;       // first input since the previous frame that
                                     // asked for a paint
        int64_t paint_start_qpc = 0; // WM_PAINT began
        int64_t wait_qpc = 0;        // ticks in the frame-latency wait
    };
    static constexpr size_t kGestureFrameCapacity = 4096;
    std::vector<GestureFrame> gesture_frames_ = {};
    bool gesture_frames_active_ = false;
    // First input since the last frame that asked for a paint; 0: none.
    int64_t gesture_pending_input_qpc_ = 0;
#endif
};

} // namespace greenflame
