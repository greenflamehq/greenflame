#pragma once

#include "greenflame_core/rect_px.h"
#include "greenflame_core/text_annotation_types.h"

namespace greenflame::core {

constexpr size_t kAnnotationColorSlotCount = 8;
constexpr size_t kAnnotationWheelSegmentCount = kAnnotationColorSlotCount + 1;
constexpr size_t kAnnotationWheelCustomSlotIndex = 4; // 6 o'clock (bottom anchor)
constexpr size_t kHighlighterColorSlotCount = 6;

using AnnotationColorPalette = std::array<COLORREF, kAnnotationColorSlotCount>;
using AnnotationWheelColorPalette = std::array<COLORREF, kAnnotationWheelSegmentCount>;
using HighlighterColorPalette = std::array<COLORREF, kHighlighterColorSlotCount>;

inline constexpr int32_t kSelectionWheelOuterDiameterPx = 134;
inline constexpr float kSelectionWheelWidthPx = 24.0f;
inline constexpr float kSelectionWheelSegmentGapPx = 8.0f;
inline constexpr float kSelectionWheelRingOuterBorderWidthPx = 1.5f;
inline constexpr float kSelectionWheelRingInnerBorderWidthPx = 1.0f;
inline constexpr float kSelectionWheelSelectedOuterInflationPx = 8.0f;
inline constexpr float kSelectionWheelSelectedInnerInflationPx = 0.0f;
inline constexpr float kSelectionWheelHoverOuterInflationPx = 11.0f;
inline constexpr float kSelectionWheelHoverInnerInflationPx = 2.0f;
inline constexpr float kSelectionWheelHubSelectedOuterInflationPx = 4.0f;
inline constexpr float kSelectionWheelHubHoverOuterInflationPx = 6.0f;

inline constexpr float kCustomWheelTabGapPx = 5.0f;
inline constexpr float kCustomWheelTabThicknessPx = 18.0f;
inline constexpr float kCustomWheelTabHoverOuterInflationPx = 3.0f;
inline constexpr float kCustomWheelTabHalfGapPx = 3.0f;
inline constexpr float kCustomWheelTabSpanDegrees = 30.0f;
inline constexpr float kCustomWheelPickerTabCenterDegrees = 105.0f;
inline constexpr float kCustomWheelEyedropperTabCenterDegrees = 75.0f;

inline constexpr float kTextWheelHubGapPx = 8.0f;
inline constexpr float kTextWheelHubHalfGapPx = kTextWheelHubGapPx / 2.0f;
inline constexpr float kTextWheelHubRingGapPx = 8.0f;
inline constexpr float kTextWheelHubGlyphRectWidthPx = 20.0f;
inline constexpr float kTextWheelHubGlyphRectHeightPx = 12.0f;
inline constexpr bool kTextWheelHubDrawBorder = true;

static_assert(kSelectionWheelOuterDiameterPx > 0);
static_assert(kSelectionWheelWidthPx > 0.0f);
static_assert(kSelectionWheelWidthPx <
              static_cast<float>(kSelectionWheelOuterDiameterPx) / 2.0f);
static_assert(kTextWheelHubRingGapPx > kSelectionWheelHubHoverOuterInflationPx);

[[nodiscard]] constexpr COLORREF Make_colorref(uint8_t red, uint8_t green,
                                               uint8_t blue) noexcept {
    return static_cast<COLORREF>(red) | (static_cast<COLORREF>(green) << 8u) |
           (static_cast<COLORREF>(blue) << 16u);
}

inline constexpr COLORREF kSelectionWheelRingOuterBorderColor =
    Make_colorref(0xC0, 0xC0, 0xB2); // brand rule #c0c0b2

inline constexpr AnnotationColorPalette kDefaultAnnotationColorPalette = {
    {Make_colorref(0x00, 0x00, 0x00), Make_colorref(0xFF, 0x00, 0x00),
     Make_colorref(0x00, 0xFF, 0x00), Make_colorref(0x00, 0x00, 0xFF),
     Make_colorref(0xFF, 0xFF, 0x00), Make_colorref(0xFF, 0x00, 0xFF),
     Make_colorref(0x00, 0xFF, 0xFF), Make_colorref(0xFF, 0xFF, 0xFF)}};

inline constexpr HighlighterColorPalette kDefaultHighlighterColorPalette = {
    {Make_colorref(0xF7, 0xEB, 0x62), Make_colorref(0x7F, 0xE3, 0x6A),
     Make_colorref(0xFF, 0xB4, 0x4D), Make_colorref(0xFF, 0x79, 0xB9),
     Make_colorref(0x64, 0xC7, 0xFF), Make_colorref(0xC3, 0x8C, 0xFF)}};

inline constexpr COLORREF kDefaultCustomAnnotationColor =
    Make_colorref(0xFF, 0x80, 0x00); // Orange (distinct from all 8 presets)

inline constexpr int32_t kDefaultAnnotationColorIndex = 0;
inline constexpr int32_t kDefaultHighlighterColorIndex = 0;
inline constexpr int32_t kDefaultHighlighterOpacityPercent = 33;
inline constexpr std::array<int32_t, 5> kHighlighterOpacityPresets = {
    {75, 66, 50, 33, 25}};

enum class TextWheelMode : uint8_t { Color, Font };
enum class TextWheelHubSide : uint8_t { Color, Font };

enum class HighlighterWheelMode : uint8_t { Color, Opacity };
enum class HighlighterWheelHubSide : uint8_t { Color, Opacity };

enum class CustomWheelActionTab : uint8_t { ColorPicker, Eyedropper };

struct CustomWheelTabVisualMetrics final {
    float center_angle_degrees = 0.0f;
    float half_slot_degrees = 0.0f;
    float inner_radius_px = 0.0f;
    float outer_radius_px = 0.0f;
    bool is_hovered = false;
};

[[nodiscard]] constexpr size_t Text_font_choice_index(TextFontChoice choice) noexcept {
    switch (choice) {
    case TextFontChoice::Sans:
        return 0;
    case TextFontChoice::Serif:
        return 1;
    case TextFontChoice::Mono:
        return 2;
    case TextFontChoice::Art:
        return 3;
    }
    return 0;
}

struct SelectionWheelSegmentGeometry final {
    float center_angle_degrees = 0.0f;
    float start_angle_degrees = 0.0f;
    float sweep_angle_degrees = 0.0f;
};

enum class SelectionWheelSegmentVisualState : uint8_t { Normal, Selected, Hovered };

struct SelectionWheelSegmentVisualMetrics final {
    SelectionWheelSegmentVisualState state = SelectionWheelSegmentVisualState::Normal;
    float outer_inflation_px = 0.0f;
    float inner_inflation_px = 0.0f;
    float outer_radius_px = 0.0f;
    float inner_radius_px = 0.0f;
};

enum class SelectionWheelHubVisualState : uint8_t { Normal, Selected, Hovered };

struct SelectionWheelHubVisualMetrics final {
    SelectionWheelHubVisualState state = SelectionWheelHubVisualState::Normal;
    // Stays true while the active half is hovered, so the fill can stay active.
    bool is_active = false;
    float outer_inflation_px = 0.0f;
    float radius_px = 0.0f;
};

[[nodiscard]] constexpr int32_t Clamp_color_index(int32_t index,
                                                  size_t slot_count) noexcept {
    if (slot_count == 0) {
        return 0;
    }
    return std::clamp(index, 0, static_cast<int32_t>(slot_count) - 1);
}

[[nodiscard]] constexpr int32_t Clamp_annotation_color_index(int32_t index) noexcept {
    return Clamp_color_index(index, kAnnotationColorSlotCount);
}

[[nodiscard]] constexpr int32_t Clamp_highlighter_color_index(int32_t index) noexcept {
    return Clamp_color_index(index, kHighlighterColorSlotCount);
}

[[nodiscard]] constexpr std::optional<size_t>
Annotation_wheel_visual_index_to_palette_index(size_t visual_index) noexcept {
    if (visual_index < kAnnotationWheelCustomSlotIndex) {
        return visual_index;
    }
    if (visual_index == kAnnotationWheelCustomSlotIndex ||
        visual_index >= kAnnotationWheelSegmentCount) {
        return std::nullopt;
    }
    return visual_index - 1;
}

[[nodiscard]] constexpr size_t
Annotation_palette_index_to_wheel_visual_index(size_t palette_index) noexcept {
    size_t const clamped = static_cast<size_t>(
        Clamp_annotation_color_index(static_cast<int32_t>(palette_index)));
    return (clamped < kAnnotationWheelCustomSlotIndex) ? clamped : (clamped + 1);
}

[[nodiscard]] constexpr AnnotationWheelColorPalette
Build_annotation_wheel_colors(AnnotationColorPalette const &palette,
                              COLORREF custom_color) noexcept {
    AnnotationWheelColorPalette colors{};
    for (size_t i = 0; i < kAnnotationWheelCustomSlotIndex; ++i) {
        colors[i] = palette[i];
    }
    colors[kAnnotationWheelCustomSlotIndex] = custom_color;
    for (size_t i = kAnnotationWheelCustomSlotIndex; i < kAnnotationColorSlotCount;
         ++i) {
        colors[i + 1] = palette[i];
    }
    return colors;
}

// Returns the ring angle offset (degrees) that places the phantom slot of a
// clamped-nav wheel at 6 o'clock, for a ring with real_segment_count real slots.
[[nodiscard]] float Clamped_wheel_ring_angle_offset(size_t real_segment_count) noexcept;
[[nodiscard]] float Selection_wheel_gap_half_angle_degrees(
    float radius_px, float half_gap_px = kSelectionWheelSegmentGapPx / 2.0f) noexcept;
[[nodiscard]] SelectionWheelSegmentVisualMetrics
Get_selection_wheel_segment_visual_metrics(
    size_t index, std::optional<size_t> selected_segment = std::nullopt,
    std::optional<size_t> hovered_segment = std::nullopt) noexcept;
[[nodiscard]] SelectionWheelHubVisualMetrics
Get_selection_wheel_hub_visual_metrics(bool is_active = false,
                                       bool is_hovered = false) noexcept;
[[nodiscard]] CustomWheelTabVisualMetrics Get_custom_wheel_tab_visual_metrics(
    CustomWheelActionTab tab, std::optional<size_t> selected_segment = std::nullopt,
    std::optional<size_t> hovered_segment = std::nullopt,
    std::optional<CustomWheelActionTab> hovered_tab = std::nullopt) noexcept;

[[nodiscard]] SelectionWheelSegmentGeometry
Get_selection_wheel_segment_geometry(size_t index, size_t segment_count,
                                     float ring_angle_offset = 0.0f) noexcept;
[[nodiscard]] std::optional<size_t> Hit_test_selection_wheel_segment(
    PointPx center, PointPx point, size_t segment_count, float ring_angle_offset = 0.0f,
    std::optional<size_t> selected_segment = std::nullopt,
    std::optional<size_t> hovered_segment = std::nullopt) noexcept;
[[nodiscard]] std::optional<CustomWheelActionTab> Hit_test_custom_wheel_tab(
    PointPx center, PointPx point,
    std::optional<size_t> selected_segment = std::nullopt,
    std::optional<size_t> hovered_segment = std::nullopt,
    std::optional<CustomWheelActionTab> hovered_tab = std::nullopt) noexcept;
[[nodiscard]] std::optional<TextWheelHubSide> Hit_test_text_wheel_hub(
    PointPx center, PointPx point, TextWheelMode active_mode = TextWheelMode::Color,
    std::optional<TextWheelHubSide> hovered_hub = std::nullopt) noexcept;
[[nodiscard]] std::optional<HighlighterWheelHubSide> Hit_test_highlighter_wheel_hub(
    PointPx center, PointPx point,
    HighlighterWheelMode active_mode = HighlighterWheelMode::Color,
    std::optional<HighlighterWheelHubSide> hovered_hub = std::nullopt) noexcept;

} // namespace greenflame::core
