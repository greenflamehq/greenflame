#pragma once

#include "greenflame_core/annotation_palette.h"
#include "greenflame_core/annotation_tool.h"
#include "greenflame_core/annotation_types.h"
#include "greenflame_core/rect_px.h"

namespace greenflame::core {

inline constexpr int32_t kPropertyPillHeightPx = 32;
inline constexpr int32_t kPropertyPillFloatGapPx = 10;
inline constexpr int32_t kPropertyPillDockGapPx = 8;
inline constexpr int32_t kPropertyPillNarrowCaptureWidthPx = 280;
inline constexpr int32_t kPropertyPillHorizontalPadPx = 6;
inline constexpr int32_t kPropertyPillItemGapPx = 4;
inline constexpr int32_t kPropertyPillDividerWidthPx = 9;
inline constexpr int32_t kPropertyPillControlHeightPx = 24;
inline constexpr int32_t kPropertyPillColorDotButtonWidthPx = 24;
inline constexpr int32_t kPropertyPillArrowButtonWidthPx = 24;
inline constexpr int32_t kPropertyPillStyleToggleWidthPx = 22;
inline constexpr int32_t kPropertyPillOpacityChipWidthPx = 34;
inline constexpr int32_t kPropertyPillToggleChipWidthPx = 58;
inline constexpr int32_t kPropertyPillObfuscateBlurWidthPx = 42;
inline constexpr int32_t kPropertyPillObfuscatePixelateWidthPx = 62;
inline constexpr int32_t kPropertyPillFontComboWidthPx = 148;
inline constexpr int32_t kPropertyPillSizeStepButtonWidthPx = 18;
inline constexpr int32_t kPropertyPillSizeValueWidthPx = 42;

inline constexpr int32_t kSwatchStripHeightPx = 34;
inline constexpr int32_t kSwatchStripPadPx = 6;
inline constexpr int32_t kSwatchDotSizePx = 20;
inline constexpr int32_t kSwatchDotGapPx = 5;
inline constexpr int32_t kSwatchActionButtonSizePx = 22;
inline constexpr int32_t kSwatchStripDividerWidthPx = 11;
inline constexpr int32_t kSwatchStripAnchorGapPx = 6;

inline constexpr int32_t kFontDropdownWidthPx = 220;
inline constexpr int32_t kFontDropdownRowHeightPx = 28;
inline constexpr int32_t kFontDropdownPadPx = 4;
inline constexpr int32_t kFontDropdownDividerHeightPx = 9;
inline constexpr int32_t kFontDropdownAnchorGapPx = 4;
inline constexpr int32_t kFontDropdownScrollbarWidthPx = 8;
inline constexpr size_t kFontDropdownMaxVisibleRows = 8;

enum class PillControlKind : uint8_t {
    ColorSwatch,
    LineArrowNone,
    LineArrowEnd,
    LineArrowStart,
    LineArrowBoth,
    ShapeOutlined,
    ShapeFilled,
    HighlighterOpacity,
    ObfuscateBlur,
    ObfuscatePixelate,
    FontCombo,
    SizeDecrement,
    SizeValue,
    SizeIncrement,
    TextBold,
    TextItalic,
    TextUnderline,
    TextStrikethrough,
};

enum class PillPlacementMode : uint8_t {
    DockedTop,
    DockedBottom,
    FloatingAbove,
    FloatingBelow,
    InsideTopFallback,
};

struct PillControlItem final {
    PillControlKind kind = PillControlKind::ColorSwatch;
    RectPx bounds = {};
    std::wstring label = {};
    COLORREF color = 0;
    int32_t value = 0;
    int32_t divider_x = 0;
    bool active = false;
    bool divider_before = false;

    bool operator==(PillControlItem const &) const noexcept = default;
};

struct PillLayout final {
    RectPx bounds = {};
    std::vector<PillControlItem> items = {};
    PillPlacementMode placement = PillPlacementMode::DockedTop;
    bool visible = false;
    bool is_selection_edit = false;
    bool is_live_text_edit = false;
    bool is_highlighter = false;

