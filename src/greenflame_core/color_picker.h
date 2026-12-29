#pragma once

#include "greenflame_core/annotation_palette.h"
#include "greenflame_core/rect_px.h"

namespace greenflame::core {

struct HsvColor final {
    float hue_degrees = 0.0f; // [0, 360)
    float saturation = 0.0f;  // [0, 1]
    float value = 0.0f;       // [0, 1]
};

struct HslColor final {
    float hue_degrees = 0.0f; // [0, 360)
    float saturation = 0.0f;  // [0, 1]
    float lightness = 0.0f;   // [0, 1]
};

struct RgbChannels final {
    uint8_t red = 0;
    uint8_t green = 0;
    uint8_t blue = 0;

    [[nodiscard]] constexpr bool
    operator==(RgbChannels const &) const noexcept = default;
};

struct HslChannels final {
    uint16_t hue = 0;       // [0, 359]
    uint8_t saturation = 0; // [0, 100]
    uint8_t lightness = 0;  // [0, 100]

    [[nodiscard]] constexpr bool
    operator==(HslChannels const &) const noexcept = default;
};

[[nodiscard]] constexpr RgbChannels Colorref_to_rgb(COLORREF color) noexcept {
    constexpr COLORREF channel_mask = 0xFFu;
    constexpr unsigned green_shift = 8u;
    constexpr unsigned blue_shift = 16u;
    return RgbChannels{
        .red = static_cast<uint8_t>(color & channel_mask),
        .green = static_cast<uint8_t>((color >> green_shift) & channel_mask),
        .blue = static_cast<uint8_t>((color >> blue_shift) & channel_mask),
    };
}

[[nodiscard]] HsvColor Colorref_to_hsv(COLORREF color) noexcept;
[[nodiscard]] COLORREF Hsv_to_colorref(HsvColor hsv) noexcept;
[[nodiscard]] HslColor Colorref_to_hsl(COLORREF color) noexcept;
[[nodiscard]] COLORREF Hsl_to_colorref(HslColor hsl) noexcept;
[[nodiscard]] HslChannels Hsl_to_channels(HslColor hsl) noexcept;
[[nodiscard]] COLORREF Hue_to_pure_colorref(float hue_degrees) noexcept;
[[nodiscard]] std::wstring Format_colorref_hex_upper(COLORREF color);
[[nodiscard]] std::optional<COLORREF>
Try_parse_hex_color(std::wstring_view text) noexcept;
[[nodiscard]] std::optional<COLORREF>
Try_parse_rgb_color(std::wstring_view text) noexcept;
[[nodiscard]] std::optional<HslColor>
Try_parse_hsl_color(std::wstring_view text) noexcept;

enum class ColorPickerModel : uint8_t {
    Rgb,
    Hsl,
};

enum class ColorPickerField : uint8_t {
    None,
    Hex,
    Channel0,
    Channel1,
    Channel2,
};

struct ColorPickerLayout final {
    static constexpr int32_t kPanelWidthPx = 536;
    static constexpr int32_t kPanelHeightPx = 348;
    static constexpr int32_t kPanelMarginPx = 24;
    static constexpr int32_t kPaddingPx = 22;
    static constexpr int32_t kSvSizePx = 248;
    static constexpr int32_t kHueWidthPx = 20;
    static constexpr int32_t kSwatchWidthPx = 98;
    static constexpr int32_t kSwatchHeightPx = 34;
    static constexpr int32_t kRightColumnWidthPx = 196;
    static constexpr int32_t kButtonHeightPx = 34;
    static constexpr int32_t kHexFieldWidthPx = 96;
    static constexpr int32_t kFieldHeightPx = 30;
    static constexpr int32_t kModeSegmentWidthPx = 45;
    static constexpr int32_t kChannelFieldWidthPx = 60;
    static constexpr int32_t kChannelFieldGapPx = 8;
    static constexpr int32_t kActionButtonWidthPx = 93;

    RectPx panel_rect = {};
    RectPx sv_rect = {};
    RectPx hue_rect = {};
    RectPx prev_swatch_rect = {};
    RectPx new_swatch_rect = {};
    RectPx eyedropper_button_rect = {};
    RectPx hex_field_rect = {};
    RectPx rgb_mode_button_rect = {};
    RectPx hsl_mode_button_rect = {};
    std::array<RectPx, 3> channel_field_rects = {};
    RectPx apply_button_rect = {};
    RectPx cancel_button_rect = {};

