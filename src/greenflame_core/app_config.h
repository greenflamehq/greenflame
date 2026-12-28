#pragma once

#include "greenflame_core/freehand_smoothing.h"
#include "greenflame_core/selection_wheel.h"
#include "greenflame_core/text_annotation_types.h"

namespace greenflame::core {

struct AppConfig final {
    static constexpr int32_t kDefaultBrushSize = 2;
    static constexpr int32_t kDefaultLineSize = 2;
    static constexpr bool kDefaultLineArrowStart = false;
    static constexpr bool kDefaultLineArrowEnd = true;
    static constexpr int32_t kDefaultRectSize = 2;
    static constexpr int32_t kDefaultEllipseSize = 2;
    static constexpr int32_t kDefaultHighlighterSize = 10;
    static constexpr int32_t kDefaultBubbleSize = 10;
    static constexpr int32_t kDefaultObfuscateBlockSize = 10;
    static constexpr int32_t kDefaultTextSize = 10;
    static constexpr int32_t kDefaultToolSizeOverlayDurationMs = 800;
    static constexpr int32_t kDefaultHighlighterPauseStraightenMs = 800;
    static constexpr FreehandSmoothingMode kDefaultBrushSmoothingMode =
        FreehandSmoothingMode::Smooth;
    static constexpr FreehandSmoothingMode kDefaultHighlighterSmoothingMode =
        FreehandSmoothingMode::Smooth;

    std::wstring default_save_dir = {};
    std::wstring last_save_as_dir = {};
    std::wstring filename_pattern_region = {};
    std::wstring filename_pattern_desktop = {};
    std::wstring filename_pattern_monitor = {};
    std::wstring filename_pattern_window = {};
    std::wstring default_save_format = {}; // "png" (default), "jpg"/"jpeg", or "bmp".
    COLORREF padding_color = Make_colorref(0x00, 0x00, 0x00);
    bool include_cursor = false;
    int32_t brush_size = kDefaultBrushSize;
    FreehandSmoothingMode brush_smoothing_mode = kDefaultBrushSmoothingMode;
    int32_t line_size = kDefaultLineSize;
    bool line_arrow_start = kDefaultLineArrowStart;
    bool line_arrow_end = kDefaultLineArrowEnd;
    int32_t rect_size = kDefaultRectSize;
    int32_t ellipse_size = kDefaultEllipseSize;
    int32_t highlighter_size = kDefaultHighlighterSize;
    FreehandSmoothingMode highlighter_smoothing_mode = kDefaultHighlighterSmoothingMode;
    int32_t bubble_size = kDefaultBubbleSize;
    int32_t obfuscate_block_size = kDefaultObfuscateBlockSize;
    bool obfuscate_risk_acknowledged = false;
    int32_t text_size = kDefaultTextSize;
    AnnotationColorPalette annotation_colors = kDefaultAnnotationColorPalette;
    COLORREF custom_annotation_color = kDefaultCustomAnnotationColor;
    int32_t current_annotation_color_index = kDefaultAnnotationColorIndex;
    bool current_annotation_color_is_custom = false;
    HighlighterColorPalette highlighter_colors = kDefaultHighlighterColorPalette;
    int32_t current_highlighter_color_index = kDefaultHighlighterColorIndex;
    int32_t highlighter_opacity_percent = kDefaultHighlighterOpacityPercent;
    int32_t highlighter_pause_straighten_ms = kDefaultHighlighterPauseStraightenMs;
    int32_t highlighter_pause_straighten_deadzone_px = 0;
    TextFontChoice text_current_font = TextFontChoice::Sans;
    std::vector<std::wstring> spell_check_languages =
        {}; // BCP-47 tags; empty = disabled
    TextFontChoice bubble_current_font = TextFontChoice::Sans;
    std::wstring text_font_sans = L"Arial";
    std::wstring text_font_serif = L"Times New Roman";
    std::wstring text_font_mono = L"Courier New";
    std::wstring text_font_art = L"Comic Sans MS";
    int32_t tool_size_overlay_duration_ms = kDefaultToolSizeOverlayDurationMs;
    bool show_balloons = true;
    bool show_selection_size_side_labels = true;
    bool show_selection_size_center_label = true;
    // One overlay window per monitor; false is one window over the whole desktop.
    bool overlay_window_per_monitor = true;

    void Normalize();

    [[nodiscard]] COLORREF Active_annotation_color() const noexcept {
        if (current_annotation_color_is_custom) {
            return custom_annotation_color;
        }
        return annotation_colors[static_cast<size_t>(
            Clamp_annotation_color_index(current_annotation_color_index))];
    }

    [[nodiscard]] bool operator==(AppConfig const &) const = default;
};

struct ConfigReloadDecision final {
    bool should_apply = false;
    bool spell_check_changed = false;
    bool issue_recovered = false;
    bool issue_introduced = false;

    [[nodiscard]] constexpr bool
    operator==(ConfigReloadDecision const &) const noexcept = default;
};

[[nodiscard]] bool Is_self_triggered_config_write(
    std::optional<std::string_view> last_saved_json,
    std::optional<std::string_view> current_file_json) noexcept;

[[nodiscard]] bool Spell_check_settings_changed(AppConfig const &before,
                                                AppConfig const &after);

[[nodiscard]] ConfigReloadDecision
Evaluate_config_reload(AppConfig const &current_config, bool had_issue,
                       AppConfig const &reloaded_config, bool has_issue,
                       bool matched_last_saved_json);

} // namespace greenflame::core