    [[nodiscard]] std::optional<size_t> Hit_test(PointPx pt) const noexcept;
    [[nodiscard]] PillControlItem const *
    Find_control(PillControlKind kind) const noexcept;

    bool operator==(PillLayout const &) const noexcept = default;
};

enum class PropertyPillSubjectKind : uint8_t {
    None,
    CreationTool,
    SelectedAnnotation,
    LiveTextEdit,
};

struct PillAnchor final {
    int32_t left = 0;
    int32_t top = 0;
    PillPlacementMode placement = PillPlacementMode::DockedTop;

    bool operator==(PillAnchor const &) const noexcept = default;
};

struct PillBuildParams final {
    PropertyPillSubjectKind subject = PropertyPillSubjectKind::None;
    RectPx selection = {};
    RectPx target_bounds = {};
    std::optional<RectPx> toolbar_bounds = std::nullopt;
    std::optional<PillAnchor> locked_anchor = std::nullopt;
    std::span<const RectPx> available_monitors = {};

    // Creation-mode fields (subject == CreationTool)
    AnnotationToolId creation_tool = AnnotationToolId::Freehand;

    // Selection-edit fields (subject == SelectedAnnotation)
    AnnotationKind selected_kind = AnnotationKind::Freehand;
    bool selected_is_highlighter = false;
    bool selected_shape_filled = false;
    LineArrowMode selected_line_arrow_mode = LineArrowMode::End;

    // Shared style values
    COLORREF active_color = 0;
    int32_t size_step = 0;
    int32_t display_size_value = 0; // px or pt depending on subject
    int32_t highlighter_opacity_percent = kDefaultHighlighterOpacityPercent;
    bool obfuscate_blur_mode = false;
    std::wstring font_family_label = {};
    bool font_dropdown_open = false;
    std::wstring font_filter_text = {};
    TextStyleFlags live_text_style_flags = {};
};

[[nodiscard]] PillLayout Compute_pill_layout(PillBuildParams const &params);

// ---------------------------------------------------------------------------
// Single-row swatch strip (replaces radial wheel)
// ---------------------------------------------------------------------------

enum class SwatchStripItemKind : uint8_t {
    PresetColor,
    CustomColor,
    ColorPicker,
    Eyedropper,
};

struct SwatchStripItem final {
    SwatchStripItemKind kind = SwatchStripItemKind::PresetColor;
    RectPx bounds = {};
    COLORREF color = 0;
    size_t slot_index = 0;
    int32_t divider_x = 0;
    bool selected = false;
    bool divider_before = false;

    bool operator==(SwatchStripItem const &) const noexcept = default;
};

struct SwatchStripLayout final {
    RectPx bounds = {};
    std::vector<SwatchStripItem> items = {};
    bool visible = false;
    bool is_highlighter = false;

    [[nodiscard]] std::optional<size_t> Hit_test(PointPx pt) const noexcept;
    [[nodiscard]] size_t Swatch_count() const noexcept;

    bool operator==(SwatchStripLayout const &) const noexcept = default;
};

struct SwatchStripBuildParams final {
    bool is_highlighter = false;
    AnnotationColorPalette annotation_colors = kDefaultAnnotationColorPalette;
    COLORREF custom_color = kDefaultCustomAnnotationColor;
    HighlighterColorPalette highlighter_colors = kDefaultHighlighterColorPalette;
    COLORREF active_color = 0;
    std::optional<size_t> active_preset_index = std::nullopt;
    bool active_is_custom = false;

