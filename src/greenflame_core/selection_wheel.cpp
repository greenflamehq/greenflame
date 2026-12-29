#include "greenflame_core/selection_wheel.h"

namespace greenflame::core {

namespace {

constexpr float kPi = 3.14159265358979323846f;
constexpr float kDegreesPerTurn = 360.0f;
constexpr float kTopGapCenterDegrees = 270.0f;
constexpr float kBottomAngleDegrees = 90.0f;
constexpr float kRadiansToDegrees = kDegreesPerTurn / (2.0f * kPi);

[[nodiscard]] constexpr float Selection_wheel_outer_radius_px() noexcept {
    return static_cast<float>(kSelectionWheelOuterDiameterPx) / 2.0f;
}

[[nodiscard]] constexpr float Selection_wheel_inner_radius_px() noexcept {
    return Selection_wheel_outer_radius_px() - kSelectionWheelWidthPx;
}

[[nodiscard]] constexpr float Selection_wheel_mid_radius_px() noexcept {
    return (Selection_wheel_outer_radius_px() + Selection_wheel_inner_radius_px()) /
           2.0f;
}

[[nodiscard]] float Degrees_per_segment(size_t segment_count) noexcept {
    if (segment_count == 0) {
        return 0.0f;
    }
    return kDegreesPerTurn / static_cast<float>(segment_count);
}

[[nodiscard]] float Normalize_degrees(float angle) noexcept {
    if (!std::isfinite(angle)) {
        return 0.0f;
    }
    float normalized = std::fmod(angle, kDegreesPerTurn);
    if (normalized < 0.0f) {
        normalized += kDegreesPerTurn;
    }
    if (normalized >= kDegreesPerTurn) {
        normalized = 0.0f;
    }
    return normalized;
}

[[nodiscard]] float Smallest_angle_delta_degrees(float from, float to) noexcept {
    float delta = Normalize_degrees(to - from);
    if (delta > kDegreesPerTurn / 2.0f) {
        delta -= kDegreesPerTurn;
    }
    return delta;
}

[[nodiscard]] SelectionWheelSegmentVisualState
Resolve_segment_visual_state(size_t index, std::optional<size_t> selected_segment,
                             std::optional<size_t> hovered_segment) noexcept {
    if (hovered_segment.has_value() && *hovered_segment == index) {
        return SelectionWheelSegmentVisualState::Hovered;
    }
    if (selected_segment.has_value() && *selected_segment == index) {
        return SelectionWheelSegmentVisualState::Selected;
    }
    return SelectionWheelSegmentVisualState::Normal;
}

} // namespace

float Selection_wheel_gap_half_angle_degrees(float radius_px,
                                             float half_gap_px) noexcept {
    if (radius_px <= half_gap_px) {
        return kBottomAngleDegrees;
    }
    return std::asin(half_gap_px / radius_px) * kRadiansToDegrees;
}

SelectionWheelSegmentVisualMetrics Get_selection_wheel_segment_visual_metrics(
    size_t index, std::optional<size_t> selected_segment,
    std::optional<size_t> hovered_segment) noexcept {
    SelectionWheelSegmentVisualMetrics metrics{};
    metrics.state =
        Resolve_segment_visual_state(index, selected_segment, hovered_segment);

    switch (metrics.state) {
    case SelectionWheelSegmentVisualState::Normal:
        break;
    case SelectionWheelSegmentVisualState::Selected:
        metrics.outer_inflation_px = kSelectionWheelSelectedOuterInflationPx;
        metrics.inner_inflation_px = kSelectionWheelSelectedInnerInflationPx;
        break;
    case SelectionWheelSegmentVisualState::Hovered:
        metrics.outer_inflation_px = kSelectionWheelHoverOuterInflationPx;
        metrics.inner_inflation_px = kSelectionWheelHoverInnerInflationPx;
        break;
    }

    metrics.outer_radius_px =
        Selection_wheel_outer_radius_px() + metrics.outer_inflation_px;
    metrics.inner_radius_px =
        std::max(0.0f, Selection_wheel_inner_radius_px() - metrics.inner_inflation_px);
    return metrics;
}

CustomWheelTabVisualMetrics Get_custom_wheel_tab_visual_metrics(
    CustomWheelActionTab tab, std::optional<size_t> selected_segment,
    std::optional<size_t> hovered_segment,
    std::optional<CustomWheelActionTab> hovered_tab) noexcept {
    SelectionWheelSegmentVisualMetrics const custom_metrics =
        Get_selection_wheel_segment_visual_metrics(kAnnotationWheelCustomSlotIndex,
                                                   selected_segment, hovered_segment);
    bool const is_hovered = hovered_tab.has_value() && (*hovered_tab == tab);
    float const inner_radius = custom_metrics.outer_radius_px + kCustomWheelTabGapPx;
    float const outer_radius =
        inner_radius + kCustomWheelTabThicknessPx +
        (is_hovered ? kCustomWheelTabHoverOuterInflationPx : 0.0f);
    return CustomWheelTabVisualMetrics{
        .center_angle_degrees = (tab == CustomWheelActionTab::ColorPicker)
                                    ? kCustomWheelPickerTabCenterDegrees
                                    : kCustomWheelEyedropperTabCenterDegrees,
        .half_slot_degrees = kCustomWheelTabSpanDegrees / 2.0f,
        .inner_radius_px = inner_radius,
        .outer_radius_px = outer_radius,
        .is_hovered = is_hovered,
    };
}

SelectionWheelSegmentGeometry
Get_selection_wheel_segment_geometry(size_t index, size_t segment_count) noexcept {
    SelectionWheelSegmentGeometry geometry{};
    if (segment_count == 0 || index >= segment_count) {
        return geometry;
    }

    float const degrees_per_segment = Degrees_per_segment(segment_count);
    float const first_segment_center_degrees =
        kTopGapCenterDegrees + degrees_per_segment / 2.0f;
    geometry.center_angle_degrees = Normalize_degrees(
        first_segment_center_degrees + static_cast<float>(index) * degrees_per_segment);
    geometry.sweep_angle_degrees =
        degrees_per_segment -
        2.0f * Selection_wheel_gap_half_angle_degrees(Selection_wheel_mid_radius_px());
    geometry.start_angle_degrees = Normalize_degrees(
        geometry.center_angle_degrees - geometry.sweep_angle_degrees / 2.0f);
    return geometry;
}

std::optional<size_t>
Hit_test_selection_wheel_segment(PointPx center, PointPx point, size_t segment_count,
                                 std::optional<size_t> selected_segment,
                                 std::optional<size_t> hovered_segment) noexcept {
    if (segment_count == 0) {
        return std::nullopt;
    }

    float const dx = static_cast<float>(point.x - center.x);
    float const dy = static_cast<float>(point.y - center.y);
    float const distance_sq = dx * dx + dy * dy;
    float const distance = std::sqrt(distance_sq);
    float const min_inner_radius = std::max(
        0.0f, Selection_wheel_inner_radius_px() - kSelectionWheelHoverInnerInflationPx);
    float const max_outer_radius =
        Selection_wheel_outer_radius_px() + kSelectionWheelHoverOuterInflationPx;
    if (distance_sq < min_inner_radius * min_inner_radius ||
        distance_sq > max_outer_radius * max_outer_radius) {
        return std::nullopt;
    }

    float const angle = Normalize_degrees(std::atan2(dy, dx) * kRadiansToDegrees);
    float const half_slot_degrees = Degrees_per_segment(segment_count) / 2.0f;
    float const gap_half_degrees = Selection_wheel_gap_half_angle_degrees(distance);
    float const max_angle_delta = half_slot_degrees - gap_half_degrees;
    if (max_angle_delta <= 0.0f) {
        return std::nullopt;
    }

    for (size_t index = 0; index < segment_count; ++index) {
        SelectionWheelSegmentGeometry const geometry =
            Get_selection_wheel_segment_geometry(index, segment_count);
        if (std::fabs(Smallest_angle_delta_degrees(geometry.center_angle_degrees,
                                                   angle)) > max_angle_delta) {
            continue;
        }
        SelectionWheelSegmentVisualMetrics const metrics =
            Get_selection_wheel_segment_visual_metrics(index, selected_segment,
                                                       hovered_segment);
        if (distance_sq < metrics.inner_radius_px * metrics.inner_radius_px ||
            distance_sq > metrics.outer_radius_px * metrics.outer_radius_px) {
            continue;
        }
        return index;
    }

    return std::nullopt;
}

std::optional<CustomWheelActionTab>
Hit_test_custom_wheel_tab(PointPx center, PointPx point,
                          std::optional<size_t> selected_segment,
                          std::optional<size_t> hovered_segment,
                          std::optional<CustomWheelActionTab> hovered_tab) noexcept {
    float const dx = static_cast<float>(point.x - center.x);
    float const dy = static_cast<float>(point.y - center.y);
    float const distance_sq = dx * dx + dy * dy;
    if (distance_sq <= 0.0f) {
        return std::nullopt;
    }
    float const distance = std::sqrt(distance_sq);
    float const angle = Normalize_degrees(std::atan2(dy, dx) * kRadiansToDegrees);
    float const gap_half_degrees =
        Selection_wheel_gap_half_angle_degrees(distance, kCustomWheelTabHalfGapPx);

    constexpr std::array<CustomWheelActionTab, 2> tabs = {
        {CustomWheelActionTab::ColorPicker, CustomWheelActionTab::Eyedropper}};
    for (CustomWheelActionTab const tab : tabs) {
        CustomWheelTabVisualMetrics const metrics = Get_custom_wheel_tab_visual_metrics(
            tab, selected_segment, hovered_segment, hovered_tab);
        if (distance_sq < metrics.inner_radius_px * metrics.inner_radius_px ||
            distance_sq > metrics.outer_radius_px * metrics.outer_radius_px) {
            continue;
        }
        float const max_angle_delta = metrics.half_slot_degrees - gap_half_degrees;
        if (max_angle_delta <= 0.0f) {
            continue;
        }
        if (std::fabs(Smallest_angle_delta_degrees(metrics.center_angle_degrees,
                                                   angle)) <= max_angle_delta) {
            return tab;
        }
    }
    return std::nullopt;
}

} // namespace greenflame::core
