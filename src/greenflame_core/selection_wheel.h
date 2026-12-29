#pragma once

#include "greenflame_core/annotation_palette.h"
#include "greenflame_core/rect_px.h"

namespace greenflame::core {

inline constexpr size_t kAnnotationWheelSegmentCount = kAnnotationColorSlotCount + 1;
inline constexpr size_t kAnnotationWheelCustomSlotIndex =
    4; // 6 o'clock (bottom anchor)

using AnnotationWheelColorPalette = std::array<COLORREF, kAnnotationWheelSegmentCount>;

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

inline constexpr int32_t kSelectionWheelOuterDiameterPx = 134;
inline constexpr float kSelectionWheelWidthPx = 24.0f;
inline constexpr float kSelectionWheelSegmentGapPx = 8.0f;
inline constexpr float kSelectionWheelRingOuterBorderWidthPx = 1.5f;
inline constexpr float kSelectionWheelRingInnerBorderWidthPx = 1.0f;
inline constexpr float kSelectionWheelSelectedOuterInflationPx = 8.0f;
inline constexpr float kSelectionWheelSelectedInnerInflationPx = 0.0f;
inline constexpr float kSelectionWheelHoverOuterInflationPx = 11.0f;
inline constexpr float kSelectionWheelHoverInnerInflationPx = 2.0f;

inline constexpr float kCustomWheelTabGapPx = 5.0f;
inline constexpr float kCustomWheelTabThicknessPx = 18.0f;
inline constexpr float kCustomWheelTabHoverOuterInflationPx = 3.0f;
inline constexpr float kCustomWheelTabHalfGapPx = 3.0f;
inline constexpr float kCustomWheelTabSpanDegrees = 30.0f;
inline constexpr float kCustomWheelPickerTabCenterDegrees = 105.0f;
inline constexpr float kCustomWheelEyedropperTabCenterDegrees = 75.0f;

static_assert(kSelectionWheelOuterDiameterPx > 0);
static_assert(kSelectionWheelWidthPx > 0.0f);
static_assert(kSelectionWheelWidthPx <
              static_cast<float>(kSelectionWheelOuterDiameterPx) / 2.0f);

inline constexpr COLORREF kSelectionWheelRingOuterBorderColor =
    Make_colorref(0xC0, 0xC0, 0xB2); // brand rule #c0c0b2

enum class CustomWheelActionTab : uint8_t { ColorPicker, Eyedropper };

struct CustomWheelTabVisualMetrics final {
    float center_angle_degrees = 0.0f;
    float half_slot_degrees = 0.0f;
    float inner_radius_px = 0.0f;
    float outer_radius_px = 0.0f;
    bool is_hovered = false;
};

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

[[nodiscard]] float Selection_wheel_gap_half_angle_degrees(
    float radius_px, float half_gap_px = kSelectionWheelSegmentGapPx / 2.0f) noexcept;
[[nodiscard]] SelectionWheelSegmentVisualMetrics
Get_selection_wheel_segment_visual_metrics(
    size_t index, std::optional<size_t> selected_segment = std::nullopt,
    std::optional<size_t> hovered_segment = std::nullopt) noexcept;
[[nodiscard]] CustomWheelTabVisualMetrics Get_custom_wheel_tab_visual_metrics(
    CustomWheelActionTab tab, std::optional<size_t> selected_segment = std::nullopt,
    std::optional<size_t> hovered_segment = std::nullopt,
    std::optional<CustomWheelActionTab> hovered_tab = std::nullopt) noexcept;
[[nodiscard]] SelectionWheelSegmentGeometry
Get_selection_wheel_segment_geometry(size_t index, size_t segment_count) noexcept;
[[nodiscard]] std::optional<size_t> Hit_test_selection_wheel_segment(
    PointPx center, PointPx point, size_t segment_count,
    std::optional<size_t> selected_segment = std::nullopt,
    std::optional<size_t> hovered_segment = std::nullopt) noexcept;
[[nodiscard]] std::optional<CustomWheelActionTab> Hit_test_custom_wheel_tab(
    PointPx center, PointPx point,
    std::optional<size_t> selected_segment = std::nullopt,
    std::optional<size_t> hovered_segment = std::nullopt,
    std::optional<CustomWheelActionTab> hovered_tab = std::nullopt) noexcept;

} // namespace greenflame::core