    [[nodiscard]] bool operator==(ColorPickerLayout const &) const noexcept = default;
};

[[nodiscard]] ColorPickerLayout
Compute_color_picker_layout(RectPx available_rect) noexcept;

enum class ColorPickerDragTarget : uint8_t { None, SvSquare, HueBar };

enum class ColorPickerAction : uint8_t {
    None,
    Repaint,
    Apply,
    Cancel,
    StartEyedropper,
};

enum class ColorPickerKey : uint8_t {
    Enter,
    Escape,
    Tab,
    Backspace,
    Delete,
    Left,
    Right,
    Up,
    Down,
    Home,
    End,
    SelectAll,
};

class ColorPickerState final {
  public:
    static constexpr size_t kMaxHexChars = 7; // "#RRGGBB"
    static constexpr size_t kMaxChannelChars = 3;

    void Open(COLORREF initial_color);
    void Set_color(COLORREF color);
    void Set_color_model(ColorPickerModel model);

    [[nodiscard]] ColorPickerAction On_mouse_down(PointPx point,
                                                  ColorPickerLayout const &layout);
    [[nodiscard]] bool On_mouse_move(PointPx point, ColorPickerLayout const &layout);
    [[nodiscard]] bool On_mouse_up() noexcept;
    [[nodiscard]] ColorPickerAction On_key(ColorPickerKey key, bool shift_down = false);
    [[nodiscard]] bool On_char(wchar_t ch);
    [[nodiscard]] bool On_paste(std::wstring_view text);

    [[nodiscard]] COLORREF Initial_color() const noexcept { return initial_color_; }
    [[nodiscard]] COLORREF Current_color() const noexcept { return current_color_; }
    [[nodiscard]] HsvColor Hsv() const noexcept { return hsv_; }
    [[nodiscard]] HslColor Hsl() const noexcept { return hsl_; }
    [[nodiscard]] ColorPickerModel Color_model() const noexcept { return color_model_; }
    [[nodiscard]] ColorPickerField Focused_field() const noexcept {
        return focused_field_;
    }
    [[nodiscard]] std::wstring_view Hex_text() const noexcept { return hex_text_; }
    [[nodiscard]] std::wstring_view Channel_text(size_t index) const noexcept {
        return (index < channel_texts_.size())
                   ? std::wstring_view{channel_texts_[index]}
                   : std::wstring_view{};
    }
    [[nodiscard]] size_t Edit_caret() const noexcept { return edit_caret_; }
    [[nodiscard]] size_t Edit_anchor() const noexcept { return edit_anchor_; }
    [[nodiscard]] bool Has_edit_selection() const noexcept {
        return focused_field_ != ColorPickerField::None && edit_caret_ != edit_anchor_;
    }
    [[nodiscard]] size_t Edit_selection_start() const noexcept {
        return std::min(edit_caret_, edit_anchor_);
    }
    [[nodiscard]] size_t Edit_selection_end() const noexcept {
        return std::max(edit_caret_, edit_anchor_);
    }
    [[nodiscard]] bool Hex_focused() const noexcept {
        return focused_field_ == ColorPickerField::Hex;
    }
    [[nodiscard]] ColorPickerDragTarget Drag_target() const noexcept {
        return drag_target_;
    }
    [[nodiscard]] bool Is_dragging() const noexcept {
        return drag_target_ != ColorPickerDragTarget::None;
    }
    [[nodiscard]] std::wstring Selected_or_full_copy_text() const;

  private:
    [[nodiscard]] std::wstring *Active_field_text() noexcept;
    [[nodiscard]] std::wstring const *Active_field_text() const noexcept;
    [[nodiscard]] int32_t Channel_max_value(size_t index) const noexcept;
    void Sync_text_fields_from_color(
        ColorPickerField preserve_field = ColorPickerField::None);
    void Focus_field(ColorPickerField field, bool select_all);
    void Commit_and_blur_focused_field();
    void Apply_sv_point(PointPx point, RectPx sv_rect);
    void Apply_hue_point(PointPx point, RectPx hue_rect);
    void Delete_edit_selection();
    void Try_sync_color_from_hex();
    void Try_sync_color_from_channel(size_t index);
    void Nudge_focused_channel(int32_t delta);

    COLORREF initial_color_ = kDefaultCustomAnnotationColor;
    COLORREF current_color_ = kDefaultCustomAnnotationColor;
    HsvColor hsv_ = {};
    HslColor hsl_ = {};
    ColorPickerModel color_model_ = ColorPickerModel::Rgb;
    std::wstring hex_text_ = {};
    std::array<std::wstring, 3> channel_texts_ = {};
    ColorPickerField focused_field_ = ColorPickerField::None;
    size_t edit_caret_ = 0;
    size_t edit_anchor_ = 0;
    ColorPickerDragTarget drag_target_ = ColorPickerDragTarget::None;
};

} // namespace greenflame::core