    // Anchor: either aligned to a pill's color button, or centered at cursor.
    std::optional<RectPx> anchor_pill_bounds = std::nullopt;
    std::optional<RectPx> anchor_button_bounds = std::nullopt;
    PointPx anchor_cursor = {};
    bool prefer_above_anchor = false;
    std::span<const RectPx> available_monitors = {};
};

[[nodiscard]] SwatchStripLayout
Compute_swatch_strip_layout(SwatchStripBuildParams const &params);

[[nodiscard]] std::optional<size_t> Navigate_swatch_strip(size_t item_count,
                                                          std::optional<size_t> current,
                                                          int delta) noexcept;

[[nodiscard]] std::optional<size_t>
Swatch_strip_index_for_digit_key(SwatchStripLayout const &layout,
                                 wchar_t digit_char) noexcept;

// ---------------------------------------------------------------------------
// Classic Font Combo Box model & layout
// ---------------------------------------------------------------------------

struct FontDropdownEntry final {
    std::wstring family = {};
    std::optional<TextFontChoice> preset_choice = std::nullopt;
    bool is_pinned_default = false;
    bool divider_before = false;

    bool operator==(FontDropdownEntry const &) const noexcept = default;
};

class FontComboModel final {
  public:
    void Set_fonts(std::array<std::wstring_view, 4> configured_defaults,
                   std::span<const std::wstring> system_families);
    void Open(std::wstring_view active_family);
    void Close() noexcept;
    [[nodiscard]] bool Is_open() const noexcept { return open_; }

    void Set_filter(std::wstring_view filter);
    bool Append_filter_char(wchar_t ch);
    bool Backspace_filter();
    [[nodiscard]] std::wstring_view Filter() const noexcept { return filter_; }

    [[nodiscard]] std::span<const FontDropdownEntry> Filtered_entries() const noexcept {
        return filtered_;
    }
    [[nodiscard]] size_t Scroll_offset() const noexcept { return scroll_offset_; }
    [[nodiscard]] size_t Visible_row_count() const noexcept;
    [[nodiscard]] std::optional<size_t> Highlighted_index() const noexcept {
        return highlighted_index_;
    }
    [[nodiscard]] std::wstring_view Active_family() const noexcept {
        return active_family_;
    }
    [[nodiscard]] FontDropdownEntry const *Highlighted_entry() const noexcept;

    bool Set_highlighted_index(std::optional<size_t> index) noexcept;
    bool Move_highlight(int delta) noexcept;
    bool Scroll_by(int delta_rows) noexcept;

  private:
    void Rebuild_filtered();
    void Ensure_highlighted_visible() noexcept;

    std::vector<FontDropdownEntry> pinned_defaults_ = {};
    std::vector<FontDropdownEntry> system_entries_ = {};
    std::vector<FontDropdownEntry> filtered_ = {};
    std::wstring active_family_ = {};
    std::wstring filter_ = {};
    size_t scroll_offset_ = 0;
    std::optional<size_t> highlighted_index_ = std::nullopt;
    bool open_ = false;
};

struct FontDropdownRowView final {
    size_t entry_index = 0;
    RectPx bounds = {};
    std::wstring family = {};
    int32_t divider_y = 0;
    bool active = false;
    bool highlighted = false;
    bool divider_before = false;

    bool operator==(FontDropdownRowView const &) const noexcept = default;
};

struct FontDropdownLayout final {
    RectPx bounds = {};
    RectPx scrollbar_track = {};
    RectPx scrollbar_thumb = {};
    std::vector<FontDropdownRowView> rows = {};
    bool opens_upward = false;
    bool visible = false;

    [[nodiscard]] std::optional<size_t> Hit_test_row(PointPx pt) const noexcept;

    bool operator==(FontDropdownLayout const &) const noexcept = default;
};

struct FontDropdownBuildParams final {
    FontComboModel const *model = nullptr;
    RectPx combo_button_bounds = {};
    RectPx pill_bounds = {};
    PillPlacementMode pill_placement = PillPlacementMode::DockedTop;
    std::span<const RectPx> available_monitors = {};
};

[[nodiscard]] FontDropdownLayout
Compute_font_dropdown_layout(FontDropdownBuildParams const &params);

} // namespace greenflame::core
